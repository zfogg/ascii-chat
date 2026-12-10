"""Keep deliberate libstdc++ integer wrapping separate from project diagnostics."""

from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.unit
def test_libstdcxx_ignorelist_preserves_project_integer_checks(tmp_path, c_compiler):
    if sys.platform != "linux":
        pytest.skip("Linux Clang integer sanitizer fixture")
    compiler_version = subprocess.check_output([c_compiler, "--version"], text=True)
    if "clang" not in compiler_version.lower():
        pytest.skip("Requires Clang's integer checks")

    source = tmp_path / "integer.cpp"
    source.write_text(
        """
#include <string>

#ifdef __GLIBCXX__
#include <ext/atomicity.h>
#endif

int main(int argc, char **) {
  if (argc == 1) {
#ifdef __GLIBCXX__
    _Atomic_word refs = 2;
    if (__gnu_cxx::__exchange_and_add_single(&refs, -1) != 2 || refs != 1)
      return 1;
#endif
    return std::string("a").compare(std::string("aa")) >= 0;
  }
  if (argc == 2) {
    volatile unsigned length = 0;
    return length - 1 == 0;
  }
  volatile int count = -1;
  volatile unsigned converted = count;
  return converted == 0;
}
""",
        encoding="utf-8",
    )
    root = Path(__file__).resolve().parents[4]
    ignorelist = root / "cmake/platform/libstdcxx-integer.ignore"
    binary = tmp_path / "integer"
    subprocess.run(
        [
            c_compiler,
            "-std=c++17",
            "-fsanitize=integer",
            "-fno-sanitize-recover=integer",
            f"-fsanitize-ignorelist={ignorelist}",
            str(source),
            "-lstdc++",
            "-o",
            str(binary),
        ],
        check=True,
        timeout=30,
    )
    subprocess.run([binary], check=True, timeout=10)
    for args, diagnostic in (
        (["wrap"], "unsigned integer overflow"),
        (["convert", "sign"], "implicit conversion"),
    ):
        result = subprocess.run(
            [binary, *args], capture_output=True, text=True, timeout=10
        )
        assert result.returncode != 0
        assert diagnostic in result.stderr
