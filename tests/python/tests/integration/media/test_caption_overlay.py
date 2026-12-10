"""Exercise the native caption overlay on an authored video track."""

import os
import shutil
import subprocess

import pytest

from ascii_chat_tests.terminal import Terminal

pytestmark = [pytest.mark.integration, pytest.mark.media]


def test_caption_overlay_grows_stably_and_handles_resize(
    binary, tmp_path, test_environment, ascii_chat_flags
):
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        pytest.skip("ffmpeg unavailable")
    subtitles = tmp_path / "captions.srt"
    short_caption = "A short caption."
    first = f"{short_caption} It is growing steadily across the first row."
    second = "The second line stays visible until a new line needs its row."
    third = "The third line continues the story on the terminal."
    subtitles.write_text(
        f"1\n00:00:00,000 --> 00:00:02,000\n{short_caption}\n\n"
        f"2\n00:00:02,000 --> 00:00:04,000\n{first}\n\n"
        f"3\n00:00:04,000 --> 00:00:06,000\n{first} {second}\n\n"
        f"4\n00:00:06,000 --> 00:00:09,500\n{first} {second} {third}\n\n",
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
            "-f",
            "lavfi",
            "-i",
            "anullsrc=r=48000:cl=stereo:d=10",
            "-i",
            str(subtitles),
            "-c:v",
            "mpeg4",
            "-c:a",
            "aac",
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
            *ascii_chat_flags(mode="mirror"),
            "mirror",
            "--file",
            str(video),
            "--loop=true",
            "--audio-capture-source=media",
            "--no-audio-playback",
            "--captions",
            "--caption-language",
            "en",
            "--caption-model",
            str(tmp_path / "unused.bin"),
            "--fps-counter",
        ],
        rows=40,
        cols=100,
        terminal_replies=True,
        environment=dict(test_environment, TERM="xterm-256color"),
        cwd=tmp_path,
    )
    try:
        for top, bottom in (
            (short_caption, ""),
            (first, ""),
            (first, second),
            (second, third),
        ):
            terminal.expect(
                lambda screen: (bottom or top) in screen,
                f"caption update with {bottom or top!r}",
                timeout=15,
            )
            video_frames = set()
            for _ in range(4):
                terminal.pump(0.12)
                display = terminal.screen.display
                assert display[37][18:82] == f" {top:<63}"
                assert display[38][18:82] == f" {bottom:<63}"
                video_frames.add(tuple(display[:37]))
            assert len(video_frames) > 1

        marker = "on the terminal."
        # A centered 64-cell box starts in column 19 and ends in column 82.
        for row in (37, 38):
            cell = terminal.screen.buffer[row]
            assert all(cell[col].bg == "black" for col in range(18, 82))
            assert cell[18].data == cell[81].data == " "
        assert marker in terminal.screen.display[38]
        assert marker not in terminal.screen.display[39]
        first_letter = terminal.screen.display[38].index(marker)
        assert terminal.screen.buffer[38][first_letter].fg in ("white", "brightwhite")

        if os.name != "nt":
            # ConPTY can re-encode the entire frame. A POSIX PTY retains the
            # compositor's write order inside each synchronized update.
            frames = "".join(terminal.raw).split("\x1b[?2026l")
            caption_frames = [
                frame for frame in frames if marker in frame and "FPS:" in frame
            ]
            assert caption_frames
            frame = caption_frames[-1]
            assert frame.index(marker) < frame.index("FPS:")

        terminal.resize(40, 23)
        terminal.expect(
            lambda screen: "Terminal too small" in screen and "23x40" in screen,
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
    finally:
        try:
            if terminal.process.isalive():
                terminal.interrupt()
        finally:
            terminal.close()
