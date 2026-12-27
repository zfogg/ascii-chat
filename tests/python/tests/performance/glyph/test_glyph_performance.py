"""Catch severe glyph-rendering regressions in the actual native binary."""

import subprocess

import pytest
from ascii_chat_tests.performance import assert_frame_rate, count_ascii_frames

pytestmark = [pytest.mark.integration, pytest.mark.media]


def test_invalid_test_pattern_is_rejected(binary, test_environment):
    result = subprocess.run(
        [
            str(binary),
            "--quiet",
            "--no-check-update",
            "mirror",
            "--test-pattern",
            "invalid",
        ],
        env=test_environment,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=30,
        check=False,
    )
    assert result.returncode != 0, "invalid --test-pattern value was accepted"


@pytest.mark.parametrize("pattern", [0, 1])
@pytest.mark.parametrize("stabilize", [False, True])
@pytest.mark.performance
def test_glyph_renderer_keeps_up_with_live_frames(
    binary, test_environment, pattern, stabilize
):
    command = [
        str(binary),
        "--quiet",
        "--no-check-update",
        "mirror",
        "--test-pattern",
        str(pattern),
        "--width",
        "200",
        "--height",
        "100",
        "--renderer",
        "glyph",
        f"--stabilize={'true' if stabilize else 'false'}",
        "--splash-screen=false",
        "--audio=false",
        "--snapshot",
        "--snapshot-delay",
        "2",
        "--color-mode",
        "truecolor",
    ]
    result = subprocess.run(
        command,
        env=test_environment,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=30,
        check=True,
    )
    assert b"runtime error:" not in result.stderr, result.stderr.decode(
        errors="replace"
    )
    assert all(result.stdout.splitlines()) and b"\x1b[" in result.stdout, (
        "expected truecolor ASCII frames"
    )
    assert_frame_rate(count_ascii_frames(result.stdout, 100), 2, 10)


def test_glyph_truecolor_200x100_soak(binary, test_environment, tmp_path):
    """Keep the real glyph renderer alive for the long-running crash case."""
    log_file = tmp_path / "glyph-truecolor-soak.log"
    command = [
        str(binary),
        "--quiet",
        "--no-check-update",
        "--log-file",
        str(log_file),
        "mirror",
        "--test-pattern",
        "0",
        "--width",
        "200",
        "--height",
        "100",
        "--renderer",
        "glyph",
        "--render-mode",
        "foreground",
        "--color-mode",
        "truecolor",
        "--splash-screen=false",
        "--audio=false",
        "--snapshot",
        "--snapshot-delay",
        "45",
    ]
    result = subprocess.run(
        command,
        env=test_environment,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        timeout=65,
        check=False,
    )
    diagnostics = result.stderr.decode(errors="replace")
    assert result.returncode == 0, (
        f"glyph renderer exited with {result.returncode}\n{diagnostics}\n"
        f"log: {log_file}"
    )
    assert "AddressSanitizer" not in diagnostics
    assert "UndefinedBehaviorSanitizer" not in diagnostics
    assert "runtime error:" not in diagnostics
