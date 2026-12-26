"""Keep multicall compiler tools invoked through their intended names."""

import os
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[4]


@pytest.mark.skipif(os.name == "nt", reason="POSIX executable symlinks")
def test_cached_child_preserves_llvm_ranlib_name(tmp_path):
    llvm_ar = shutil.which("llvm-ar-23") or shutil.which("llvm-ar")
    if not llvm_ar:
        pytest.skip("LLVM archiver is unavailable")
    tools = tmp_path / "tools"
    tools.mkdir()
    for name in ("llvm-ar", "llvm-ranlib"):
        (tools / name).symlink_to(Path(llvm_ar).resolve())
    source = tmp_path / "source"
    data = source / "icu"
    data.mkdir(parents=True)
    (data / "icu_idna_data.c").write_text(
        "const unsigned char asciichat_icu_idna_data[] = {42};\n", encoding="utf-8"
    )
    (source / "main.c").write_text(
        "extern const unsigned char asciichat_icu_idna_data[];\n"
        "int main(void) { return asciichat_icu_idna_data[0] != 42; }\n",
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(tool_symlinks C)
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache").as_posix()}")
include("{ROOT.as_posix()}/cmake/utils/CachedChildLibrary.cmake")
asciichat_cached_child_library(icu "{ROOT.as_posix()}/cmake/deps/icu-data"
  "${{CMAKE_CURRENT_SOURCE_DIR}}/icu" ICU_DATA_SOURCE_DIR icu-data icu-data icu-idna-data child)
add_executable(app main.c)
target_link_libraries(app PRIVATE icu-data)
''',
        encoding="utf-8",
    )
    build = tmp_path / "build"
    subprocess.run(
        [
            "cmake",
            "-G",
            "Ninja",
            "-S",
            str(source),
            "-B",
            str(build),
            f"-DCMAKE_AR={tools / 'llvm-ar'}",
            f"-DCMAKE_RANLIB={tools / 'llvm-ranlib'}",
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    subprocess.run(
        ["cmake", "--build", str(build)], check=True, capture_output=True, text=True
    )
    subprocess.run([str(build / "app")], check=True)
