#!/usr/bin/env python3
"""Render two 80x32 captured ANSI streams as a side-by-side MP4."""

import argparse
from pathlib import Path
import subprocess
from PIL import Image, ImageDraw, ImageFont
import render_glyph_comparisons as render

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("left", type=Path, help="baseline ANSI frame log")
parser.add_argument("right", type=Path, help="comparison ANSI frame log")
parser.add_argument("output", type=Path, help="output MP4 path")
parser.add_argument("font", type=Path, help="font file")
args = parser.parse_args()
output = args.output
font = ImageFont.truetype(str(args.font), 16)
label = ImageFont.truetype(str(args.font), 20)
encoder = subprocess.Popen(
    [
        "ffmpeg",
        "-y",
        "-v",
        "error",
        "-f",
        "rawvideo",
        "-pix_fmt",
        "rgb24",
        "-s",
        "1600x680",
        "-r",
        "8",
        "-i",
        "-",
        "-an",
        "-c:v",
        "libx264",
        "-crf",
        "22",
        "-preset",
        "fast",
        "-pix_fmt",
        "yuv420p",
        "-movflags",
        "+faststart",
        str(output),
    ],
    stdin=subprocess.PIPE,
)
count = 0
pipe = encoder.stdin
assert pipe is not None
try:
    for a, b in zip(render.frames(args.left, font), render.frames(args.right, font)):
        canvas = Image.new("RGB", (1600, 680), "#111318")
        canvas.paste(a, (0, 40))
        canvas.paste(b, (800, 40))
        draw = ImageDraw.Draw(canvas)
        draw.text((16, 8), "Current luminance renderer", font=label, fill="white")
        draw.text((816, 8), "Experimental glyph matching", font=label, fill="white")
        if count == 48:
            canvas.save(output.with_suffix(".png"))
        pipe.write(canvas.tobytes())
        count += 1
        if count % 40 == 0:
            print(f"rendered {count} frames", flush=True)
finally:
    pipe.close()
    code = encoder.wait()
if code or count == 0:
    raise SystemExit(f"encoding failed: {code}, frames={count}")
print(f"wrote {count} frames ({count / 8:.1f} seconds)")
