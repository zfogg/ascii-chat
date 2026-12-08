"""Exercise the native caption overlay on an authored video track."""

import os
import shutil
import subprocess

import pytest

from ascii_chat_tests.terminal import Terminal

pytestmark = [pytest.mark.integration, pytest.mark.media]


def test_caption_overlay_preserves_margins_and_handles_resize(
    binary, tmp_path, test_environment
):
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        pytest.skip("ffmpeg unavailable")
    subtitles = tmp_path / "captions.srt"
    subtitles.write_text(
        "1\n00:00:00,000 --> 00:00:09,500\n"
        "This is an authored subtitle that wraps across the available width on the terminal.\n\n",
        encoding="utf-8",
    )
    video = tmp_path / "captions.mp4"
    subprocess.run(
        [
            ffmpeg,
            "-v",
            "error",
            "-f",
            "lavfi",
            "-i",
            "testsrc2=s=160x96:r=8:d=10",
            "-i",
            str(subtitles),
            "-c:v",
            "mpeg4",
            "-c:s",
            "mov_text",
            "-metadata:s:s:0",
            "language=eng",
            str(video),
        ],
        check=True,
        capture_output=True,
        timeout=30,
    )

    terminal = Terminal(
        [
            str(binary),
            "mirror",
            "--no-check-update",
            "--splash-screen=false",
            "--file",
            str(video),
            "--loop=true",
            "--no-audio-playback",
            "--captions",
            "--caption-language",
            "en",
            "--caption-model",
            str(tmp_path / "unused.bin"),
            "--fps-counter",
        ],
        rows=32,
        cols=100,
        terminal_replies=True,
        environment=test_environment,
        cwd=tmp_path,
    )
    try:
        marker = "on the terminal."
        terminal.expect(lambda screen: marker in screen, "authored caption", timeout=15)
        # A centered 64-cell box starts in column 19 and ends in column 82.
        for row in (29, 30):
            cell = terminal.screen.buffer[row]
            assert all(cell[col].bg == "black" for col in range(18, 82))
            assert cell[18].data == cell[81].data == " "
        assert marker in terminal.screen.display[30]
        assert marker not in terminal.screen.display[31]
        first_letter = terminal.screen.display[30].index(marker)
        assert terminal.screen.buffer[30][first_letter].fg in ("white", "brightwhite")

        terminal.write(" ")
        terminal.resize(32, 23)
        terminal.expect(
            lambda screen: "Terminal too small" in screen and "23x32" in screen,
            "caption minimum width",
            timeout=8,
        )
        terminal.resize(9, 100)
        terminal.expect(
            lambda screen: "Terminal too small" in screen and "100x9" in screen,
            "caption minimum height",
            timeout=8,
        )
        terminal.resize(40, 100)
        terminal.expect(
            lambda screen: marker in screen, "caption restored after resize", timeout=12
        )
        position = len(terminal.raw)
        terminal.write("?")
        terminal.expect(
            lambda screen: "Toggle live captions" in screen,
            "keyboard help appears over media",
            timeout=8,
        )
        if os.name != "nt":
            # ConPTY can re-encode the entire frame. A POSIX PTY retains the
            # compositor's write order inside each synchronized update.
            frames = "".join(terminal.raw[position:]).split("\x1b[?2026l")
            help_frames = [
                frame
                for frame in frames
                if marker in frame and "Toggle live captions" in frame
            ]
            assert help_frames
            frame = help_frames[-1]
            assert (
                frame.index(marker)
                < frame.index("FPS:")
                < frame.index("Toggle live captions")
            )
    finally:
        try:
            if terminal.process.isalive():
                terminal.interrupt()
        finally:
            terminal.close()
