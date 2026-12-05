"""Verify every complete native terminal update retains its enabled FPS overlay."""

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
from ascii_chat_tests.cli import cli_command

import argparse
from pathlib import Path
import re
import time

from ascii_chat_tests.terminal import CaptureScreen, CaptureStream, Terminal


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--artifacts", type=Path, required=True)
    parser.add_argument(
        "--render-mode",
        choices=["foreground", "background", "half-block"],
        default="foreground",
    )
    parser.add_argument("--seconds", type=float, default=12)
    parser.add_argument("--rows", type=int, default=73)
    parser.add_argument("--cols", type=int, default=286)
    args = parser.parse_args()
    args.artifacts.mkdir(parents=True, exist_ok=True)
    term = Terminal(
        cli_command(
            str(args.binary.resolve()),
            "--log-level",
            "warn",
            "--log-file",
            str((args.artifacts / "application.log").resolve()),
            "mirror",
            "--test-pattern",
            "--audio=false",
            "--fps",
            "60",
            "--fps-counter",
            "--splash-screen=false",
            "--color-mode",
            "truecolor",
            "--render-mode",
            args.render_mode,
        ),
        rows=args.rows,
        cols=args.cols,
        terminal_replies=True,
    )
    total = 0
    try:
        for attempt in range(2):
            term.expect(
                lambda text: re.search(r"FPS:\s*\d+", text.splitlines()[0]),
                "Counter enabled",
                timeout=45,
            )
            term.raw.clear()
            deadline = time.monotonic() + args.seconds
            while time.monotonic() < deadline:
                term.pump(0.05)
            raw = "".join(term.raw)
            (args.artifacts / f"updates-{attempt}.ansi").write_bytes(raw.encode())
            # Apply each complete transaction to a terminal emulator. Checking
            # only occasional screenshots misses counters erased between frames.
            screen = CaptureScreen(args.cols, args.rows)
            stream = CaptureStream(screen)
            updates = re.findall(r"\x1b\[\?2026h(.*?)\x1b\[\?2026l", raw, re.S)
            assert len(updates) >= 10, (
                "Missing synchronized media updates",
                len(updates),
            )
            # Check intermediate writes too. A complete-frame-only assertion
            # misses the counter being erased while hundreds of KB of art arrive.
            stream.feed(updates[0])
            for update in updates[1:]:
                for offset in range(0, len(update), 4096):
                    stream.feed(update[offset : offset + 4096])
                    assert re.search(r"FPS:\s*\d+", screen.display[0]), screen.display[
                        0
                    ]
            total += len(updates)
            term.write("-")
            term.expect(
                lambda text: "FPS:" not in text.splitlines()[0], "Counter disabled"
            )
            if attempt == 0:
                term.write("-")
        term.interrupt()
    finally:
        term.close()
    result = f"PASS {args.render_mode}: enabled FPS overlay retained in all {total} complete and partial terminal updates; toggle-off clears it\n"
    (args.artifacts / "result.txt").write_text(result, encoding="utf-8")
    print(result, end="")


if __name__ == "__main__":
    main()
