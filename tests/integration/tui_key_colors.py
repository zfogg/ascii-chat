"""Check key, number, and separator colors in the help and sync screens."""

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
import os
import re
from pathlib import Path
import tempfile

from ascii_chat_tests.terminal import Terminal


def check_span(term, label, span, color):
    pattern = re.compile(r"\s+".join(re.escape(part) for part in label.split()))
    matches = [(i, pattern.search(text)) for i, text in enumerate(term.screen.display)]
    row, match = next(((i, match) for i, match in matches if match), (None, None))
    assert row is not None and match is not None, (
        label,
        "\n".join(term.screen.display),
    )
    col = term.screen.display[row].index(span, match.start())
    actual = [term.screen.buffer[row][col + i].fg for i in range(len(span))]
    assert actual == [color] * len(span), (label, span, actual, color)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--artifacts", type=Path)
    args = parser.parse_args()
    previous = os.environ.copy()
    with tempfile.TemporaryDirectory(prefix="ascii-key-colors-") as directory:
        root = Path(directory)
        for key in list(os.environ):
            if key.startswith("ASCII_CHAT_"):
                del os.environ[key]
        os.environ.update(
            HOME=str(root),
            USERPROFILE=str(root),
            APPDATA=str(root),
            XDG_CONFIG_HOME=str(root),
        )
        try:
            for mode in ("truecolor", "none"):
                term = Terminal(
                    cli_command(
                        str(args.binary.resolve()),
                        "--log-file",
                        str(root / "app.log"),
                        "mirror",
                        "--test-pattern",
                        "1",
                        "--audio=false",
                        "--splash-screen=false",
                        "--fps",
                        "10",
                        "--color-mode",
                        mode,
                    ),
                    rows=36,
                    cols=110,
                )
                try:
                    term.pump(2)
                    term.write("?")
                    term.expect(
                        lambda text: "Press ? to close" in text, "Missing help footer"
                    )
                    key = "f0cc91" if mode == "truecolor" else "default"
                    number = "c8a0d8" if mode == "truecolor" else "default"
                    for label, span, color in (
                        ("m / M", "m", key),
                        ("m / M", "M", key),
                        ("m / M", "/", "default"),
                        ("Close overlay / Quit app", "/", "default"),
                        ("Esc    Close", "Esc", key),
                        ("(1) Matrix", "1", key),
                        ("(1) Matrix", "(", "default"),
                        ("(z) Zalgo", "z", key),
                        ("Volume :", "100", number),
                        ("Volume up/down (10%)", "10", number),
                        ("Press ? to close", "?", key),
                        ("-      FPS counter", "-", key),
                        ("=      Running app statistics TUI", "=", key),
                        ("0      C code sync primitives TUI", "0", key),
                        ("FPS counter", "FPS counter", "default"),
                        ("w / W", "w", key),
                        ("w / W", "W", key),
                        ("w / W", "/", "default"),
                        (
                            "Running app statistics TUI",
                            "Running app statistics TUI",
                            "default",
                        ),
                    ):
                        # Volume is a value after the label, rather than part of it.
                        if label == "Volume :":
                            label = next(
                                line.strip()
                                for line in term.screen.display
                                if label in line
                            )
                        check_span(term, label, span, color)
                    descriptions = (
                        "Toggle this help screen TUI",
                        "Live log viewer/searcher TUI",
                        "Close overlay / Quit app",
                        "TUI to open media from path or URL",
                        "Open from clipboard",
                        "Queue dropped/pasted media",
                        "Previous/next media (restart)",
                        "Mute/Unmute audio",
                        "Volume up/down (10%)",
                        "Cycle color mode",
                        "Cycle color filter",
                        "Flip webcam horizontally",
                        "Flip webcam vertically",
                        "Toggle Face Follow",
                        "Cycle render mode",
                        "FPS counter",
                        "Running app statistics TUI",
                        "C code sync primitives TUI",
                    )
                    positions = [
                        next(
                            (row, line.index(label))
                            for row, line in enumerate(term.screen.display)
                            if label in line
                        )
                        for label in descriptions
                    ]
                    assert len({col for _, col in positions}) == 1, positions
                    for binding in ("F12", "0"):
                        description = (
                            "Version update checker TUI"
                            if binding == "F12"
                            else "C code sync primitives TUI"
                        )
                        check_span(term, binding + " " + description, binding, key)
                    check_span(term, "(2) Audio Waveform", "2", key)
                    check_span(term, "(2) Audio Waveform", ")", "default")
                    if args.artifacts and mode == "truecolor":
                        from sync_tui_modes import capture

                        capture(term, args.artifacts, "keyboard-help-aligned")
                        from PIL import Image
                        import time

                        frames, timestamps = [], []
                        for index in range(12):
                            term.pump(0.08)
                            timestamps.append(time.monotonic())
                            name = f"keyboard-help-frame-{index:02d}"
                            capture(term, args.artifacts, name)
                            with Image.open(args.artifacts / f"{name}.png") as image:
                                frames.append(image.copy())
                        durations = [
                            round((later - earlier) * 1000)
                            for earlier, later in zip(timestamps, timestamps[1:])
                        ]
                        frames[0].save(
                            args.artifacts / "keyboard-help-animated.gif",
                            save_all=True,
                            append_images=frames[1:],
                            duration=durations + durations[-1:],
                            loop=0,
                        )
                    term.write("0")
                    term.expect(
                        lambda text: (
                            "Home/End" in text and "Keyboard Shortcuts" not in text
                        ),
                        "Missing sync footer",
                    )
                    for label in ("0/Esc", "Left/Right", "Up/Down", "Home/End"):
                        first, second = label.split("/")
                        check_span(term, label, first, number if first == "0" else key)
                        check_span(term, label, second, key)
                        check_span(term, label, "/", "default")
                    print(
                        f"PASS {mode}: help and sync key/number/separator colors",
                        flush=True,
                    )
                finally:
                    term.close()
        finally:
            os.environ.clear()
            os.environ.update(previous)


if __name__ == "__main__":
    main()
