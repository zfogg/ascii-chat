"""Measure native live-frame latency and the displayed FPS through a real terminal.

Use --webcam for hardware capture; the default uses the generated test pattern.
Requires pyte and pexpect on POSIX. Windows uses a hidden console.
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

import argparse
import os
from pathlib import Path
import re
import statistics
import tempfile
import time
from ascii_chat_tests.terminal import Terminal

if os.name == "nt":
    from windows_console import WindowsConsole as Terminal


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--webcam", action="store_true")
    parser.add_argument("--fps", type=int, default=60)
    parser.add_argument("--with-audio", action="store_true")
    parser.add_argument("--check-input", action="store_true")
    parser.add_argument("--duration", type=float, default=10)
    parser.add_argument("--rows", type=int, default=30)
    parser.add_argument("--cols", type=int, default=100)
    parser.add_argument("--artifacts", type=Path, required=True)
    args = parser.parse_args()
    args.artifacts.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="ascii-frame-latency-") as directory:
        log = Path(directory) / "application.log"
        term = Terminal(
            [
                str(args.binary.resolve()),
                "--log-level",
                "debug",
                "--no-check-update",
                "--log-file",
                str(log),
                "mirror",
                *([] if args.webcam else ["--test-pattern"]),
                "--fps",
                str(args.fps),
                *(["--volume", "0"] if args.with_audio else ["--audio=false"]),
                "--fps-counter",
                "--color-mode",
                "truecolor",
                "--splash-screen=false",
            ],
            rows=args.rows,
            cols=args.cols,
        )
        rates = []
        try:
            term.expect(
                lambda text: re.search(r"FPS:\s*[1-9]", text),
                "Live source must present acquired frames",
                timeout=90,
            )
            deadline = time.monotonic() + args.duration
            while time.monotonic() < deadline:
                text = term.pump(0.1)
                match = re.search(r"FPS:\s*(\d+)", text)
                if match:
                    rates.append(int(match[1]))
            if args.check_input:
                for attempt in range(3):
                    started = time.monotonic()
                    term.write("o")
                    while True:
                        text = (
                            getattr(term, "read_text")()
                            if os.name == "nt"
                            else term.pump(0.005)
                        )
                        if "Open media:" in text:
                            break
                        assert time.monotonic() - started < 5, (
                            "Open media prompt stalled"
                        )
                        time.sleep(0.005)
                    elapsed = time.monotonic() - started
                    print(
                        f"input probe {attempt + 1}: {elapsed * 1000:.1f}ms", flush=True
                    )
                    assert elapsed < 0.25, (
                        "Input was delayed after sustained rendering",
                        elapsed,
                    )
                    term.write("\x1b")
                    term.expect(
                        lambda text: (
                            "Open media:" not in text and "FPS:" in text.splitlines()[0]
                        ),
                        "Escape restores live media",
                    )
                    time.sleep(0.3)
            term.interrupt()
        finally:
            term.close()
            if log.exists():
                (args.artifacts / "application.log").write_bytes(log.read_bytes())
        content = log.read_text(encoding="utf-8")
        assert "[PIPELINE_ENCODE] Starting encode thread" not in content, (
            "Live preview started a recording queue"
        )
        acquired = [
            float(v)
            for v in re.findall(r"LIVE_FRAME: capture_to_publish_ms=([0-9.]+)", content)
        ]
        presented = [
            float(v)
            for v in re.findall(
                r"FRAME_PRESENT: id=\d+ submit_to_stdout_ms=([0-9.]+)", content
            )
        ]
        camera_age = [
            float(v)
            for v in re.findall(r"CAMERA_FRAME: backlog_ms=([0-9.]+) read_ms", content)
        ]
        driver_age = [float(v) for v in re.findall(r"device_age_ms=([0-9.]+)", content)]
        assert len(acquired) >= 3 and len(presented) >= 3, (
            "Insufficient completed-frame timing samples"
        )

        def p95(values):
            return sorted(values)[int((len(values) - 1) * 0.95)]

        assert p95(acquired) + p95(presented) < 500, (
            "Live frame backlog exceeds 500ms",
            acquired,
            presented,
        )
        if args.webcam and os.name == "nt":
            assert len(camera_age) >= 3, "Missing camera-device timestamp evidence"
            assert max(camera_age) <= 33, (
                "Stale camera samples reached conversion",
                camera_age,
            )
            if driver_age:
                assert p95(driver_age) < 100, (
                    "Camera conversion introduced excessive device-frame age",
                    driver_age,
                )
        assert rates and statistics.median(rates) > min(5, args.fps / 2), (
            "Live rendering is too slow",
            rates,
        )
        result = (
            f"PASS {'webcam' if args.webcam else 'test-pattern'}: "
            f"displayed_fps_median={statistics.median(rates):.1f} "
            f"capture_to_publish_p95_ms={p95(acquired):.2f} "
            f"publish_to_stdout_p95_ms={p95(presented):.2f} "
            f"camera_backlog_max_ms={max(camera_age, default=0):.2f} "
            f"driver_age_p95_ms={p95(driver_age) if driver_age else 'unavailable'}\n"
        )
        (args.artifacts / "result.txt").write_text(result, encoding="utf-8")
        print(result, end="")


if __name__ == "__main__":
    main()
