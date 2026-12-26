"""Generate the optional-codec smoke fixture: python codec_fixture.py OUTPUT.mkv."""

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

import argparse
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--broken-video", action="store_true")
    args = parser.parse_args()
    lavfi_fixture(
        ["testsrc=size=64x64:rate=10", "sine=frequency=440"],
        str(args.output),
        ffmpeg_options=["-v", "error"],
        output_options=["-t", "1", "-c:v", "ffv1", "-c:a", "pcm_s16le", "-y"],
    )
    data = args.output.read_bytes()
    if args.broken_video:
        offset = data.index(b"00dc", data.index(b"movi") + 4)
        size = int.from_bytes(data[offset + 4 : offset + 8], "little")
        assert 0 < size <= len(data) - offset - 8
        data = data[: offset + 8] + b"\xff" * size + data[offset + 8 + size :]
    else:
        assert b"A_PCM/INT/LIT" in data
        data = data.replace(b"A_PCM/INT/LIT", b"A_BAD/INT/LIT")
    args.output.write_bytes(data)


if __name__ == "__main__":
    main()
