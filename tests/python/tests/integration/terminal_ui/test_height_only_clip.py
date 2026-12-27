"""Height-only media clipping must retain complete glyphs and colors."""

import queue
import re
import time
from pathlib import Path

import pytest

from ascii_chat_tests.terminal import Terminal

pytestmark = [pytest.mark.integration, pytest.mark.terminal]
TONE_VIDEO = (
    Path(__file__).resolve().parents[5] / "web/web/tests/fixtures/media/tone.mp4"
)


def assert_media_rows_are_not_erased(term):
    term.pump(0.3)
    updates = [
        part.split("\x1b[?2026l", 1)[0]
        for part in "".join(term.raw).split("\x1b[?2026h")
        if "@" in part and "\x1b[?2026l" in part
    ]
    assert len(updates) >= 2, "Expected multiple media frames"
    assert all("\x1b[2K" not in update for update in updates[-2:]), (
        "Media rows were erased before repainting"
    )


@pytest.mark.parametrize("color_mode", ["none", "truecolor"])
@pytest.mark.parametrize("counter", [False, True])
def test_height_only_clipping_preserves_visible_rows(
    binary, test_environment, color_mode, counter
):
    args = [
        str(binary),
        "--quiet",
        "--no-check-update",
        "mirror",
        "--test-pattern",
        "0",
        "--width",
        "40",
        "--height",
        "30",
        "--renderer",
        "glyph",
        "--palette",
        "custom",
        "--palette-chars",
        "@",
        "--color-mode",
        color_mode,
        f"--fps-counter={'true' if counter else 'false'}",
        "--splash-screen=false",
        "--audio=false",
    ]
    term = Terminal(
        args, rows=20, cols=80, terminal_replies=True, environment=test_environment
    )
    try:
        term.expect(
            lambda _: all(line[:40] == "@" * 40 for line in term.screen.display),
            "Height-only clipping did not retain all visible media rows",
            timeout=20,
        )
        # A prior overlay can leave text in the unused right margin. The next
        # frame must clear it without first blanking the visible media row.
        term.screen.cursor.y = 5
        term.screen.cursor.x = 60
        term.screen.draw("stale")
        term.expect(
            lambda _: term.screen.display[5][60:65] == " " * 5,
            "The unused right margin was not cleared",
            timeout=5,
        )
        assert_media_rows_are_not_erased(term)
        if color_mode == "truecolor":
            colors = {
                term.screen.buffer[row][col].fg
                for row in range(20)
                for col in range(40)
            }
            assert len(colors) > 1, "truecolor attributes were lost during clipping"
    finally:
        term.close()


@pytest.mark.parametrize("counter", [False, True])
def test_width_clipping_does_not_blank_media_rows(binary, test_environment, counter):
    args = [
        str(binary),
        "--quiet",
        "--no-check-update",
        "mirror",
        "--test-pattern",
        "0",
        "--width",
        "100",
        "--height",
        "30",
        "--renderer",
        "glyph",
        "--palette",
        "custom",
        "--palette-chars",
        "@",
        "--color-mode",
        "none",
        f"--fps-counter={'true' if counter else 'false'}",
        "--splash-screen=false",
        "--audio=false",
    ]
    term = Terminal(
        args, rows=20, cols=80, terminal_replies=True, environment=test_environment
    )
    try:
        term.expect(
            lambda _: all(line[:60] == "@" * 60 for line in term.screen.display),
            "Width-clipped frames did not fill the visible rows",
            timeout=20,
        )
        assert_media_rows_are_not_erased(term)
    finally:
        term.close()


@pytest.mark.parametrize("color_mode", ["none", "truecolor"])
def test_exact_fit_media_keeps_bottom_right_cell(binary, test_environment, color_mode):
    args = [
        str(binary),
        "--quiet",
        "--no-check-update",
        "mirror",
        "--test-pattern",
        "0",
        "--renderer",
        "glyph",
        "--palette",
        "custom",
        "--palette-chars",
        "@",
        "--color-mode",
        color_mode,
        "--splash-screen=false",
        "--audio=false",
    ]
    term = Terminal(
        args, rows=100, cols=200, terminal_replies=True, environment=test_environment
    )
    try:
        term.expect(
            lambda _: all(row[:200] == "@" * 200 for row in term.screen.display),
            "Exact-fit media lost the bottom or right terminal cell",
            timeout=20,
        )
        raw = "".join(term.raw)
        frames = re.findall(r"\x1b\[\?2026h(.*?)\x1b\[\?2026l", raw, re.DOTALL)
        assert frames, "No synchronized media frame was captured"
        assert "\x1b[J" not in frames[-1], (
            "Exact-height frame erased its bottom-right cell"
        )
    finally:
        term.close()


def test_fps_overlay_fits_without_wrapping(binary, test_environment):
    args = [
        str(binary),
        "--quiet",
        "--no-check-update",
        "mirror",
        "--test-pattern",
        "1",
        "--width",
        "40",
        "--height",
        "20",
        "--fps-counter=true",
        "--splash-screen=false",
        "--audio=false",
    ]
    term = Terminal(
        args, rows=20, cols=80, terminal_replies=True, environment=test_environment
    )
    try:
        term.expect(
            lambda text: "FPS:" in text, "FPS overlay was not rendered", timeout=15
        )
        raw = "".join(term.raw)
        assert "FPS:" in raw
        assert "\x1b[1;70H" in raw, (
            "FPS overlay did not reserve its full 11-column width"
        )
        assert "\x1b[1;71H" not in raw, "FPS overlay starts too far right and wraps"
    finally:
        term.close()


