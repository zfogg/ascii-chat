"""Compile and run descriptor-redirection tests in a separate process."""

from pathlib import Path
import shutil
import subprocess
import sys

import pytest
from ascii_chat_tests.standalone import coverage_flags, standalone_output_directory

ROOT = Path(__file__).resolve().parents[4]
HERE = ROOT / "tests/standalone/log_io"
pytestmark = pytest.mark.unit


def test_log_io(c_compiler):
    if sys.platform == "win32":
        pytest.skip("POSIX descriptor fixture")
    with standalone_output_directory("log-io") as out:
        for name in (
            "ascii-chat/common/sync.h",
            "ascii-chat/log/log.h",
            "libplatform/compiler.h",
            "libplatform/system.h",
            "libplatform/terminal.h",
        ):
            dest = out / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_text('#include "stubs.h"\n', encoding="utf-8")
        shutil.copyfile(HERE / "stubs.h", out / "stubs.h")
        exe = out / "test"
        subprocess.run(
            [
                c_compiler,
                *coverage_flags(),
                "-pthread",
                "-I",
                str(out),
                "-I",
                str(ROOT / "include"),
                "-I",
                str(ROOT / "lib"),
                str(ROOT / "lib/log/io.c"),
                str(HERE / "test.c"),
                "-o",
                str(exe),
            ],
            check=True,
            cwd=out,
            timeout=60,
        )
        result = subprocess.run(
            [str(exe)], capture_output=True, text=True, timeout=15, check=True
        )
        assert result.stdout == "stdout restored\n"
        assert result.stderr == "stderr restored\n"
