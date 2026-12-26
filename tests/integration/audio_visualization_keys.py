"""Verify keyboard-controlled audio visualizations through a real terminal.

Requires ffmpeg and the terminal_ui.py dependencies, plus an audio output device.
Run: uv run --frozen python tests/integration/audio_visualization_keys.py --binary build/bin/ascii-chat.exe
"""

# Apply the shared test policy before importing helpers or starting native children.
from pathlib import Path as _TestPath
import sys as _test_sys

_test_sys.path.insert(
    0,
    str(
        next(
            p
            for p in _TestPath(__file__).resolve().parents
            if (p / "tests" / "_environment.py").is_file()
        )
        / "tests"
    ),
)
import _environment  # noqa: F401
from ascii_chat_tests.media import lavfi_fixture
from ascii_chat_tests.cli import cli_command

import argparse
from pathlib import Path
import shutil
import tempfile
from ascii_chat_tests.terminal import Terminal


def video_visible(term, text):
    """The test pattern is a dense, multicolored frame, unlike the audio plots or Matrix."""
    if "Keyboard Shortcuts" in text or "error" in text.lower():
        return False
    rows = term.screen.display
    dense = sum(sum(not char.isspace() for char in row) >= 40 for row in rows)
    colors = {
        term.screen.buffer[y][x].fg
        for y, row in enumerate(rows)
        for x, char in enumerate(row)
        if not char.isspace()
    }
    non_plot = sum(char not in " .:-=+*#%@\n" for char in text)
    return dense >= 8 and len(colors) >= 8 and non_plot >= 100


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    args = parser.parse_args()
    binary = str(args.binary.resolve())
    with tempfile.TemporaryDirectory(prefix="ascii-audio-keys-") as directory:
        root = Path(directory)
        media = root / "signal.mp4"
        ffmpeg = shutil.which("ffmpeg")
        assert ffmpeg, "ffmpeg is required to generate test media"
        lavfi_fixture(
            [
                "testsrc2=size=160x120:rate=15",
                "aevalsrc=0.5*sin(2*PI*(220+180*t)*t)*(0.6+0.4*sin(2*PI*2*t)):s=48000",
            ],
            media,
            ffmpeg=ffmpeg,
            ffmpeg_options=["-hide_banner", "-loglevel", "error"],
            output_options=[
                "-t",
                "12",
                "-c:v",
                "libx264",
                "-pix_fmt",
                "yuv420p",
                "-c:a",
                "aac",
            ],
            timeout=60,
        )
        # Rejected hotkeys must preserve both the video and an active Matrix effect.
        disabled = Terminal(
            cli_command(
                binary,
                "--log-file",
                str(root / "audio-disabled.log"),
                "mirror",
                "--file",
                str(media),
                "--loop",
                "--audio=false",
                "--splash-screen=false",
                "--color-mode",
                "truecolor",
            ),
            rows=45,
            cols=100,
        )
        try:
            disabled.pump(5)
            disabled.write("?")
            disabled.expect(
                lambda s: "Current Settings:" in s, "Disabled-audio help opens"
            )
            for matrix in ("X", "O"):
                if matrix == "O":
                    disabled.write("1")
                    disabled.expect(
                        lambda s: '(1) Matrix "Digital Rain" : O' in s,
                        "Matrix enables without audio",
                    )
                for key in ("2", "3"):
                    disabled.write(key)
                    text = disabled.pump(1)
                    assert "(2) Audio Waveform : X" in text, text
                    assert "(3) Audio Frequencies (FFT) : X" in text, text
                    assert f'(1) Matrix "Digital Rain" : {matrix}' in text, text
            disabled.write("?")
            disabled.expect(
                lambda s: "Keyboard Shortcuts" not in s, "Disabled-audio help closes"
            )
            disabled.interrupt()
            print("PASS audio-disabled keys preserve visualization and Matrix settings")
        finally:
            disabled.close()
        term = Terminal(
            cli_command(
                binary,
                "--log-file",
                str(root / "audio-keys-runtime.log"),
                "mirror",
                "--file",
                str(media),
                "--loop",
                "--audio-source",
                "media",
                "--volume",
                "0",
                "--splash-screen=false",
                "--color-mode",
                "truecolor",
            ),
            rows=45,
            cols=100,
        )
        try:
            term.pump(5)
            term.expect(lambda s: video_visible(term, s), "Initial video frame missing")
            term.write("?")
            term.expect(
                lambda s: (
                    "(2) Audio Waveform : X" in s
                    and "(3) Audio Frequencies (FFT) : X" in s
                ),
                "Help lists audio controls",
            )
            help_text = term.pump(0.2)
            heading = next(
                line
                for line in help_text.splitlines()
                if "Navigation & Control:" in line
            )
            assert "Current Settings:" in heading, help_text
            assert heading.index("Current Settings:") > heading.index(
                "Navigation & Control:"
            ), help_text
            for rows, cols in ((24, 60), (10, 100)):
                term.resize(rows, cols)
                text = term.expect(
                    lambda s: "Terminal too small" in s,
                    "Help rejects undersized terminal",
                )
                assert "Navigation & Control:" not in text, text
                assert "Current Settings:" not in text, text
                term.resize(45, 100)
                term.expect(
                    lambda s: (
                        "Navigation & Control:" in s
                        and "Current Settings:" in s
                        and "Terminal too small" not in s
                    ),
                    "Help recovers after resize",
                )
            print("PASS narrow/short help fallback and resize recovery")
            term.write("1")
            term.expect(
                lambda s: '(1) Matrix "Digital Rain" : O' in s, "Matrix enables"
            )
            term.write("2")
            term.expect(
                lambda s: (
                    "(2) Audio Waveform : O" in s
                    and '(1) Matrix "Digital Rain" : X' in s
                ),
                "Waveform disables Matrix",
            )
            term.write("?")
            term.expect(
                lambda s: set(s.strip()) <= set(" #+\n") and s.count("#") > 100,
                "Non-silent waveform",
            )
            before = term.pump(0.5)
            assert term.pump(0.7) != before, "Waveform did not update"
            term.write("?")
            term.expect(lambda s: "Keyboard Shortcuts" in s, "Help reopens")
            term.write("1")
            term.expect(
                lambda s: '(1) Matrix "Digital Rain" : O' in s, "Matrix re-enables"
            )
            term.expect(
                lambda s: (
                    "(2) Audio Waveform : X" in s
                    and "(3) Audio Frequencies (FFT) : X" in s
                ),
                "Matrix disables waveform",
            )
            term.write("3")
            term.expect(
                lambda s: (
                    "(3) Audio Frequencies (FFT) : O" in s
                    and '(1) Matrix "Digital Rain" : X' in s
                ),
                "FFT disables Matrix",
            )
            term.write("?")
            term.expect(
                lambda s: (
                    set(s.strip()) <= set(" .:-=+*#%@\n")
                    and len(s.strip()) > 100
                    and any(c in s for c in ":%@")
                ),
                "Non-silent frequency display",
            )
            before = term.pump(0.5)
            assert term.pump(0.7) != before, "FFT did not update"
            term.write("?")
            term.expect(
                lambda s: (
                    "(2) Audio Waveform : X" in s
                    and "(3) Audio Frequencies (FFT) : O" in s
                ),
                "Mutually exclusive status",
            )
            term.write("1")
            term.expect(
                lambda s: (
                    "(3) Audio Frequencies (FFT) : X" in s
                    and '(1) Matrix "Digital Rain" : O' in s
                ),
                "Matrix disables FFT",
            )
            term.write("3")
            term.expect(
                lambda s: "(3) Audio Frequencies (FFT) : O" in s, "FFT re-enables"
            )
            term.write("3")
            term.expect(
                lambda s: "(3) Audio Frequencies (FFT) : X" in s, "FFT toggles off"
            )
            term.write("?")
            term.expect(lambda s: video_visible(term, s), "Video restored")
            term.write("2")
            term.expect(
                lambda s: set(s.strip()) <= set(" #+\n") and s.count("#") > 100,
                "Waveform re-enables",
            )
            term.write("2")
            term.expect(lambda s: video_visible(term, s), "Waveform toggles off")
            term.interrupt()
            print(
                "PASS waveform/FFT keyboard activation, live audio rendering, mutual exclusion, disable and video restoration"
            )
        finally:
            (root / "audio-keys-terminal.txt").write_text(
                "\n".join(term.screen.display), encoding="utf-8"
            )
            term.close()


if __name__ == "__main__":
    main()