@pytest.mark.performance
@pytest.mark.parametrize(
    "source_args",
    [
        pytest.param(("--test-pattern", "1"), id="test-pattern"),
        pytest.param(("--fft", "--file", str(TONE_VIDEO), "--loop"), id="fft"),
    ],
)
def test_fps_toggle_does_not_halve_media_rate(binary, test_environment, source_args):
    environment = test_environment.copy()
    environment["ASCII_CHAT_FPS_COUNTER"] = "false"
    args = [
        str(binary),
        "--quiet",
        "--no-check-update",
        "mirror",
        *source_args,
        "--no-audio-playback",
        "--renderer",
        "luminance",
        "--width",
        "40",
        "--height",
        "20",
        "--fps",
        "60",
        "--splash-screen=false",
        "--audio=false",
    ]
    term = Terminal(
        args, rows=20, cols=80, terminal_replies=True, environment=environment
    )
    try:
        term.expect(
            lambda _: "\x1b[?2026l" in "".join(term.raw),
            "Media did not start rendering",
            timeout=15,
        )
        term.pump(1)
        term.pump(1)
        term.raw.clear()
        term.write("-")
        term.expect(
            lambda text: "FPS:" in text,
            "FPS counter did not appear after '-'",
            timeout=5,
        )
        start = time.monotonic()
        frame_counts = []
        synchronized_overlay_counts = []
        missing_labels = 0
        previous_raw_length = 0
        while time.monotonic() - start < 25:
            term.pump(0.25)
            if not any("FPS:" in row for row in term.screen.display):
                missing_labels += 1
            raw = "".join(term.raw)
            new_output = raw[previous_raw_length:]
            previous_raw_length = len(raw)
            frame_counts.append(new_output.count("\x1b[r\x1b[H"))
            synchronized_frames = re.findall(
                r"\x1b\[\?2026h(.*?)\x1b\[\?2026l", new_output, re.DOTALL
            )
            synchronized_overlay_counts.append(
                sum("FPS:" in frame for frame in synchronized_frames)
            )
        values = [
            int(value) for value in re.findall(r"FPS:\s*(\d{1,3})", "".join(term.raw))
        ]
        assert values, "FPS counter did not appear after '-'"
        assert sum(frame_counts[-5:]) >= 5, (
            f"Media rendering stopped after toggle: {frame_counts}"
        )
        assert sum(synchronized_overlay_counts[-5:]) >= sum(frame_counts[-5:]) - 5, (
            f"FPS overlay was outside synchronized frames: frames={frame_counts}, overlays={synchronized_overlay_counts}"
        )
        assert missing_labels == 0, (
            f"FPS label disappeared from the terminal screen {missing_labels} times"
        )
        assert len(values) >= 10, (
            f"FPS counter did not produce a sustained reading: {values}"
        )
        steady_values = values[len(values) // 5 :]
        # Ignore startup samples and allow occasional scheduler delays.
        assert sorted(steady_values)[len(steady_values) // 10] >= 52, (
            f"FPS value stayed below the 60 FPS target: {values}"
        )
        assert (
            sum(value >= 55 for value in steady_values) / len(steady_values) >= 0.8
        ), f"FPS value was not sustained near 60: {values}"
    finally:
        term.close()


def test_large_height_only_frame_keeps_presenting(binary, test_environment):
    args = [
        str(binary),
        "--quiet",
        "--no-check-update",
        "mirror",
        "--test-pattern",
        "1",
        "--width",
        "200",
        "--height",
        "100",
        "--renderer",
        "glyph",
        "--stabilize",
        "--fps-counter",
        "--splash-screen=false",
        "--audio=false",
    ]
    term = Terminal(args, rows=70, cols=280, environment=test_environment)
    values = []
    tail = ""
    try:
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            try:
                chunk = term.output.get(timeout=0.2)
            except queue.Empty:
                continue
            text = tail + chunk
            if "\x1b]11;?\x1b\\" in text:
                term.write("\x1b]11;rgb:0000/0000/0000\x1b\\")
            values.extend(int(value) for value in re.findall(r"FPS:\s*(\d{1,3})", text))
            tail = text[-16:]
        # A low floor catches the multi-second presentation stalls without
        # requiring a particular frame rate from a shared test machine.
        assert any(value >= 10 for value in values), (
            f"FPS counter never reached 10: {values[-20:]}"
        )
    finally:
        term.close()


@pytest.mark.parametrize("visualization", ["--waveform", "--fft"])
def test_audio_visualization_rows_do_not_shift(binary, test_environment, visualization):
    args = [
        str(binary),
        "--quiet",
        "--no-check-update",
        "mirror",
        "--test-audio",
        visualization,
        "--width",
        "200",
        "--height",
        "100",
        "--splash-screen=false",
        "--audio=false",
    ]
    term = Terminal(
        args, rows=110, cols=200, terminal_replies=True, environment=test_environment
    )
    frames = []
    buffer = ""
    try:
        deadline = time.monotonic() + 25
        while time.monotonic() < deadline and len(frames) < 12:
            try:
                chunk = term.output.get(timeout=0.2)
            except queue.Empty:
                continue
            buffer += chunk
            last_end = 0
            for match in re.finditer(
                r"\x1b\[\?2026h(.*?)\x1b\[\?2026l", buffer, re.DOTALL
            ):
                frames.append(match.group(1))
                last_end = match.end()
            if last_end:
                buffer = buffer[last_end:]
            elif len(buffer) > 2 * 1024 * 1024:
                start = buffer.rfind("\x1b[?2026h")
                buffer = buffer[start:] if start >= 0 else ""
        assert len(frames) >= 10, (
            f"Audio visualization stopped rendering: {len(frames)} frames"
        )
        for frame in frames:
            assert not re.search(r"(?<!\r)\n", frame), (
                "Audio visualization emitted a bare newline and can vertically shift"
            )
    finally:
        term.close()
