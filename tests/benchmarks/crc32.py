"""Test real CRC/CPU sources without Criterion or other project dependencies.

Usage: uv run --frozen python tests/benchmarks/crc32.py [--cc clang] [--sanitize] [--bench]
Builds runtime dispatch, hardware-disabled, and simulated no-CRC CPU variants.
The benchmark compares the old bitwise/bytewise algorithms with the new paths;
it is a microbenchmark, not an end-to-end network throughput measurement.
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
import pathlib
import platform
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[2]
HERE = ROOT / "tests/standalone/crc32"

from ascii_chat_tests.standalone import coverage_flags, standalone_output_directory

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--cc", default="clang")
parser.add_argument("--sanitize", action="store_true")
parser.add_argument("--bench", action="store_true")
args = parser.parse_args()
if args.sanitize and args.bench:
    parser.error("Run benchmarks separately from sanitizer instrumentation")
arch = platform.machine().lower()
baseline = (
    ["-march=x86-64"]
    if arch in ("amd64", "x86_64")
    else (["-march=armv8-a"] if arch in ("arm64", "aarch64") else [])
)
with standalone_output_directory("crc32") as out:
    masked_cpu = out / "masked_cpu.c"
    masked_cpu.write_text(
        "#include <libplatform/cpu.h>\n"
        "unsigned crc32_test_probes;\n"
        "uint32_t platform_cpu_features(void) { ++crc32_test_probes; return 0; }\n"
    )
    for name, defines, cpu in [
        (
            "auto",
            ["-DHAVE_CRC32_HW"],
            ROOT / "deps/ascii-chat-deps/libplatform/lib/cpu.c",
        ),
        ("disabled", [], ROOT / "deps/ascii-chat-deps/libplatform/lib/cpu.c"),
        ("masked", ["-DHAVE_CRC32_HW", "-DTEST_MASKED_CPU"], masked_cpu),
    ]:
        exe = out / (name + (".exe" if os.name == "nt" else ""))
        command = [
            args.cc,
            "-std=c17",
            *(["-O3", "-g0", "-DNDEBUG"] if args.bench else ["-O2"]),
            "-Wall",
            "-Wextra",
            "-Werror",
            *([] if args.bench else coverage_flags()),
            *baseline,
            *defines,
            "-I",
            str(ROOT / "include"),
            "-I",
            str(ROOT / "deps/ascii-chat-deps/libplatform/include"),
            str(ROOT / "lib/network/crc32.c"),
            str(cpu),
            str(HERE / "test.c"),
            "-o",
            str(exe),
        ]
        if args.sanitize:
            command += ["-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        subprocess.run(command, check=True, cwd=out)
        subprocess.run(
            [str(exe), *(["--bench"] if args.bench and name == "auto" else [])],
            check=True,
        )
        print(f"PASS: {name}", flush=True)
