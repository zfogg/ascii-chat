#!/usr/bin/env python3
"""Render an ascii-chat test pattern and check that the PNG has visible content."""

import argparse
from pathlib import Path
import subprocess
import sys
from tempfile import mkdtemp


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    root = Path(__file__).resolve().parents[2]
    name = "ascii-chat.exe" if sys.platform == "win32" else "ascii-chat"
    parser.add_argument("--binary", type=Path, default=root / "build" / "bin" / name)
    parser.add_argument(
        "--matrix", action="store_true", help="render with the Matrix font"
    )
    args = parser.parse_args()

    from PIL import Image, ImageStat

    work = Path(mkdtemp(prefix="ascii-chat-render-png-"))
    image_path = work / "render.png"
    log = work / "console.log"
    print(f"Artifacts: {work}", flush=True)
    command = [
        str(args.binary.resolve()),
        "--check-update=false",
        "mirror",
        "--test-pattern",
        "--snapshot",
        "--snapshot-delay",
        "1" if args.matrix else "0",
        "--width",
        "50",
        "--height",
        "30",
        "--render-file",
        str(image_path),
        "--splash-screen=false",
    ]
    if args.matrix:
        command.append("--matrix")
    try:
        with log.open("wb") as stream:
            subprocess.run(
                command, timeout=15, check=True, stdout=stream, stderr=subprocess.STDOUT
            )
        with Image.open(image_path) as png:
            image = png.convert("RGB")
            means = ImageStat.Stat(image).mean
            colors = image.getcolors(maxcolors=5)
            print(
                f"{image.width} × {image.height}, mean RGB "
                + ", ".join(f"{channel:.1f}" for channel in means)
            )
            dark = max(means) < 5 if args.matrix else sum(means) / len(means) < 10
            if dark or (colors is not None and len(colors) <= 1):
                raise ValueError("render is too dark or consists of one color")
        return 0
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"probe-render-png: {error}; see {log}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
