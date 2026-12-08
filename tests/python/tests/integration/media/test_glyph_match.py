"""Native rendering regression checks."""

from pathlib import Path
import re
import subprocess
import tempfile
import pytest
from ascii_chat_tests.media import ppm_image

pytestmark = [pytest.mark.integration, pytest.mark.media]


def test_glyph_match(binary, test_environment):
    binary = str(binary)
    # Explicit config files must be within an allowed directory; use the
    # isolated HOME from the test environment on every platform.
    with tempfile.TemporaryDirectory(dir=test_environment["HOME"]) as temp:
        image = Path(temp) / "pattern.ppm"
        pixels = bytearray()
        for y in range(120):
            for x in range(160):
                pixels.extend((x * 255 // 159, y * 255 // 119, 255 if x > y else 0))
        image.write_bytes(ppm_image(160, 120, pixels))
        common = [
            binary,
            "--quiet",
            "--no-check-update",
            "mirror",
            "--file=" + str(image),
            "--snapshot",
            "--snapshot-delay=0",
            "--audio=false",
            "--width=30",
            "--height=12",
            "--color-mode=none",
        ]

        def capture(extra, env=None, binary_args=()):
            result = subprocess.run(
                [common[0], *binary_args, *common[1:], *extra],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                env=env or test_environment,
                timeout=40,
                check=True,
            )
            lines = [
                line
                for line in result.stdout.splitlines()
                if line and not line.startswith(b"[")
            ]
            assert len(lines) >= 12, (extra, result.stdout, result.stderr)
            return lines

        glyph = capture(["--renderer=glyph"])
        assert capture([]) == glyph, "default must be glyph"
        assert capture(["--renderer=luminance"]) != glyph, (
            "glyph and luminance rendered the same frame"
        )
        background_args = [arg for arg in common if arg != "--color-mode=none"]
        background = subprocess.run(
            background_args
            + [
                "--renderer=glyph",
                "--render-mode=background",
                "--color-mode=truecolor",
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=test_environment,
            timeout=40,
            check=True,
        )
        assert b"\x1b[48;2;" in background.stdout, (
            "glyph background colors were not emitted"
        )
        standard_chars = set(b"   ...',;:clodxkO0KXNWM")
        glyph_chars = set(
            b"".join(re.sub(rb"\x1b\[[0-9;]*[a-zA-Z]", b"", line) for line in glyph)
        )
        assert glyph_chars - standard_chars, (
            "default glyph mode should use the 95-glyph atlas"
        )
        restricted = capture(["--renderer=glyph", "--palette-chars=@#"])
        assert restricted == capture(["--renderer=glyph", "--palette-chars=@@##"]), (
            "duplicate glyphs changed output"
        )
        for line in restricted:
            # Monochrome rows may use CSI repeat to compress a run.
            assert set(re.sub(rb"\x1b\[[0-9;]*[a-zA-Z]", b"", line)) <= set(b"@#"), line
        standard = capture(["--renderer=glyph", "--palette=standard"])
        env = dict(
            test_environment, ASCII_CHAT_RENDERER="glyph", ASCII_CHAT_PALETTE="standard"
        )
        assert standard == capture([], env=env), (
            "environment renderer/palette selection differs"
        )
        config = Path(temp) / "renderer.toml"
        config.write_text('[display]\nrenderer = "glyph"\npalette = "standard"\n')
        assert standard == capture([], binary_args=("--config", str(config))), (
            "config renderer/palette selection differs"
        )
        allowed = set(b"   ...',;:clodxkO0KXNWM")
        for line in standard:
            assert set(re.sub(rb"\x1b\[[0-9;]*[a-zA-Z]", b"", line)) <= allowed, line
        # Block symbols are eligible for spatial matching, including UTF-8 emission.
        unicode = capture(["--renderer=glyph", "--palette=blocks"])
        assert any(b >= 128 for b in b"".join(unicode)), "block glyphs were not emitted"
        large = [arg for arg in common if not arg.startswith("--width=")]
        result = subprocess.run(
            large + ["--width=481", "--renderer=glyph", "--palette=blocks"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=test_environment,
            timeout=40,
            check=True,
        )
        lines = [
            line
            for line in result.stdout.splitlines()
            if line and not line.startswith(b"[")
        ]
        assert len(lines) >= 12 and any(b >= 128 for b in b"".join(lines)), (
            result.stdout
        )
        invalid = subprocess.run(
            common + ["--renderer=unknown"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=test_environment,
            timeout=40,
        )
        assert invalid.returncode != 0, "invalid renderer must be rejected"
        unsupported = subprocess.run(
            [arg for arg in common if arg != "--quiet"]
            + ["--renderer=glyph", "--palette=digital"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=test_environment,
            timeout=40,
        )
        assert unsupported.returncode != 0, (
            "unsupported glyph palette must fail before rendering"
        )
        assert b"glyph mask" in (unsupported.stdout + unsupported.stderr).lower(), (
            unsupported
        )
    print(
        "mirror glyph matching: baseline, printable glyph, and oversized fallback frames produced"
    )
