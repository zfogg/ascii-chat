"""Keep dependency build artifacts and patch bookkeeping out of the cache root."""

from pathlib import Path
import hashlib
import os
import platform
import shutil
import subprocess
import tarfile

import pytest

ROOT = Path(__file__).resolve().parents[4]
pytestmark = pytest.mark.unit


def _assert_cached_build_reused(stdout: str) -> None:
    assert (
        "ninja: no work to do" in stdout or "Cached dependency artifact hit (" in stdout
    ), stdout


@pytest.mark.parametrize("shared", [False, True])
@pytest.mark.skipif(
    platform.system() != "Linux" or not shutil.which("clang"),
    reason="requires Linux and Clang",
)
def test_opus_cached_child_preserves_link_requirements(tmp_path, shared):
    source = tmp_path / "source"
    upstream = tmp_path / "opus source"
    (upstream / "include").mkdir(parents=True)
    source.mkdir()
    (upstream / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.30)\nproject(opus C)\n"
        'file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include")\n'
        "if(OPUS_BUILD_SHARED_LIBRARY)\n  set(BUILD_SHARED_LIBS ON)\nendif()\n"
        "add_library(opus opus.c)\n"
        "if(OPUS_BUILD_SHARED_LIBRARY)\n  target_link_libraries(opus PRIVATE m)\nendif()\n",
        encoding="utf-8",
    )
    (upstream / "opus.c").write_text(
        "#include <math.h>\ndouble opus_fixture(double x) { return sqrt(x); }\n",
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "double opus_fixture(double); int main(void) { volatile double v = 4; return opus_fixture(v) != 2; }\n",
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(opus_cache_fixture C)
set(ASCIICHAT_BUILD_DEPS_FROM_SOURCE ON)
set(BUILD_SHARED_LIBS {"ON" if shared else "OFF"})
set(DEPENDENCY_CACHE_ROOT "{(tmp_path / "cache").as_posix()}")
set(FETCHCONTENT_SOURCE_DIR_OPUS "{upstream.as_posix()}")
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
include("{ROOT.as_posix()}/cmake/deps/Opus.cmake")
add_executable(smoke main.c)
target_link_libraries(smoke PRIVATE opus)
''',
        encoding="utf-8",
    )
    environment = os.environ.copy()
    environment["CMAKE_BUILD_PARALLEL_LEVEL"] = "1"
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                f"-DCMAKE_C_COMPILER={shutil.which('clang')}",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build), "--target", "smoke"],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        subprocess.run([str(build / "smoke")], check=True)
        if name == "second":
            assert "ninja: no work to do" in result.stdout
            assert "Building C object upstream/CMakeFiles/opus.dir" not in result.stdout


@pytest.mark.parametrize("shared", [False, True])
@pytest.mark.skipif(
    platform.system() != "Linux" or not shutil.which("clang"),
    reason="requires Linux and Clang",
)
def test_freetype_cached_child_preserves_link_requirements(tmp_path, shared):
    source = tmp_path / "source"
    upstream = tmp_path / "freetype source"
    (upstream / "include").mkdir(parents=True)
    source.mkdir()
    (upstream / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.30)\nproject(freetype C)\n"
        'file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include")\n'
        "add_library(freetype freetype.c)\n"
        "target_link_libraries(freetype PRIVATE m)\n",
        encoding="utf-8",
    )
    (upstream / "freetype.c").write_text(
        "#include <math.h>\ndouble ft_fixture(double x) { return sqrt(x); }\n",
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "double ft_fixture(double); int main(void) { volatile double v = 4; return ft_fixture(v) != 2; }\n",
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(freetype_cache_fixture C)
set(ASCIICHAT_BUILD_DEPS_FROM_SOURCE ON)
set(BUILD_SHARED_LIBS {"ON" if shared else "OFF"})
set(DEPENDENCY_CACHE_ROOT "{(tmp_path / "cache").as_posix()}")
set(FETCHCONTENT_SOURCE_DIR_FREETYPE "{upstream.as_posix()}")
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
include("{ROOT.as_posix()}/cmake/deps/FreeType2.cmake")
add_executable(smoke main.c)
target_link_libraries(smoke PRIVATE freetype)
''',
        encoding="utf-8",
    )
    environment = os.environ.copy()
    environment["CMAKE_BUILD_PARALLEL_LEVEL"] = "1"
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                f"-DCMAKE_C_COMPILER={shutil.which('clang')}",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build), "--target", "smoke"],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        subprocess.run([str(build / "smoke")], check=True)
        if name == "second":
            assert "ninja: no work to do" in result.stdout
            assert (
                "Building C object upstream/CMakeFiles/freetype.dir"
                not in result.stdout
            )


@pytest.mark.skipif(
    platform.system() != "Linux"
    or platform.machine() not in ("x86_64", "amd64")
    or not Path("/usr/lib/musl/include/stdlib.h").exists()
    or not shutil.which("clang"),
    reason="requires the Linux x86-64 Clang musl toolchain",
)
def test_fftw_musl_child_reused_by_new_parent(tmp_path):
    source = tmp_path / "source"
    upstream = tmp_path / "fftw source"
    (upstream / "api").mkdir(parents=True)
    source.mkdir()
    (upstream / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.30)\nproject(fftw C)\n"
        "add_library(fftw3f STATIC fftw.c)\n",
        encoding="utf-8",
    )
    (upstream / "fftw.c").write_text(
        "int fftw_fixture(void) { return 42; }\n", encoding="utf-8"
    )
    (upstream / "api/fftw3.h").write_text("int fftw_fixture(void);\n", encoding="utf-8")
    (source / "main.c").write_text(
        "#include <fftw3.h>\nint main(void) { return fftw_fixture() != 42; }\n",
        encoding="utf-8",
    )
    cache = tmp_path / "cache with ' quote"
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
set(DEPENDENCY_CACHE_ROOT "{cache.as_posix()}" CACHE PATH "" FORCE)
set(DEPENDENCY_CACHE_DEFER_TARGET_CONFIGURATION ON)
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
set(USE_MUSL ON)
set(DEPENDENCY_CACHE_MUSL ON)
set(DEPENDENCY_CACHE_COMPILER_HINT Clang)
cmake_utils_dependency_cache_configure()
set(CMAKE_TOOLCHAIN_FILE "{ROOT.as_posix()}/cmake/toolchains/Musl.cmake")
project(fftw_cache_fixture C)
set(FETCHCONTENT_SOURCE_DIR_FFTW "{upstream.as_posix()}")
include("{ROOT.as_posix()}/cmake/deps/FFTW.cmake")
add_executable(smoke main.c)
target_link_libraries(smoke PRIVATE fftw-float)
''',
        encoding="utf-8",
    )
    environment = os.environ.copy()
    environment["CMAKE_BUILD_PARALLEL_LEVEL"] = "1"
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                f"-DCMAKE_C_COMPILER={shutil.which('clang')}",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build), "--target", "smoke"],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        subprocess.run([str(build / "smoke")], check=True)
        if name == "second":
            assert "ninja: no work to do" in result.stdout
            assert (
                "Building C object upstream/CMakeFiles/fftw3f.dir" not in result.stdout
            )


@pytest.mark.parametrize("shared", [False, True])
@pytest.mark.skipif(
    platform.system() != "Linux" or not shutil.which("clang++"),
    reason="requires Linux and Clang C++",
)
def test_catch2_cached_child_preserves_exported_targets(tmp_path, shared):
    source = tmp_path / "source"
    upstream = tmp_path / "catch2 source"
    (upstream / "src").mkdir(parents=True)
    (upstream / "extras").mkdir()
    source.mkdir()
    (upstream / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.30)\nproject(Catch2 CXX)\n"
        "add_library(Catch2 src/catch.cpp)\n"
        "add_library(Catch2WithMain src/main.cpp)\n"
        "target_link_libraries(Catch2WithMain PUBLIC Catch2)\n",
        encoding="utf-8",
    )
    (upstream / "src/catch.cpp").write_text(
        "int cached_catch() { return 42; }\n", encoding="utf-8"
    )
    (upstream / "src/main.cpp").write_text(
        "int cached_catch(); int main() { return cached_catch() != 42; }\n",
        encoding="utf-8",
    )
    (upstream / "extras/Catch.cmake").write_text(
        "function(catch_discover_tests target)\n"
        "  add_test(NAME cached COMMAND ${target})\nendfunction()\n",
        encoding="utf-8",
    )
    (source / "dummy.cpp").write_text("int dummy() { return 0; }\n", encoding="utf-8")
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(catch2_cache_fixture C CXX)
set(BUILD_TESTS ON)
set(ASCIICHAT_TEST_FRAMEWORKS catch2)
set(CMAKE_DISABLE_FIND_PACKAGE_Catch2 TRUE)
set(BUILD_SHARED_LIBS {"ON" if shared else "OFF"})
set(DEPENDENCY_CACHE_ROOT "{(tmp_path / "cache").as_posix()}")
set(FETCHCONTENT_SOURCE_DIR_CATCH2 "{upstream.as_posix()}")
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
include("{ROOT.as_posix()}/cmake/deps/Catch2.cmake")
enable_testing()
add_executable(smoke dummy.cpp)
target_link_libraries(smoke PRIVATE Catch2::Catch2WithMain)
catch_discover_tests(smoke)
''',
        encoding="utf-8",
    )
    environment = os.environ.copy()
    environment["CMAKE_BUILD_PARALLEL_LEVEL"] = "1"
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                f"-DCMAKE_CXX_COMPILER={shutil.which('clang++')}",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build), "--target", "smoke"],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        subprocess.run(
            ["ctest", "--test-dir", str(build), "--output-on-failure"],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        if name == "second":
            assert "ninja: no work to do" in result.stdout
            assert "Building CXX object a/CMakeFiles/Catch2" not in result.stdout


@pytest.mark.parametrize("shared", [False, True])
@pytest.mark.skipif(
    platform.system() != "Linux" or not shutil.which("clang++"),
    reason="requires Linux and Clang C++",
)
def test_abseil_cached_child_exports_full_target_graph(tmp_path, shared):
    source = tmp_path / "source"
    upstream = tmp_path / "abseil source"
    source.mkdir()
    upstream.mkdir()
    (upstream / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.30)\nproject(absl CXX)\n"
        "foreach(name base strings extra)\n"
        '  add_library(${name} "${name}.cpp")\n'
        "  add_library(absl::${name} ALIAS ${name})\n"
        "  install(TARGETS ${name} EXPORT abslTargets)\n"
        "endforeach()\n",
        encoding="utf-8",
    )
    for name in ("base", "strings", "extra"):
        (upstream / f"{name}.cpp").write_text(
            f"int {name}() {{ return 1; }}\n", encoding="utf-8"
        )
    (source / "main.cpp").write_text(
        "int base(); int strings(); int extra(); "
        "int main() { return base() + strings() + extra() != 3; }\n",
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(abseil_cache_fixture C CXX)
set(ASCIICHAT_BUILD_DEPS_FROM_SOURCE ON)
set(BUILD_SHARED_LIBS {"ON" if shared else "OFF"})
set(DEPENDENCY_CACHE_ROOT "{(tmp_path / "cache").as_posix()}")
set(FETCHCONTENT_SOURCE_DIR_ABSEIL "{upstream.as_posix()}")
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
include("{ROOT.as_posix()}/cmake/deps/Abseil.cmake")
add_executable(smoke main.cpp)
target_link_libraries(smoke PRIVATE abseil absl::extra)
''',
        encoding="utf-8",
    )
    environment = os.environ.copy()
    environment["CMAKE_BUILD_PARALLEL_LEVEL"] = "1"
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Release",
                f"-DCMAKE_CXX_COMPILER={shutil.which('clang++')}",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build), "--target", "smoke"],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        subprocess.run([str(build / "smoke")], check=True)
        if name == "second":
            assert "ninja: no work to do" in result.stdout
            assert "Building CXX object a/CMakeFiles/" not in result.stdout


@pytest.mark.skipif(
    platform.system() != "Linux"
    or not Path("/usr/include/linux/types.h").exists()
    or not shutil.which("clang"),
    reason="requires Linux kernel headers and Clang",
)
def test_musl_kernel_headers_use_source_cache(tmp_path):
    source_cache = tmp_path / "cache/Debug/src/Linux-amd64-musl-clang"
    build_cache = tmp_path / "cache/Debug/build/Linux-amd64-musl-clang"
    script = tmp_path / "headers.cmake"
    script.write_text(
        f'''set(USE_MUSL ON)
set(DEPENDENCY_CACHE_SRC_DIR "{source_cache.as_posix()}")
set(MUSL_DEPS_DIR_STATIC "{build_cache.as_posix()}")
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER "{shutil.which("clang")}")
set(MUSL_INCLUDE_DIR /usr/lib/musl/include)
set(MUSL_TARGET x86_64-linux-musl)
include("{ROOT.as_posix()}/cmake/utils/MuslDep.cmake")
''',
        encoding="utf-8",
    )
    for run in ("first", "second"):
        result = subprocess.run(
            ["cmake", "-P", str(script)], check=True, capture_output=True, text=True
        )
        if run == "second":
            assert "Using cached" in result.stdout
            assert "Copying kernel headers" not in result.stdout
    assert (source_cache / "linux-headers/.complete").is_file()
    assert (source_cache / "linux-headers/linux/types.h").is_file()


@pytest.mark.skipif(
    platform.system() != "Linux"
    or not Path("/usr/include/linux/types.h").exists()
    or not shutil.which("clang"),
    reason="requires Linux kernel headers and Clang",
)
@pytest.mark.parametrize(
    ("processor", "last_option"),
    [("aarch64", "--disable-maintainer-mode"), ("x86_64", "--with-pic")],
)
def test_musl_logged_configure_flags(tmp_path, processor, last_option):
    build = tmp_path / "build"
    (tmp_path / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(logged_flags NONE)
include(ExternalProject)
set(USE_MUSL ON)
set(DEPENDENCY_CACHE_SRC_DIR "${{CMAKE_BINARY_DIR}}/src")
set(MUSL_DEPS_DIR_STATIC "${{CMAKE_BINARY_DIR}}/deps")
set(CMAKE_SYSTEM_PROCESSOR {processor})
set(CMAKE_C_COMPILER "{shutil.which("clang")}")
set(MUSL_INCLUDE_DIR /usr/include/{processor}-linux-musl)
set(MUSL_TARGET {processor}-linux-musl)
set(CMAKE_EXE_LINKER_FLAGS [=[-static-pie -L"/musl/lib" "/musl/lib/rcrt1.o"]=])
set(CMAKE_C_STANDARD_LIBRARIES [=[-lc;-lm;"/musl/lib/crtn.o"]=])
include("{ROOT.as_posix()}/cmake/utils/MuslDep.cmake")
ExternalProject_Add(probe
  SOURCE_DIR "${{CMAKE_SOURCE_DIR}}"
  DOWNLOAD_COMMAND ""
  CONFIGURE_COMMAND "${{CMAKE_COMMAND}}" -E env
    "CFLAGS=${{MUSL_KERNEL_CFLAGS}}" "LDFLAGS=${{MUSL_DEP_LDFLAGS}}"
    -- sh <SOURCE_DIR>/configure --enable-static {last_option}
  BUILD_COMMAND ""
  INSTALL_COMMAND ""
  LOG_CONFIGURE TRUE LOG_OUTPUT_ON_FAILURE TRUE)
'''
    )
    (tmp_path / "configure").write_text(
        f'''set -eu
test "$#" = 2
test "$1" = --enable-static
test "$2" = {last_option}
test "$LDFLAGS" = "-static-pie -L/musl/lib /musl/lib/rcrt1.o -lc -lm /musl/lib/crtn.o"
printf '%s' "$CFLAGS" > "{build}/flags"
clang $CFLAGS -Werror -x c -c /dev/null -o probe.o
'''
    )
    subprocess.run(["cmake", "-S", tmp_path, "-B", build, "-G", "Ninja"], check=True)
    subprocess.run(["cmake", "--build", build], check=True)
    flags = (build / "flags").read_text().split()
    assert flags.count("-isystem") == 3
    assert f"/usr/include/{processor}-linux-musl" in flags
    assert str(build / "src/linux-headers") in flags
    assert ("-mno-outline-atomics" in flags) == (processor == "aarch64")


@pytest.mark.parametrize("family", ["clang", "gcc"])
@pytest.mark.skipif(
    os.name == "nt"
    or platform.system() != "Linux"
    or platform.machine() not in ("x86_64", "amd64")
    or not Path("/usr/lib/musl/include/stdlib.h").exists(),
    reason="requires the Linux x86-64 musl toolchain",
)
def test_musl_cache_is_resolved_before_compiler_detection(tmp_path, family):
    c_compiler = shutil.which("clang" if family == "clang" else "gcc")
    cxx_compiler = shutil.which("clang++" if family == "clang" else "g++")
    if not c_compiler or not cxx_compiler:
        pytest.skip(f"{family} musl compiler is unavailable")
    cache = tmp_path / "cache with ' quote"
    source_cache = cache / f"Debug/src/Linux-sanitizers-amd64-musl-{family}"
    source = tmp_path / "source"
    source.mkdir()
    hint = "Clang" if family == "clang" else "GNU"
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
set(DEPENDENCY_CACHE_ROOT "{cache.as_posix()}" CACHE PATH "" FORCE)
set(DEPENDENCY_CACHE_DEFER_TARGET_CONFIGURATION ON)
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
set(DEPENDENCY_CACHE_MUSL ON)
set(DEPENDENCY_CACHE_SANITIZERS ON)
set(DEPENDENCY_CACHE_COMPILER_HINT {hint})
cmake_utils_dependency_cache_configure()
set(CMAKE_TOOLCHAIN_FILE "{ROOT.as_posix()}/cmake/toolchains/Musl.cmake")
project(musl_bootstrap C CXX)
if(NOT CMAKE_C_COMPILER_ID STREQUAL DEPENDENCY_CACHE_COMPILER_HINT)
  message(FATAL_ERROR "Compiler family differs from cache hint")
endif()
if(NOT DEPENDENCY_CACHE_SRC_DIR STREQUAL "{source_cache.as_posix()}")
  message(FATAL_ERROR "Incorrect musl cache path: ${{DEPENDENCY_CACHE_SRC_DIR}}")
endif()
add_executable(smoke main.c)
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text("int main(void) { return 0; }\n", encoding="utf-8")
    build = tmp_path / "build"
    environment = os.environ.copy()
    environment.pop("DEPENDENCY_CACHE_ROOT", None)
    environment.pop("DEPENDENCY_CACHE_SRC_DIR", None)
    environment["CMAKE_BUILD_PARALLEL_LEVEL"] = "1"
    subprocess.run(
        [
            "cmake",
            "-G",
            "Ninja",
            "-S",
            str(source),
            "-B",
            str(build),
            "-DCMAKE_BUILD_TYPE=Debug",
            f"-DCMAKE_C_COMPILER={c_compiler}",
            f"-DCMAKE_CXX_COMPILER={cxx_compiler}",
        ],
        check=True,
        capture_output=True,
        text=True,
        env=environment,
    )
    subprocess.run(
        ["cmake", "--build", str(build)],
        check=True,
        capture_output=True,
        text=True,
        env=environment,
    )
    subprocess.run([str(build / "smoke")], check=True)


@pytest.mark.skipif(
    os.name == "nt"
    or platform.system() != "Linux"
    or platform.machine() not in ("x86_64", "amd64")
    or not Path("/usr/lib/musl/include/stdlib.h").exists()
    or not shutil.which("clang"),
    reason="requires the Linux x86-64 Clang musl toolchain",
)
def test_musl_cached_child_reused_by_new_parent(tmp_path):
    source = tmp_path / "source"
    child = tmp_path / "child"
    source.mkdir()
    child.mkdir()
    cache = tmp_path / "cache with ' quote"
    (child / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.30)\nproject(cached_demo C)\n"
        'add_library(demo STATIC "${DEMO_SOURCE_DIR}/value.c")\n'
        'set_target_properties(demo PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")\n',
        encoding="utf-8",
    )
    (source / "value.c").write_text("int demo(void) { return 42; }\n", encoding="utf-8")
    (source / "main.c").write_text(
        "int demo(void); int main(void) { return demo() != 42; }\n", encoding="utf-8"
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
set(DEPENDENCY_CACHE_ROOT "{cache.as_posix()}" CACHE PATH "" FORCE)
set(DEPENDENCY_CACHE_DEFER_TARGET_CONFIGURATION ON)
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
set(USE_MUSL ON)
set(DEPENDENCY_CACHE_MUSL ON)
set(DEPENDENCY_CACHE_COMPILER_HINT Clang)
cmake_utils_dependency_cache_configure()
set(CMAKE_TOOLCHAIN_FILE "{ROOT.as_posix()}/cmake/toolchains/Musl.cmake")
project(musl_child_fixture C)
include("{ROOT.as_posix()}/cmake/utils/CachedChildLibrary.cmake")
asciichat_cached_child_library(demo "{child.as_posix()}" "${{CMAKE_SOURCE_DIR}}" DEMO_SOURCE_DIR demo demo demo child_binary)
add_executable(smoke main.c)
target_link_libraries(smoke PRIVATE demo)
''',
        encoding="utf-8",
    )
    environment = os.environ.copy()
    environment["CMAKE_BUILD_PARALLEL_LEVEL"] = "1"
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                f"-DCMAKE_C_COMPILER={shutil.which('clang')}",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build), "--target", "smoke"],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        subprocess.run([str(build / "smoke")], check=True)
        if name == "second":
            assert "ninja: no work to do" in result.stdout
            assert "Building C object CMakeFiles/demo.dir" not in result.stdout


@pytest.mark.skipif(
    platform.system() != "Linux" or not shutil.which("clang"),
    reason="requires Linux and Clang",
)
def test_mimalloc_cached_child_preserves_link_requirements(tmp_path):
    source = tmp_path / "source"
    upstream = tmp_path / "mimalloc source"
    (upstream / "include").mkdir(parents=True)
    source.mkdir()
    (upstream / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.30)\nproject(mimalloc C)\n"
        "add_library(mimalloc-static STATIC mimalloc.c)\n"
        "target_link_libraries(mimalloc-static PRIVATE m)\n",
        encoding="utf-8",
    )
    (upstream / "include/mimalloc.h").write_text(
        "double mi_fixture(double);\n", encoding="utf-8"
    )
    (upstream / "mimalloc.c").write_text(
        "#include <math.h>\ndouble mi_fixture(double x) { return sqrt(x); }\n",
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "#include <mimalloc.h>\nint main(void) { volatile double v = 4; return mi_fixture(v) != 2; }\n",
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(mimalloc_cache_fixture C)
set(USE_MIMALLOC ON)
set(BUILD_SHARED_LIBS OFF)
set(ASCIICHAT_BUILD_DEPS_FROM_SOURCE ON)
set(DEPENDENCY_CACHE_ROOT "{(tmp_path / "cache").as_posix()}")
set(FETCHCONTENT_SOURCE_DIR_MIMALLOC "{upstream.as_posix()}")
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
include("{ROOT.as_posix()}/cmake/deps/Mimalloc.cmake")
add_executable(smoke main.c)
target_link_libraries(smoke PRIVATE mimalloc)
''',
        encoding="utf-8",
    )
    environment = os.environ.copy()
    environment["CMAKE_BUILD_PARALLEL_LEVEL"] = "1"
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Release",
                f"-DCMAKE_C_COMPILER={shutil.which('clang')}",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build), "--target", "smoke"],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        subprocess.run([str(build / "smoke")], check=True)
        if name == "second":
            assert "ninja: no work to do" in result.stdout
            assert (
                "Building C object upstream/CMakeFiles/mimalloc-static.dir"
                not in result.stdout
            )


@pytest.mark.skipif(
    os.name == "nt"
    or platform.system() != "Linux"
    or platform.machine() not in ("x86_64", "amd64")
    or not Path("/usr/lib/musl/include/stdlib.h").exists()
    or not shutil.which("clang")
    or not shutil.which("clang++"),
    reason="requires the Linux x86-64 musl and Clang toolchains",
)
def test_musl_libcxx_reuses_staged_packages_offline(tmp_path):
    builtins = subprocess.run(
        [
            "clang",
            "--target=x86_64-linux-musl",
            "-rtlib=compiler-rt",
            "-print-libgcc-file-name",
        ],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()
    if not Path(builtins).is_file():
        pytest.skip("musl-target compiler-rt builtins are unavailable")
    source = tmp_path / "source"
    source.mkdir()
    cache = tmp_path / "cache with ' quote"
    staged = cache / "Debug/src/Linux-amd64-musl-clang/libcxx/usr"
    (staged / "lib").mkdir(parents=True)
    (staged / "include/c++/v1").mkdir(parents=True)
    for name in ("libc++.a", "libc++abi.a", "libunwind.a"):
        (staged / "lib" / name).touch()
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
project(libcxx_cache_fixture C CXX)
set(DEPENDENCY_CACHE_ROOT "{cache.as_posix()}" CACHE PATH "" FORCE)
set(DEPENDENCY_CACHE_MUSL ON CACHE BOOL "" FORCE)
set(USE_MUSL ON)
set(MUSL_TARGET x86_64-linux-musl)
set(MUSL_INCLUDE_DIR /usr/lib/musl/include)
set(MUSL_LIBDIR /usr/lib/musl/lib)
add_library(project-options INTERFACE)
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
include("{ROOT.as_posix()}/cmake/platform/Musl.cmake")
configure_musl_post_project()
if(NOT ALPINE_LIBCXX_STATIC STREQUAL "${{DEPENDENCY_CACHE_SRC_DIR}}/libcxx/usr/lib/libc++.a")
  message(FATAL_ERROR "Incorrect cached libc++ path: ${{ALPINE_LIBCXX_STATIC}}")
endif()
''',
        encoding="utf-8",
    )
    environment = os.environ.copy()
    for name in (
        "HTTP_PROXY",
        "HTTPS_PROXY",
        "ALL_PROXY",
        "http_proxy",
        "https_proxy",
        "all_proxy",
    ):
        environment[name] = "http://127.0.0.1:9"
    environment["NO_PROXY"] = environment["no_proxy"] = ""
    previous_flags = None
    for name in ("first", "first", "second"):
        result = subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(tmp_path / name),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
                "-DCMAKE_CXX_COMPILER=clang++",
                "-DCMAKE_C_COMPILER_TARGET=x86_64-linux-musl",
                "-DCMAKE_CXX_COMPILER_TARGET=x86_64-linux-musl",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
        assert "Downloading musl-compatible libc++" not in result.stdout
        cache_lines = (tmp_path / name / "CMakeCache.txt").read_text().splitlines()
        flags = next(
            line for line in cache_lines if line.startswith("CMAKE_CXX_FLAGS:STRING=")
        )
        if previous_flags is not None:
            assert flags == previous_flags
        previous_flags = flags


def test_downloaded_source_revision_selects_child_build(tmp_path):
    """Old archive timestamps must not make a new revision reuse stale objects."""
    source = tmp_path / "source"
    child = tmp_path / "child"
    source.mkdir()
    child.mkdir()
    (child / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.30)\nproject(child C)\n"
        'add_library(demo STATIC "${DEMO_SOURCE_DIR}/value.c")\n'
        'set_target_properties(demo PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")\n',
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(source_identity C)
set(DEPENDENCY_CACHE_ROOT "{(tmp_path / "cache").as_posix()}")
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
dependency_cache_declare(demo URL "file://${{ARCHIVE}}" URL_HASH "SHA256=${{ARCHIVE_HASH}}" DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
dependency_cache_populate(demo)
include("{ROOT.as_posix()}/cmake/utils/CachedChildLibrary.cmake")
asciichat_cached_child_library(demo "{child.as_posix()}" "${{demo_SOURCE_DIR}}" DEMO_SOURCE_DIR demo cached-demo demo child_binary)
add_executable(smoke main.c)
target_compile_definitions(smoke PRIVATE EXPECTED=${{EXPECTED}})
target_link_libraries(smoke PRIVATE cached-demo)
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "int demo_value(void);\nint main(void) { return demo_value() != EXPECTED; }\n",
        encoding="utf-8",
    )
    archives = []
    for version in (1, 2):
        value = tmp_path / f"value-{version}.c"
        value.write_text(
            f"int demo_value(void) {{ return {version}; }}\n", encoding="utf-8"
        )
        archive = tmp_path / f"v{version}.tar.gz"
        with tarfile.open(archive, "w:gz") as tar:
            info = tar.gettarinfo(str(value), arcname="src/value.c")
            info.mtime = 946684800
            with value.open("rb") as contents:
                tar.addfile(info, contents)
        archives.append((archive, hashlib.sha256(archive.read_bytes()).hexdigest()))

    def configure_and_build(name, version):
        archive, digest = archives[version - 1]
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
                f"-DARCHIVE={archive.as_posix()}",
                f"-DARCHIVE_HASH={digest}",
                f"-DEXPECTED={version}",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build)],
            check=True,
            capture_output=True,
            text=True,
        )
        subprocess.run(
            [str(build / ("smoke.exe" if os.name == "nt" else "smoke"))], check=True
        )
        return result.stdout

    configure_and_build("first", 1)
    configure_and_build("second", 2)
    archives[1][0].rename(tmp_path / "v2.offline")
    _assert_cached_build_reused(configure_and_build("third", 2))
    configure_and_build("first", 1)
    cached_sources = list((tmp_path / "cache" / "Debug" / "src").glob("*/demo/value.c"))
    assert len(cached_sources) == 1
    assert "return 1;" in cached_sources[0].read_text(encoding="utf-8")


@pytest.mark.parametrize(
    ("environment", "distro", "canonical"),
    [
        ("docker", "ubuntu", "Ubuntu"),
        ("docker", "arch", "Arch"),
        ("docker", "fedora", "Fedora"),
        ("docker", "debian", "Debian"),
        ("wsl", "Ubuntu-24.04", "Ubuntu"),
        ("wsl", "Arch", "Arch"),
    ],
)
@pytest.mark.parametrize("explicit_root", [False, True])
def test_distribution_cache_root(
    tmp_path, environment, distro, canonical, explicit_root
):
    source = tmp_path / "source"
    source.mkdir()
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(cache_root NONE)
set(DEPENDENCY_CACHE_DIR_NAME ".deps-cache")
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
file(WRITE "${{CMAKE_BINARY_DIR}}/paths.txt"
    "${{DEPENDENCY_CACHE_ROOT}}\n${{DEPENDENCY_CACHE_DIR}}\n${{DEPENDENCY_CACHE_SRC_DIR}}\n${{DEPENDENCY_CACHE_BUILD_DIR}}\n")
''',
        encoding="utf-8",
    )
    command = [
        "cmake",
        "-S",
        str(source),
        "-B",
        str(tmp_path / "build"),
        "-DCMAKE_BUILD_TYPE=Debug",
        "-DCMAKE_SYSTEM_NAME=Linux",
        "-DCMAKE_SYSTEM_PROCESSOR=x86_64",
        f"-DDEPENDENCY_CACHE_HOST_ENVIRONMENT={environment}",
        f"-DDEPENDENCY_CACHE_HOST_DISTRO={distro}",
    ]
    expected = source / ".deps-cache" / environment / canonical
    if explicit_root:
        expected = tmp_path / "mounted cache"
        command.append(f"-DDEPENDENCY_CACHE_ROOT={expected}")
    subprocess.run(command, check=True, capture_output=True, text=True)
    paths = (tmp_path / "build" / "paths.txt").read_text(encoding="utf-8").splitlines()
    config = expected / "Debug"
    assert paths == [
        expected.as_posix(),
        config.as_posix(),
        (config / "src/Linux-amd64").as_posix(),
        (config / "build/Linux-amd64").as_posix(),
    ]


@pytest.mark.parametrize("custom", [False, True])
def test_dependency_cache_layout(tmp_path, custom):
    source = tmp_path / "source"
    source.mkdir()
    cache = tmp_path / "cache with spaces"
    config = tmp_path / "custom configuration" if custom else cache / "Debug"
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(cache_layout NONE)
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
file(WRITE "${{CMAKE_BINARY_DIR}}/paths.txt"
    "${{DEPENDENCY_CACHE_DIR}}\n${{DEPENDENCY_CACHE_SRC_DIR}}\n${{DEPENDENCY_CACHE_BUILD_DIR}}\n")
''',
        encoding="utf-8",
    )
    command = [
        "cmake",
        "-S",
        str(source),
        "-B",
        str(tmp_path / "build"),
        "-DCMAKE_BUILD_TYPE=Debug",
        "-DCMAKE_SYSTEM_NAME=Linux",
        "-DCMAKE_SYSTEM_PROCESSOR=arm64",
        f"-DDEPENDENCY_CACHE_ROOT={cache}",
    ]
    if custom:
        command.append(f"-DDEPENDENCY_CACHE_DIR={config}")
    for _ in range(2):
        subprocess.run(command, check=True, capture_output=True, text=True)
    paths = (tmp_path / "build" / "paths.txt").read_text(encoding="utf-8").splitlines()
    assert paths == [
        config.as_posix(),
        (config / "src/Linux-arm64").as_posix(),
        (config / "build/Linux-arm64").as_posix(),
    ]


def test_fetchcontent_uses_dependency_name(tmp_path):
    source = tmp_path / "source"
    source.mkdir()
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(fetchcontent_cache NONE)
set(CMAKE_BUILD_TYPE Debug)
set(DEPENDENCY_CACHE_ROOT "${{CMAKE_BINARY_DIR}}/cache")
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
include("{ROOT.as_posix()}/cmake/utils/SourceDependency.cmake")
file(MAKE_DIRECTORY "${{DEPENDENCY_CACHE_SRC_DIR}}/example")
file(WRITE "${{DEPENDENCY_CACHE_SRC_DIR}}/example/CMakeLists.txt" "add_library(example INTERFACE)\\n")
set(FETCHCONTENT_FULLY_DISCONNECTED ON)
dependency_cache_declare(example URL https://example.invalid/example.tar.gz)
dependency_cache_makeavailable(example)
fetchcontent_getproperties(example SOURCE_DIR actual_source BINARY_DIR actual_build)
if(NOT actual_source STREQUAL "${{DEPENDENCY_CACHE_SRC_DIR}}/example"
   OR NOT actual_build STREQUAL "${{DEPENDENCY_CACHE_BUILD_DIR}}/example")
  message(FATAL_ERROR "Unexpected dependency paths: ${{actual_source}} / ${{actual_build}}")
endif()
''',
        encoding="utf-8",
    )
    subprocess.run(
        ["cmake", "-S", str(source), "-B", str(tmp_path / "build")],
        check=True,
        capture_output=True,
        text=True,
    )


def test_patched_copies_are_isolated_from_the_vendored_checkout(tmp_path):
    vendor = tmp_path / "vendor"
    vendor.mkdir()
    subprocess.run(["git", "init", "-q", str(vendor)], check=True)
    (vendor / "value.txt").write_text("before\n", encoding="utf-8")
    subprocess.run(["git", "-C", str(vendor), "add", "value.txt"], check=True)
    subprocess.run(
        [
            "git",
            "-C",
            str(vendor),
            "-c",
            "user.name=Fixture",
            "-c",
            "user.email=fixture@example.invalid",
            "commit",
            "-qm",
            "fixture",
        ],
        check=True,
    )
    patch = tmp_path / "change.patch"
    patch.write_text(
        "diff --git a/value.txt b/value.txt\n--- a/value.txt\n+++ b/value.txt\n"
        "@@ -1 +1 @@\n-before\n+after\n",
        encoding="utf-8",
    )
    subprocess.run(["git", "-C", str(vendor), "apply", str(patch)], check=True)
    script = tmp_path / "copy.cmake"
    script.write_text(
        f'''cmake_minimum_required(VERSION 3.30)
include("{ROOT.as_posix()}/cmake/utils/CachedSource.cmake")
include("{ROOT.as_posix()}/cmake/utils/Patching.cmake")
asciichat_cached_source_copy(copy "${{VENDOR}}" example PATCHES "${{PATCH}}")
if(APPLY_PATCH)
  apply_patch(TARGET_DIR "${{copy}}" PATCH_FILE "${{PATCH}}" PATCH_NUM 0 DESCRIPTION fixture)
endif()
file(WRITE "${{RESULT_FILE}}" "${{copy}}")
''',
        encoding="utf-8",
    )
    for platform_name, apply in (
        ("Linux-amd64-clang", "OFF"),
        ("Windows-amd64-clang", "ON"),
    ):
        result = tmp_path / f"{platform_name}.txt"
        command = [
            "cmake",
            f"-DVENDOR={vendor.as_posix()}",
            f"-DPATCH={patch.as_posix()}",
            f"-DDEPENDENCY_CACHE_SRC_DIR={(tmp_path / 'src' / platform_name).as_posix()}",
            f"-DDEPENDENCY_CACHE_BUILD_DIR={(tmp_path / 'build' / platform_name).as_posix()}",
            f"-DRESULT_FILE={result.as_posix()}",
            f"-DAPPLY_PATCH={apply}",
            "-P",
            str(script),
        ]
        subprocess.run(command, check=True, capture_output=True, text=True)
        copied = Path(result.read_text(encoding="utf-8"))
        expected = "after\n" if apply == "ON" else "before\n"
        assert (copied / "value.txt").read_text(encoding="utf-8") == expected
        subprocess.run(command, check=True, capture_output=True, text=True)
        assert Path(result.read_text(encoding="utf-8")) == copied
        assert (copied / "value.txt").read_text(encoding="utf-8") == expected
    assert (vendor / "value.txt").read_text(encoding="utf-8") == "after\n"


@pytest.mark.skipif(os.name != "nt", reason="Native Windows RNNoise provider")
def test_rnnoise_reuses_build_across_parent_directories(tmp_path):
    source = tmp_path / "source"
    source.mkdir()
    cache = tmp_path / "cache"
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(rnnoise_cache C)
set(DEPENDENCY_CACHE_BUILD_DIR "{(cache / "build").as_posix()}")
set(DEPENDENCY_CACHE_SRC_DIR "{(cache / "src").as_posix()}")
include("{ROOT.as_posix()}/cmake/deps/Rnnoise.cmake")
add_executable(app main.c)
target_link_libraries(app PRIVATE rnnoise)
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text("int main(void) { return 0; }\n", encoding="utf-8")
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build)], check=True, capture_output=True, text=True
        )
        if name == "second":
            assert "ninja: no work to do." in result.stdout
            assert "CMakeFiles/rnnoise.dir" not in result.stdout


@pytest.mark.skipif(
    platform.system() != "Linux"
    or not shutil.which("clang")
    or not any(
        Path(root, "libc.a").exists()
        for root in ("/usr/lib/musl/lib", f"/usr/lib/{platform.machine()}-linux-musl")
    ),
    reason="requires Linux, Clang and a musl SDK",
)
def test_utf8proc_musl_child_receives_cache_directories(tmp_path):
    source = tmp_path / "source"
    source.mkdir()
    cache = tmp_path / "cache"
    (source / "CMakeLists.txt").write_text(
        f"""cmake_minimum_required(VERSION 3.30)
project(musl_utf8proc C)
include("{ROOT.as_posix()}/cmake/utils/CachedUtf8proc.cmake")
"""
    )
    build = tmp_path / "parent"
    subprocess.run(
        [
            "cmake",
            "-S",
            str(source),
            "-B",
            str(build),
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_C_COMPILER=clang",
            f"-DCMAKE_TOOLCHAIN_FILE={ROOT.as_posix()}/cmake/toolchains/Musl.cmake",
            f"-DDEPENDENCY_CACHE_ROOT={cache}",
            f"-DDEPENDENCY_CACHE_SRC_DIR={cache}/sources",
            f"-DDEPENDENCY_CACHE_BUILD_DIR={cache}/builds",
        ],
        check=True,
    )
    subprocess.run(
        ["cmake", "--build", str(build), "--target", "utf8proc-build"],
        check=True,
    )
    assert list((cache / "builds/utf8proc").glob("*/build/lib/libutf8proc.a"))


@pytest.mark.skipif(os.name != "nt", reason="Native Windows utf8proc provider")
def test_utf8proc_reuses_build_across_parent_directories(tmp_path):
    source = tmp_path / "source"
    source.mkdir()
    cache = tmp_path / "cache"
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(utf8proc_cache C)
set(DEPENDENCY_CACHE_BUILD_DIR "{cache.as_posix()}")
set(DEPENDENCY_CACHE_SRC_DIR "{(tmp_path / "src-cache").as_posix()}")
include("{ROOT.as_posix()}/cmake/utils/CachedUtf8proc.cmake")
add_executable(app main.c)
target_link_libraries(app PRIVATE utf8proc)
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "#include <utf8proc.h>\nint main(void) { return utf8proc_version()[0] == 0; }\n",
        encoding="utf-8",
    )
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build)], check=True, capture_output=True, text=True
        )
        if name == "second":
            assert "ninja: no work to do." in result.stdout
            assert "CMakeFiles/utf8proc.dir" not in result.stdout


@pytest.mark.skipif(os.name != "nt", reason="Native Windows FFTW cache fixture")
def test_fftw_reuses_build_across_parent_directories(tmp_path):
    source = tmp_path / "source"
    vendor = source / "fftw"
    (vendor / "api").mkdir(parents=True)
    (vendor / "api/fftw3.h").write_text("int fftw_probe(void);\n", encoding="utf-8")
    (vendor / "fake.c").write_text(
        "int fftw_probe(void) { return 0; }\n", encoding="utf-8"
    )
    (vendor / "CMakeLists.txt").write_text(
        "add_library(fftw3f STATIC fake.c)\n",
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(fftw_cache C)
set(DEPENDENCY_CACHE_ROOT "{(tmp_path / "cache").as_posix()}")
include("{ROOT.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
set(USE_MUSL ON)
set(FETCHCONTENT_SOURCE_DIR_FFTW "${{CMAKE_CURRENT_SOURCE_DIR}}/fftw")
include("{ROOT.as_posix()}/cmake/deps/FFTW.cmake")
add_executable(app main.c)
target_link_libraries(app PRIVATE fftw-float)
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "#include <fftw3.h>\nint main(void) { return fftw_probe(); }\n",
        encoding="utf-8",
    )
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build)], check=True, capture_output=True, text=True
        )
        if name == "second":
            assert "ninja: no work to do." in result.stdout
            assert "CMakeFiles/fftw3f.dir" not in result.stdout


@pytest.mark.parametrize("shared", [False, True])
def test_ctoon_reuses_build_across_parent_directories(tmp_path, shared):
    source = tmp_path / "source"
    vendor = source / "vendor"
    (vendor / "src").mkdir(parents=True)
    (vendor / "include").mkdir()
    (vendor / "cmake").mkdir()
    (vendor / "include/ctoon.h").write_text(
        "int ctoon_probe(void);\n", encoding="utf-8"
    )
    (vendor / "src/ctoon.c").write_text(
        "int ctoon_probe(void) { return 42; }\n", encoding="utf-8"
    )
    (vendor / "cmake/Optimize.cmake").write_text(
        "function(apply_optimization_flags target)\nendfunction()\n",
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(ctoon_cache C CXX)
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache").as_posix()}")
set(ASCIICHAT_CACHED_LIBRARY_SHARED {"ON" if shared else "OFF"})
set(_runtime "${{CMAKE_BINARY_DIR}}/unrelated.dll")
include("{ROOT.as_posix()}/cmake/utils/CachedChildLibrary.cmake")
asciichat_cached_child_library(ctoon "{ROOT.as_posix()}/cmake/deps/ctoon"
  "${{CMAKE_CURRENT_SOURCE_DIR}}/vendor" CTOON_SOURCE_DIR ctoon ctoon ctoon child)
target_include_directories(ctoon INTERFACE "${{CMAKE_CURRENT_SOURCE_DIR}}/vendor/include")
add_executable(app main.c)
target_link_libraries(app PRIVATE ctoon)
if(WIN32 AND ASCIICHAT_CACHED_LIBRARY_SHARED)
  add_custom_command(TARGET app POST_BUILD COMMAND "${{CMAKE_COMMAND}}" -E copy_if_different
    $<TARGET_RUNTIME_DLLS:app> $<TARGET_FILE_DIR:app> COMMAND_EXPAND_LISTS)
endif()
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "#include <ctoon.h>\nint main(void) { return ctoon_probe() != 42; }\n",
        encoding="utf-8",
    )
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
                "-DCMAKE_CXX_COMPILER=clang++",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build)], check=True, capture_output=True, text=True
        )
        if name == "second":
            _assert_cached_build_reused(result.stdout)
            assert "CMakeFiles/ctoon.dir" not in result.stdout
        app = build / ("app.exe" if os.name == "nt" else "app")
        # Use the fixture's RUNPATH, not the parent CLI's cached libctoon.
        env = os.environ.copy()
        env.pop("LD_LIBRARY_PATH", None)
        subprocess.run([str(app)], check=True, env=env)


def test_icu_data_reuses_build_and_tracks_source_changes(tmp_path):
    source = tmp_path / "source"
    data = source / "icu"
    data.mkdir(parents=True)
    generated = data / "icu_idna_data.c"
    generated.write_text(
        "const unsigned char asciichat_icu_idna_data[] = {42};\n", encoding="utf-8"
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(icu_data_cache C)
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache").as_posix()}")
include("{ROOT.as_posix()}/cmake/utils/CachedChildLibrary.cmake")
asciichat_cached_child_library(icu "{ROOT.as_posix()}/cmake/deps/icu-data"
  "${{CMAKE_CURRENT_SOURCE_DIR}}/icu" ICU_DATA_SOURCE_DIR icu-data icu-data icu-idna-data child)
add_executable(app main.c)
target_link_libraries(app PRIVATE icu-data)
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "extern const unsigned char asciichat_icu_idna_data[];\n"
        "int main(void) { return asciichat_icu_idna_data[0] == 0; }\n",
        encoding="utf-8",
    )
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build)], check=True, capture_output=True, text=True
        )
        if name == "second":
            assert "ninja: no work to do." in result.stdout
            assert "CMakeFiles/icu-data.dir" not in result.stdout
        app = build / ("app.exe" if os.name == "nt" else "app")
        subprocess.run([str(app)], check=True)
    generated.write_text(
        "const unsigned char asciichat_icu_idna_data[] = {7, 8};\n", encoding="utf-8"
    )
    changed = subprocess.run(
        ["cmake", "--build", str(tmp_path / "second")],
        check=True,
        capture_output=True,
        text=True,
    )
    assert "CMakeFiles/icu-data.dir" in changed.stdout


@pytest.mark.parametrize("shared", [False, True])
def test_libvterm_reuses_build_across_parent_directories(tmp_path, shared):
    source = tmp_path / "source"
    vendor = source / "vendor"
    (vendor / "src/encoding").mkdir(parents=True)
    (vendor / "include").mkdir()
    (vendor / "include/vterm.h").write_text(
        "int vterm_probe(void);\n", encoding="utf-8"
    )
    (vendor / "src/vterm.c").write_text(
        "int vterm_probe(void) { return 42; }\n", encoding="utf-8"
    )
    (vendor / "src/encoding.c").write_text("/* fixture encoding */\n", encoding="utf-8")
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(vterm_cache C)
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache").as_posix()}")
set(ASCIICHAT_CACHED_LIBRARY_SHARED {"ON" if shared else "OFF"})
include("{ROOT.as_posix()}/cmake/utils/CachedChildLibrary.cmake")
asciichat_cached_child_library(libvterm "{ROOT.as_posix()}/cmake/deps/libvterm"
  "${{CMAKE_CURRENT_SOURCE_DIR}}/vendor" LIBVTERM_SOURCE_DIR vterm vterm vterm child)
target_include_directories(vterm INTERFACE "${{CMAKE_CURRENT_SOURCE_DIR}}/vendor/include")
add_executable(app main.c)
target_link_libraries(app PRIVATE vterm)
if(WIN32 AND ASCIICHAT_CACHED_LIBRARY_SHARED)
  add_custom_command(TARGET app POST_BUILD COMMAND "${{CMAKE_COMMAND}}" -E copy_if_different
    $<TARGET_RUNTIME_DLLS:app> $<TARGET_FILE_DIR:app> COMMAND_EXPAND_LISTS)
endif()
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "#include <vterm.h>\nint main(void) { return vterm_probe() != 42; }\n",
        encoding="utf-8",
    )
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build)], check=True, capture_output=True, text=True
        )
        if name == "second":
            _assert_cached_build_reused(result.stdout)
            assert "CMakeFiles/vterm.dir" not in result.stdout
        app = build / ("app.exe" if os.name == "nt" else "app")
        subprocess.run([str(app)], check=True)


@pytest.mark.skipif(os.name != "nt", reason="Native Windows libplatform cache fixture")
def test_libplatform_reuses_build_across_parent_directories(tmp_path):
    source = tmp_path / "source"
    source.mkdir()
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(platform_cache C)
set(DEPENDENCY_CACHE_SRC_DIR "{(tmp_path / "cache/src").as_posix()}")
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache/build").as_posix()}")
set(BUILD_SHARED_LIBS ON)
add_library(project-options INTERFACE)
target_compile_definitions(project-options INTERFACE DEBUG_MEMORY)
include("{ROOT.as_posix()}/cmake/dependencies/Libplatform.cmake")
add_executable(app main.c)
target_link_libraries(app PRIVATE libplatform::libplatform)
add_custom_command(TARGET app POST_BUILD COMMAND "${{CMAKE_COMMAND}}" -E copy_if_different
  $<TARGET_RUNTIME_DLLS:app> $<TARGET_FILE_DIR:app> COMMAND_EXPAND_LISTS)
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "#include <libplatform/cpu.h>\nint main(void) { (void)platform_cpu_features(); return 0; }\n",
        encoding="utf-8",
    )
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build)], check=True, capture_output=True, text=True
        )
        if name == "second":
            assert "Checking cached libplatform build" in result.stdout
            assert result.stdout.count("ninja: no work to do.") >= 2
            assert "libplatform-objects.dir" not in result.stdout
        subprocess.run([str(build / "app.exe")], check=True)


@pytest.mark.parametrize("shared", [False, True])
def test_yyjson_reuses_build_across_parent_directories(tmp_path, shared):
    source = tmp_path / "source"
    source.mkdir()
    vendor = ROOT / "deps/ascii-chat-deps/yyjson"
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(yyjson_cache C)
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache").as_posix()}")
set(ASCIICHAT_CACHED_LIBRARY_SHARED {"ON" if shared else "OFF"})
set(ASCIICHAT_YYJSON_DISABLE_UTILS ON)
set(_runtime "${{CMAKE_BINARY_DIR}}/unrelated.dll")
include("{ROOT.as_posix()}/cmake/utils/CachedChildLibrary.cmake")
asciichat_cached_child_library(yyjson "{ROOT.as_posix()}/cmake/deps/yyjson"
  "{vendor.as_posix()}" YYJSON_SOURCE_DIR yyjson yyjson yyjson child)
target_include_directories(yyjson INTERFACE "{(vendor / "src").as_posix()}")
if(WIN32 AND ASCIICHAT_CACHED_LIBRARY_SHARED)
  target_compile_definitions(yyjson INTERFACE YYJSON_IMPORTS=1)
endif()
add_executable(app main.c)
target_link_libraries(app PRIVATE yyjson)
if(WIN32 AND ASCIICHAT_CACHED_LIBRARY_SHARED)
  add_custom_command(TARGET app POST_BUILD COMMAND "${{CMAKE_COMMAND}}" -E copy_if_different
    $<TARGET_RUNTIME_DLLS:app> $<TARGET_FILE_DIR:app> COMMAND_EXPAND_LISTS)
endif()
''',
        encoding="utf-8",
    )
    (source / "main.c").write_text(
        "#include <yyjson.h>\nint main(void) { return yyjson_version() == 0; }\n",
        encoding="utf-8",
    )
    for name in ("first", "second"):
        build = tmp_path / name
        subprocess.run(
            [
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(source),
                "-B",
                str(build),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_COMPILER=clang",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        result = subprocess.run(
            ["cmake", "--build", str(build)], check=True, capture_output=True, text=True
        )
        if name == "second":
            _assert_cached_build_reused(result.stdout)
            assert "CMakeFiles/yyjson.dir" not in result.stdout
        app = build / ("app.exe" if os.name == "nt" else "app")
        subprocess.run([str(app)], check=True)


def test_patch_markers_are_grouped_and_revalidated(tmp_path):
    source = tmp_path / "source"
    dependency = source / "example-dependency"
    dependency.mkdir(parents=True)
    subprocess.run(["git", "init", "--quiet", str(dependency)], check=True)
    original = dependency / "example.txt"
    original.write_text("before\n", encoding="utf-8")
    patch = source / "change.patch"
    patch.write_text(
        "diff --git a/example.txt b/example.txt\n"
        "--- a/example.txt\n+++ b/example.txt\n@@ -1 +1 @@\n-before\n+after\n",
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(patch_layout NONE)
set(DEPENDENCY_CACHE_BUILD_DIR "${{CMAKE_BINARY_DIR}}/cache")
include("{ROOT.as_posix()}/cmake/utils/Patching.cmake")
apply_patch(TARGET_DIR "${{CMAKE_CURRENT_SOURCE_DIR}}/example-dependency"
    PATCH_FILE "${{CMAKE_CURRENT_SOURCE_DIR}}/change.patch"
    PATCH_NUM 0 DESCRIPTION "Fixture patch")
''',
        encoding="utf-8",
    )
    build = tmp_path / "build"
    command = ["cmake", "-S", str(source), "-B", str(build)]
    for _ in range(2):
        subprocess.run(command, check=True, capture_output=True, text=True)
        assert original.read_text(encoding="utf-8") == "after\n"
        marker = build / "cache" / "patches" / "example-dependency" / "patch_0"
        assert marker.is_file()
        assert not list((build / "cache").glob("*.patch_*"))
        # A marker must not hide a reset/replaced dependency source.
        original.write_text("before\n", encoding="utf-8")


@pytest.mark.skipif(
    platform.system() != "Linux"
    or not Path("/usr/include/linux/types.h").exists()
    or not shutil.which("clang"),
    reason="requires Linux kernel headers and Clang",
)
def test_musl_prepare_env_custom_args_and_linker_cache_key(tmp_path):
    """Verify asciichat_musl_prepare_env composes custom flags and invalidates cache keys when linker changes."""
    # Stage a synthetic musl SDK inside tmp_path so the test does not depend on
    # distro-specific /usr/lib/musl paths or an installed host musl package.
    fake_musl_inc = tmp_path / "fake-musl" / "include"
    fake_musl_lib = tmp_path / "fake-musl" / "lib"
    fake_musl_inc.mkdir(parents=True)
    fake_musl_lib.mkdir(parents=True)
    (fake_musl_inc / "stdlib.h").write_text(
        "/* synthetic musl header */\n", encoding="utf-8"
    )
    (fake_musl_lib / "libc.a").write_bytes(b"!<arch>\n")

    script = tmp_path / "prepare_env.cmake"
    script.write_text(
        f'''set(USE_MUSL ON)
set(DEPENDENCY_CACHE_SRC_DIR "{(tmp_path / "src").as_posix()}")
set(DEPENDENCY_CACHE_BUILD_DIR "${{TEST_BUILD_DIR}}")
set(MUSL_DEPS_DIR_STATIC "${{TEST_BUILD_DIR}}")
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER "{shutil.which("clang")}")
set(CMAKE_CXX_COMPILER "{shutil.which("clang++") or shutil.which("clang")}")
set(CMAKE_C_COMPILER_ID Clang)
set(CMAKE_CXX_COMPILER_ID Clang)
set(MUSL_INCLUDE_DIR "${{TEST_MUSL_INCLUDE_DIR}}")
set(MUSL_LIBDIR "${{TEST_MUSL_LIBDIR}}")
set(MUSL_TARGET x86_64-linux-musl)
set(MUSL_COMPILER_RT_PATH /tmp/fake-compiler-rt.a)
set(ASCIICHAT_LINKER_TYPE "${{TEST_LINKER_TYPE}}")
set(ASCIICHAT_LINKER_FLAG "${{TEST_LINKER_FLAG}}")
set(ASCIICHAT_LINKER_NAME "${{TEST_LINKER_NAME}}")
include("{ROOT.as_posix()}/cmake/utils/MuslDep.cmake")
asciichat_musl_prepare_env(
  _dep
  INCLUDE_DIRS /opt/dep1/include /opt/dep2/include
  LIB_DIRS /opt/dep1/lib
  EXTRA_CFLAGS -Dfcntl64=fcntl -O2
  EXTRA_LDFLAGS -Wl,--as-needed
  EXTRA_LIBS -lfoo
  PKG_CONFIG_DIRS /opt/dep1/lib/pkgconfig /opt/dep2/lib/pkgconfig
  EXTRA_ENV "GPERF=/usr/bin/gperf")
file(WRITE "{(tmp_path / "out.txt").as_posix()}"
  "CC=${{_dep_CC}}\n"
  "CFLAGS=${{_dep_CFLAGS}}\n"
  "CPPFLAGS=${{_dep_CPPFLAGS}}\n"
  "LDFLAGS=${{_dep_LDFLAGS}}\n"
  "LIBS=${{_dep_LIBS}}\n"
  "HOST=${{_dep_HOST}}\n"
  "LINKER_FLAG=${{_dep_LINKER_FLAG}}\n"
  "CACHE_KEY=${{_dep_CACHE_KEY}}\n"
  "ENV=${{_dep_ENV_CMD}}\n")
''',
        encoding="utf-8",
    )
    keys = {}
    for ltype, lname, lflag in (
        ("WILD", "wild", "-fuse-ld=wild"),
        ("MOLD", "mold", "-fuse-ld=mold"),
        ("LLD", "lld", "-fuse-ld=lld"),
    ):
        subprocess.run(
            [
                "cmake",
                f"-DTEST_BUILD_DIR={(tmp_path / 'build').as_posix()}",
                f"-DTEST_MUSL_INCLUDE_DIR={fake_musl_inc.as_posix()}",
                f"-DTEST_MUSL_LIBDIR={fake_musl_lib.as_posix()}",
                f"-DTEST_LINKER_TYPE={ltype}",
                f"-DTEST_LINKER_NAME={lname}",
                f"-DTEST_LINKER_FLAG={lflag}",
                "-P",
                str(script),
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        parsed = dict(
            line.split("=", 1)
            for line in (tmp_path / "out.txt").read_text(encoding="utf-8").splitlines()
            if "=" in line
        )
        assert parsed["CC"] == shutil.which("clang")
        assert "--target=x86_64-linux-musl" in parsed["CFLAGS"]
        assert "--sysroot=" in parsed["CFLAGS"]
        assert "--rtlib=compiler-rt" in parsed["CFLAGS"]
        assert "--unwindlib=none" in parsed["CFLAGS"]
        assert "-static-pie" in parsed["CFLAGS"]
        assert lflag in parsed["CFLAGS"]
        assert "-Qunused-arguments" in parsed["CFLAGS"]
        assert "-Dfcntl64=fcntl" in parsed["CFLAGS"]
        assert "-I/opt/dep1/include" in parsed["CFLAGS"]
        assert "-I/opt/dep2/include" in parsed["CFLAGS"]
        assert "-I/opt/dep1/include" in parsed["CPPFLAGS"]
        assert "--sysroot=" in parsed["LDFLAGS"]
        assert "--rtlib=compiler-rt" in parsed["LDFLAGS"]
        assert "--unwindlib=none" in parsed["LDFLAGS"]
        assert "-static-pie" in parsed["LDFLAGS"]
        assert lflag in parsed["LDFLAGS"]
        assert "-L/opt/dep1/lib" in parsed["LDFLAGS"]
        assert "-Wl,--as-needed" in parsed["LDFLAGS"]
        # Direct --sysroot/--rtlib keeps -nostdlib/CRT out of LDFLAGS so libtool does not embed them.
        assert "-nostdlib" not in parsed["LDFLAGS"]
        assert parsed["LIBS"] == "-lfoo"
        assert parsed["HOST"] == "--host=x86_64-linux-musl"
        assert parsed["LINKER_FLAG"] == lflag
        assert (
            "PKG_CONFIG_LIBDIR=/opt/dep1/lib/pkgconfig:/opt/dep2/lib/pkgconfig"
            in parsed["ENV"]
        )
        assert "GPERF=/usr/bin/gperf" in parsed["ENV"]
        keys[ltype] = parsed["CACHE_KEY"]

    assert len(set(keys.values())) == 3, (
        f"Expected distinct cache keys per linker: {keys}"
    )

    # When staged libc.a is absent, MuslDep must not emit --sysroot and must
    # fall back to explicit -nostdlib link flags.
    empty_musl_lib = tmp_path / "empty-musl" / "lib"
    empty_musl_lib.mkdir(parents=True)
    subprocess.run(
        [
            "cmake",
            f"-DTEST_BUILD_DIR={(tmp_path / 'build-no-libc').as_posix()}",
            f"-DTEST_MUSL_INCLUDE_DIR={fake_musl_inc.as_posix()}",
            f"-DTEST_MUSL_LIBDIR={empty_musl_lib.as_posix()}",
            "-DTEST_LINKER_TYPE=LLD",
            "-DTEST_LINKER_NAME=lld",
            "-DTEST_LINKER_FLAG=-fuse-ld=lld",
            "-P",
            str(script),
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    fallback = dict(
        line.split("=", 1)
        for line in (tmp_path / "out.txt").read_text(encoding="utf-8").splitlines()
        if "=" in line
    )
    assert "--sysroot=" not in fallback["CFLAGS"]
    assert "--sysroot=" not in fallback["LDFLAGS"]
    assert "-nostdlib" in fallback["LDFLAGS"]


def _detect_host_musl_sdk():
    """Return (include_dir, lib_dir) for an installed x86_64 musl SDK, or None."""
    candidates = (
        (Path("/usr/lib/musl/include"), Path("/usr/lib/musl/lib")),
        (Path("/usr/include/x86_64-linux-musl"), Path("/usr/lib/x86_64-linux-musl")),
    )
    for inc_dir, lib_dir in candidates:
        if (inc_dir / "stdlib.h").exists() and (lib_dir / "libc.a").exists():
            return inc_dir, lib_dir
    return None


@pytest.mark.skipif(
    platform.system() != "Linux"
    or not Path("/usr/include/linux/types.h").exists()
    or _detect_host_musl_sdk() is None
    or not shutil.which("clang"),
    reason="requires Linux musl SDK, kernel headers, and Clang",
)
def test_musl_autotools_project_custom_args_and_cache_hit(tmp_path):
    """Verify asciichat_musl_autotools_project forwards custom configure/build args and hits warm cache."""
    musl_sdk = _detect_host_musl_sdk()
    assert musl_sdk is not None
    musl_inc_dir, musl_lib_dir = musl_sdk

    fake_src = tmp_path / "fake-dep"
    fake_src.mkdir()
    (fake_src / "configure").write_text(
        """#!/bin/sh
set -eu
prefix=""
custom_seen=0
for arg in "$@"; do
  case "$arg" in
    --prefix=*) prefix="${arg#--prefix=}" ;;
    --enable-custom-codec) custom_seen=1 ;;
  esac
done
test "$custom_seen" -eq 1
test -n "$prefix"
# Verify direct clang works in compile (-c), full link, and CFLAGS-only link probe
# modes (the latter is used by GMP's GMP_PROG_CC_WORKS without LDFLAGS).
printf 'int dep_fn(void) { return 7; }\\n' > lib.c
printf 'extern int dep_fn(void); int main(void) { return dep_fn() != 7; }\\n' > probe.c
"$CC" $CFLAGS -c lib.c -o lib.o
"$CC" $CFLAGS probe.c lib.o -o probe-cflags-only
./probe-cflags-only
"$CC" $CFLAGS probe.c lib.o $LDFLAGS -o probe
./probe
cat > Makefile <<EOF
all: custom-target
custom-target:
\tar rcs libfake.a lib.o
install:
\tmkdir -p "$prefix/lib" "$prefix/include"
\tcp libfake.a "$prefix/lib/libfake.a"
\tprintf 'int dep_fn(void);\\n' > "$prefix/include/fake.h"
EOF
""",
        encoding="utf-8",
    )
    os.chmod(fake_src / "configure", 0o755)

    builtins = subprocess.run(
        [
            "clang",
            "--target=x86_64-linux-musl",
            "-rtlib=compiler-rt",
            "-print-libgcc-file-name",
        ],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()
    if not Path(builtins).is_file():
        pytest.skip("musl compiler-rt builtins not installed")

    proj = tmp_path / "proj"
    proj.mkdir()
    (proj / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(musl_autotools_fixture NONE)
set(USE_MUSL ON)
set(DEPENDENCY_CACHE_SRC_DIR "{(tmp_path / "cache/src").as_posix()}")
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache/build").as_posix()}")
set(MUSL_DEPS_DIR_STATIC "{(tmp_path / "cache/build").as_posix()}")
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER "{shutil.which("clang")}")
set(CMAKE_CXX_COMPILER "{shutil.which("clang++") or shutil.which("clang")}")
set(CMAKE_C_COMPILER_ID Clang)
set(CMAKE_CXX_COMPILER_ID Clang)
set(MUSL_INCLUDE_DIR "{musl_inc_dir.as_posix()}")
set(MUSL_LIBDIR "{musl_lib_dir.as_posix()}")
set(MUSL_TARGET x86_64-linux-musl)
set(MUSL_COMPILER_RT_PATH "{builtins}")
include("{ROOT.as_posix()}/cmake/toolchains/MuslFlags.cmake")
asciichat_musl_select_linker()
include("{ROOT.as_posix()}/cmake/utils/MuslDep.cmake")
asciichat_musl_autotools_project(
  fakedep
  TARGET_NAME fakedep-musl
  SOURCE_DIR "{fake_src.as_posix()}"
  PREFIX_VAR FAKEDEP_PREFIX
  EXTRA_CFLAGS -DTEST_CUSTOM_MACRO=1
  CONFIGURE_ARGS --enable-custom-codec
  BUILD_ARGS custom-target
  ARCHIVES libfake.a
  READY_FILES include/fake.h)
file(WRITE "${{CMAKE_BINARY_DIR}}/prefix.txt" "${{FAKEDEP_PREFIX}}")
''',
        encoding="utf-8",
    )

    build1 = tmp_path / "b1"
    subprocess.run(
        ["cmake", "-S", str(proj), "-B", str(build1), "-G", "Ninja"], check=True
    )
    subprocess.run(
        ["cmake", "--build", str(build1), "--target", "fakedep-musl"], check=True
    )
    prefix = Path((build1 / "prefix.txt").read_text(encoding="utf-8").strip())
    assert (prefix / "lib/libfake.a").is_file()
    assert (prefix / "include/fake.h").is_file()

    # Second independent build directory must hit the warm cache without running configure.
    build2 = tmp_path / "b2"
    res2 = subprocess.run(
        ["cmake", "-S", str(proj), "-B", str(build2), "-G", "Ninja"],
        check=True,
        capture_output=True,
        text=True,
    )
    assert "fakedep" in res2.stdout and "found in cache" in res2.stdout


def test_musl_cmake_args_forwards_linker_and_musl_vars(tmp_path):
    """Verify asciichat_musl_cmake_args forwards CMAKE_LINKER_TYPE on glibc and full SDK vars on musl."""
    script = tmp_path / "cmake_args.cmake"
    script.write_text(
        f'''set(USE_MUSL ${{TEST_MUSL}})
set(CMAKE_LINKER_TYPE WILD)
set(CMAKE_C_USING_LINKER_WILD "--ld-path=/usr/bin/ld.wild")
set(MUSL_TARGET x86_64-linux-musl)
set(MUSL_INCLUDE_DIR /usr/lib/musl/include)
set(MUSL_LIBDIR /usr/lib/musl/lib)
set(KERNEL_HEADERS_DIR /tmp/linux-headers)
include("{ROOT.as_posix()}/cmake/utils/MuslDep.cmake")
asciichat_musl_cmake_args(_names)
asciichat_musl_cmake_args(_defs AS_DEFINE_ARGS)
file(WRITE "{(tmp_path / "args.txt").as_posix()}" "NAMES=${{_names}}\nDEFS=${{_defs}}\n")
''',
        encoding="utf-8",
    )
    subprocess.run(["cmake", "-DTEST_MUSL=OFF", "-P", str(script)], check=True)
    text_glibc = (tmp_path / "args.txt").read_text(encoding="utf-8")
    assert "CMAKE_LINKER_TYPE" in text_glibc
    assert "-DCMAKE_LINKER_TYPE:STRING=WILD" in text_glibc
    assert "MUSL_INCLUDE_DIR" not in text_glibc

    subprocess.run(
        [
            "cmake",
            "-DTEST_MUSL=ON",
            f"-DDEPENDENCY_CACHE_SRC_DIR={(tmp_path / 's').as_posix()}",
            f"-DMUSL_DEPS_DIR_STATIC={(tmp_path / 'b').as_posix()}",
            f"-DCMAKE_C_COMPILER={shutil.which('clang') or 'clang'}",
            "-P",
            str(script),
        ],
        check=True,
    )
    text_musl = (tmp_path / "args.txt").read_text(encoding="utf-8")
    for expected in (
        "-DCMAKE_LINKER_TYPE:STRING=WILD",
        "-DMUSL_TARGET:STRING=x86_64-linux-musl",
        "-DMUSL_INCLUDE_DIR:STRING=/usr/lib/musl/include",
        "-DMUSL_LIBDIR:STRING=/usr/lib/musl/lib",
        "-DKERNEL_HEADERS_DIR:STRING=/tmp/linux-headers",
    ):
        assert expected in text_musl, f"Missing {expected} in {text_musl}"


def test_external_prepare_env_native_and_pkgconfig(tmp_path):
    """Verify asciichat_external_prepare_env on native builds, pkg-config isolation, and cache key sensitivity."""
    script = tmp_path / "external_prepare_env.cmake"
    out_file = tmp_path / "out.txt"
    script.write_text(
        f'''set(USE_MUSL OFF)
set(PLATFORM_IOS OFF)
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_BUILD_TYPE "${{TEST_BUILD_TYPE}}")
set(CMAKE_C_COMPILER /usr/bin/fake-cc)
set(CMAKE_CXX_COMPILER /usr/bin/fake-cxx)
set(CMAKE_C_COMPILER_VERSION 19.1.0)
set(CMAKE_AR /usr/bin/fake-ar)
set(CMAKE_RANLIB /usr/bin/fake-ranlib)
include("{ROOT.as_posix()}/cmake/utils/ExternalDep.cmake")
set(_isolate_opt)
if(TEST_ISOLATE_PC)
  set(_isolate_opt ISOLATE_PKG_CONFIG)
endif()
asciichat_external_prepare_env(
  _dep
  ${{_isolate_opt}}
  INCLUDE_DIRS /opt/dep1/include /opt/dep2/include
  LIB_DIRS /opt/dep1/lib
  EXTRA_CFLAGS "${{TEST_EXTRA_CFLAG}}" -O2
  EXTRA_LDFLAGS -Wl,--as-needed
  EXTRA_LIBS -lfoo
  PKG_CONFIG_DIRS /opt/dep1/lib/pkgconfig /opt/dep2/lib/pkgconfig
  EXTRA_ENV "CUSTOM_TOOL=/usr/bin/tool"
  CACHE_INPUTS "${{TEST_CACHE_INPUT}}")
file(WRITE "{out_file.as_posix()}"
  "CC=${{_dep_CC}}\n"
  "CFLAGS=${{_dep_CFLAGS}}\n"
  "CPPFLAGS=${{_dep_CPPFLAGS}}\n"
  "LDFLAGS=${{_dep_LDFLAGS}}\n"
  "LIBS=${{_dep_LIBS}}\n"
  "HOST=${{_dep_HOST}}\n"
  "CACHE_KEY=${{_dep_CACHE_KEY}}\n"
  "ENV=${{_dep_ENV_CMD}}\n")
''',
        encoding="utf-8",
    )

    env = os.environ.copy()
    env["PKG_CONFIG_PATH"] = "/sys/existing/pkgconfig"

    def run_case(
        *,
        isolate_pc: bool,
        extra_cflag: str = "-DFOO=1",
        build_type: str = "Release",
        cache_input: str = "v1",
    ) -> dict[str, str]:
        subprocess.run(
            [
                "cmake",
                f"-DTEST_ISOLATE_PC={'ON' if isolate_pc else 'OFF'}",
                f"-DTEST_EXTRA_CFLAG={extra_cflag}",
                f"-DTEST_BUILD_TYPE={build_type}",
                f"-DTEST_CACHE_INPUT={cache_input}",
                "-P",
                str(script),
            ],
            check=True,
            capture_output=True,
            text=True,
            env=env,
        )
        return dict(
            line.split("=", 1)
            for line in out_file.read_text(encoding="utf-8").splitlines()
            if "=" in line
        )

    native = run_case(isolate_pc=False)
    native_repeat = run_case(isolate_pc=False)
    isolated = run_case(isolate_pc=True)
    flag_changed = run_case(isolate_pc=False, extra_cflag="-DFOO=2")
    input_changed = run_case(isolate_pc=False, cache_input="v2")

    assert native["CC"] == "/usr/bin/fake-cc"
    assert "-I/opt/dep1/include" in native["CFLAGS"]
    assert "-I/opt/dep2/include" in native["CFLAGS"]
    assert "-DFOO=1" in native["CFLAGS"]
    assert "-O2" in native["CFLAGS"]
    assert "-L/opt/dep1/lib" in native["LDFLAGS"]
    assert "-Wl,--as-needed" in native["LDFLAGS"]
    assert native["LIBS"] == "-lfoo"
    assert native["HOST"] == ""
    assert "CUSTOM_TOOL=/usr/bin/tool" in native["ENV"]

    # Non-isolated mode prepends PKG_CONFIG_DIRS onto existing PKG_CONFIG_PATH.
    assert (
        "PKG_CONFIG_PATH=/opt/dep1/lib/pkgconfig:/opt/dep2/lib/pkgconfig:/sys/existing/pkgconfig"
        in native["ENV"]
    )
    assert "PKG_CONFIG_LIBDIR=" not in native["ENV"]

    # ISOLATE_PKG_CONFIG clears PKG_CONFIG_PATH and sets PKG_CONFIG_LIBDIR exclusively.
    assert "PKG_CONFIG_PATH=;" in isolated["ENV"]
    assert (
        "PKG_CONFIG_LIBDIR=/opt/dep1/lib/pkgconfig:/opt/dep2/lib/pkgconfig"
        in isolated["ENV"]
    )
    assert "/sys/existing/pkgconfig" not in isolated["ENV"]

    # CACHE_KEY is deterministic for identical inputs and sensitive to changes.
    assert len(native["CACHE_KEY"]) == 16
    assert native["CACHE_KEY"] == native_repeat["CACHE_KEY"]
    assert (
        len(
            {
                native["CACHE_KEY"],
                isolated["CACHE_KEY"],
                flag_changed["CACHE_KEY"],
                input_changed["CACHE_KEY"],
            }
        )
        == 4
    )


@pytest.mark.skipif(
    platform.system() == "Windows"
    or not shutil.which("make")
    or not shutil.which("ninja"),
    reason="requires POSIX shell, make, and ninja",
)
def test_external_autotools_project_canonical_target_and_cache_hit(tmp_path):
    """Verify asciichat_external_autotools_project creates canonical <name>-build, substitutes placeholders, wires IMPORTED_TARGET, and hits warm cache."""
    compiler = shutil.which("clang") or shutil.which("cc") or "/usr/bin/cc"
    configure_log = tmp_path / "configure_calls.log"
    build_log = tmp_path / "build_calls.log"
    captured_args = tmp_path / "captured_args.txt"

    fake_src = tmp_path / "fake-dep"
    fake_src.mkdir()
    (fake_src / "configure").write_text(
        f"""#!/bin/sh
set -eu
echo call >> "{configure_log.as_posix()}"
prefix=""
custom_prefix=""
custom_cc=""
custom_cflags=""
for arg in "$@"; do
  case "$arg" in
    --prefix=*) prefix="${{arg#--prefix=}}" ;;
    --custom-prefix=*) custom_prefix="${{arg#--custom-prefix=}}" ;;
    --custom-cc=*) custom_cc="${{arg#--custom-cc=}}" ;;
    --custom-cflags=*) custom_cflags="${{arg#--custom-cflags=}}" ;;
  esac
done
test -n "$prefix"
test "$custom_prefix" = "$prefix"
test "$custom_cc" = "$CC"
test "$custom_cflags" = "$CFLAGS"
cat > "{captured_args.as_posix()}" <<EOF
PREFIX=$prefix
CUSTOM_PREFIX=$custom_prefix
CUSTOM_CC=$custom_cc
CUSTOM_CFLAGS=$custom_cflags
EOF
cat > Makefile <<EOF
all:
\techo build >> "{build_log.as_posix()}"
\tprintf '!<arch>\\n' > libfake.a
install:
\tmkdir -p "$prefix/lib" "$prefix/include"
\tcp libfake.a "$prefix/lib/libfake.a"
\tprintf 'int fake_dep_fn(void);\\n' > "$prefix/include/fake.h"
EOF
""",
        encoding="utf-8",
    )
    os.chmod(fake_src / "configure", 0o755)

    proj = tmp_path / "proj"
    proj.mkdir()
    (proj / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(external_autotools_fixture NONE)
set(USE_MUSL OFF)
set(PLATFORM_IOS OFF)
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_BUILD_TYPE Release)
set(CMAKE_C_COMPILER "{compiler}")
set(CMAKE_CXX_COMPILER "{compiler}")
set(DEPENDENCY_CACHE_SRC_DIR "{(tmp_path / "cache/src").as_posix()}")
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache/build").as_posix()}")
include("{ROOT.as_posix()}/cmake/utils/ExternalDep.cmake")
asciichat_external_autotools_project(
  fakedep
  SOURCE_DIR "{fake_src.as_posix()}"
  PREFIX_VAR FAKEDEP_PREFIX
  EXTRA_CFLAGS -DTEST_PLACEHOLDER=1 -O2
  CONFIGURE_ARGS
    --custom-prefix=<PREFIX>
    --custom-cc=<CC>
    --custom-cflags=<CFLAGS>
  ARCHIVES libfake.a
  READY_FILES include/fake.h
  IMPORTED_TARGET fakedep)
set(_has_build 0)
set(_has_musl 0)
set(_has_linux 0)
set(_has_imported 0)
if(TARGET fakedep-build)
  set(_has_build 1)
endif()
if(TARGET fakedep-musl)
  set(_has_musl 1)
endif()
if(TARGET fakedep-linux)
  set(_has_linux 1)
endif()
if(TARGET fakedep)
  set(_has_imported 1)
  get_target_property(_imp_loc fakedep IMPORTED_LOCATION)
  get_target_property(_imp_inc fakedep INTERFACE_INCLUDE_DIRECTORIES)
endif()
file(WRITE "${{CMAKE_BINARY_DIR}}/info.txt"
  "PREFIX=${{FAKEDEP_PREFIX}}\n"
  "HAS_BUILD=${{_has_build}}\n"
  "HAS_MUSL=${{_has_musl}}\n"
  "HAS_LINUX=${{_has_linux}}\n"
  "HAS_IMPORTED=${{_has_imported}}\n"
  "IMPORTED_LOCATION=${{_imp_loc}}\n"
  "INTERFACE_INCLUDE_DIRECTORIES=${{_imp_inc}}\n")
''',
        encoding="utf-8",
    )

    def read_info(build_dir: Path) -> dict[str, str]:
        return dict(
            line.split("=", 1)
            for line in (build_dir / "info.txt")
            .read_text(encoding="utf-8")
            .splitlines()
            if "=" in line
        )

    build1 = tmp_path / "b1"
    subprocess.run(
        ["cmake", "-S", str(proj), "-B", str(build1), "-G", "Ninja"],
        check=True,
        capture_output=True,
        text=True,
    )
    info1 = read_info(build1)
    prefix = Path(info1["PREFIX"])
    assert info1["HAS_BUILD"] == "1"
    assert info1["HAS_MUSL"] == "0"
    assert info1["HAS_LINUX"] == "0"
    assert info1["HAS_IMPORTED"] == "1"
    assert info1["IMPORTED_LOCATION"] == (prefix / "lib/libfake.a").as_posix()
    assert info1["INTERFACE_INCLUDE_DIRECTORIES"] == (prefix / "include").as_posix()

    subprocess.run(
        ["cmake", "--build", str(build1), "--target", "fakedep-build"],
        check=True,
        capture_output=True,
        text=True,
    )
    assert (prefix / "lib/libfake.a").is_file()
    assert (prefix / "include/fake.h").is_file()
    assert len(configure_log.read_text(encoding="utf-8").splitlines()) == 1
    assert len(build_log.read_text(encoding="utf-8").splitlines()) == 1

    captured = dict(
        line.split("=", 1)
        for line in captured_args.read_text(encoding="utf-8").splitlines()
        if "=" in line
    )
    assert captured["CUSTOM_PREFIX"] == prefix.as_posix()
    assert captured["CUSTOM_CC"] == compiler
    assert "-DTEST_PLACEHOLDER=1" in captured["CUSTOM_CFLAGS"]
    assert "-O2" in captured["CUSTOM_CFLAGS"]

    # Second independent build directory must hit the warm cache and skip configure/build.
    build2 = tmp_path / "b2"
    res2 = subprocess.run(
        ["cmake", "-S", str(proj), "-B", str(build2), "-G", "Ninja"],
        check=True,
        capture_output=True,
        text=True,
    )
    assert "fakedep" in res2.stdout and "found in cache" in res2.stdout
    info2 = read_info(build2)
    assert info2 == info1

    subprocess.run(
        ["cmake", "--build", str(build2), "--target", "fakedep-build"],
        check=True,
        capture_output=True,
        text=True,
    )
    assert len(configure_log.read_text(encoding="utf-8").splitlines()) == 1
    assert len(build_log.read_text(encoding="utf-8").splitlines()) == 1


@pytest.mark.parametrize("cross", [False, True])
def test_libdatachannel_child_resolves_target_zlib_before_upstream(tmp_path, cross):
    """libdatachannel's cached child must expose ZLIB::ZLIB for OpenSSL without host pkg-config on cross builds."""
    zlib_dir = tmp_path / "target-zlib"
    (zlib_dir / "include").mkdir(parents=True)
    (zlib_dir / "lib").mkdir(parents=True)
    zlib_header = zlib_dir / "include/zlib.h"
    zlib_header.write_text('#define ZLIB_VERSION "1.3.1"\n', encoding="utf-8")
    zlib_lib = zlib_dir / "lib/libz.a"
    zlib_lib.write_bytes(b"!<arch>\n")

    upstream = tmp_path / "upstream"
    upstream.mkdir()
    (upstream / "stub.c").write_text("int stub(void) { return 0; }\n", encoding="utf-8")
    report = tmp_path / f"report-{int(cross)}.txt"
    (upstream / "CMakeLists.txt").write_text(
        f'''if(NOT TARGET ZLIB::ZLIB)
  message(FATAL_ERROR "ZLIB::ZLIB must be resolved before upstream OpenSSL discovery")
endif()
get_target_property(_zlib_loc ZLIB::ZLIB IMPORTED_LOCATION)
if(NOT _zlib_loc)
  get_target_property(_zlib_loc ZLIB::ZLIB IMPORTED_LOCATION_RELEASE)
endif()
get_target_property(_zlib_inc ZLIB::ZLIB INTERFACE_INCLUDE_DIRECTORIES)
file(WRITE "{report.as_posix()}"
  "ZLIB_LOC=${{_zlib_loc}}\\n"
  "ZLIB_INC=${{_zlib_inc}}\\n"
  "DISABLE_PKGCONFIG=${{CMAKE_DISABLE_FIND_PACKAGE_PkgConfig}}\\n")
add_library(datachannel STATIC stub.c)
add_library(juice STATIC stub.c)
add_library(usrsctp STATIC stub.c)
''',
        encoding="utf-8",
    )

    build_dir = tmp_path / f"build-{int(cross)}"
    subprocess.run(
        [
            "cmake",
            "-G",
            "Ninja",
            "-S",
            str(ROOT / "cmake/deps/libdatachannel"),
            "-B",
            str(build_dir),
            f"-DLIBDATACHANNEL_SOURCE_DIR={upstream.as_posix()}",
            "-DLIBDATACHANNEL_CACHE_SHARED=OFF",
            f"-DLIBDATACHANNEL_CACHE_CROSS={'ON' if cross else 'OFF'}",
            f"-DLIBDATACHANNEL_CACHE_ZLIB_LIBRARY={zlib_lib.as_posix()}",
            f"-DLIBDATACHANNEL_CACHE_ZLIB_INCLUDE={(zlib_dir / 'include').as_posix()}",
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    info = dict(
        line.split("=", 1)
        for line in report.read_text(encoding="utf-8").splitlines()
        if "=" in line
    )
    assert Path(info["ZLIB_LOC"]).resolve() == zlib_lib.resolve()
    assert Path(info["ZLIB_INC"]).resolve() == (zlib_dir / "include").resolve()
    assert info["DISABLE_PKGCONFIG"] == ("TRUE" if cross else "")


def test_find_zlib_shim_resolves_provider_include_dirs(tmp_path):
    """FindZLIB shim must resolve provider INTERFACE_INCLUDE_DIRECTORIES and not set ZLIB_FOUND when empty."""
    custom_inc = tmp_path / "custom-zlib/include"
    custom_inc.mkdir(parents=True)
    (custom_inc / "zlib.h").write_text(
        '#define ZLIB_VERSION "1.3.1"\n', encoding="utf-8"
    )
    custom_lib = tmp_path / "custom-zlib/lib/libz.so"
    custom_lib.parent.mkdir(parents=True)
    custom_lib.write_bytes(b"stub")

    proj = tmp_path / "proj"
    proj.mkdir()
    report = tmp_path / "find_zlib.txt"
    (proj / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(test_find_zlib NONE)
list(PREPEND CMAKE_MODULE_PATH "{(ROOT / "cmake/find").as_posix()}")
add_library(PkgConfig::_test_zlib INTERFACE IMPORTED)
set_target_properties(PkgConfig::_test_zlib PROPERTIES
  INTERFACE_LINK_LIBRARIES "{custom_lib.as_posix()}"
  INTERFACE_INCLUDE_DIRECTORIES "{custom_inc.as_posix()}")
add_library(zlib INTERFACE)
target_link_libraries(zlib INTERFACE PkgConfig::_test_zlib)
find_package(ZLIB QUIET)
file(WRITE "{report.as_posix()}"
  "FOUND=${{ZLIB_FOUND}}\\n"
  "LIB=${{ZLIB_LIBRARIES}}\\n"
  "INC=${{ZLIB_INCLUDE_DIRS}}\\n")
''',
        encoding="utf-8",
    )
    subprocess.run(
        ["cmake", "-G", "Ninja", "-S", str(proj), "-B", str(tmp_path / "b1")],
        check=True,
        capture_output=True,
        text=True,
    )
    info = dict(
        line.split("=", 1)
        for line in report.read_text(encoding="utf-8").splitlines()
        if "=" in line
    )
    assert info["FOUND"] == "TRUE"
    assert Path(info["LIB"]).resolve() == custom_lib.resolve()
    assert Path(info["INC"]).resolve() == custom_inc.resolve()

    # In cross-builds, if neither zlib nor its provider exposes headers, ZLIB_FOUND must remain FALSE.
    proj_empty = tmp_path / "proj_empty"
    proj_empty.mkdir()
    report_empty = tmp_path / "find_zlib_empty.txt"
    (proj_empty / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(test_find_zlib_empty NONE)
set(USE_MUSL ON)
list(PREPEND CMAKE_MODULE_PATH "{(ROOT / "cmake/find").as_posix()}")
add_library(PkgConfig::_test_zlib_empty INTERFACE IMPORTED)
set_target_properties(PkgConfig::_test_zlib_empty PROPERTIES
  INTERFACE_LINK_LIBRARIES "{custom_lib.as_posix()}")
add_library(zlib INTERFACE)
target_link_libraries(zlib INTERFACE PkgConfig::_test_zlib_empty)
find_package(ZLIB QUIET)
file(WRITE "{report_empty.as_posix()}"
  "FOUND=${{ZLIB_FOUND}}\\n"
  "INC=${{ZLIB_INCLUDE_DIRS}}\\n")
''',
        encoding="utf-8",
    )
    subprocess.run(
        ["cmake", "-G", "Ninja", "-S", str(proj_empty), "-B", str(tmp_path / "b2")],
        check=True,
        capture_output=True,
        text=True,
    )
    info_empty = dict(
        line.split("=", 1)
        for line in report_empty.read_text(encoding="utf-8").splitlines()
        if "=" in line
    )
    assert info_empty["FOUND"] == "FALSE"
    assert info_empty["INC"] == ""


@pytest.mark.skipif(
    platform.system() != "Linux", reason="glibc POSIX/BSD extension test"
)
def test_libwebsockets_child_exposes_posix_extensions_under_strict_parent_c_flags(
    tmp_path,
):
    """libwebsockets child must compile POSIX/BSD APIs even when parent passes -std=c2x."""
    upstream = tmp_path / "upstream"
    upstream.mkdir()
    (upstream / "posix_check.c").write_text(
        """#include <signal.h>
#include <unistd.h>
#include <net/if.h>

int lws_posix_probe(siginfo_t *si, char *buf, size_t len) {
  (void)si;
  return gethostname(buf, len) + (int)IFF_UP;
}
""",
        encoding="utf-8",
    )
    (upstream / "CMakeLists.txt").write_text(
        """add_library(websockets_shared SHARED posix_check.c)
""",
        encoding="utf-8",
    )

    build_dir = tmp_path / "build"
    subprocess.run(
        [
            "cmake",
            "-G",
            "Ninja",
            "-S",
            str(ROOT / "cmake/deps/libwebsockets"),
            "-B",
            str(build_dir),
            f"-DLIBWEBSOCKETS_SOURCE_DIR={upstream.as_posix()}",
            "-DLWS_CACHE_SHARED=ON",
            "-DLWS_CACHE_CROSS=OFF",
            "-DCMAKE_C_STANDARD=11",
            "-DCMAKE_C_FLAGS=-std=c2x",
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    subprocess.run(
        ["cmake", "--build", str(build_dir), "--target", "websockets_shared"],
        check=True,
        capture_output=True,
        text=True,
    )


@pytest.mark.skipif(
    platform.system() != "Linux"
    or not Path("/usr/include/linux/types.h").exists()
    or not shutil.which("clang"),
    reason="requires Linux kernel headers and Clang",
)
def test_libassuan_musl_passes_isolated_gpgrt_config(tmp_path):
    """libassuan musl builds must pin GPGRT_CONFIG to the staged libgpg-error prefix, never host /usr/bin/gpgrt-config."""
    fake_musl_inc = tmp_path / "fake-musl" / "include"
    fake_musl_lib = tmp_path / "fake-musl" / "lib"
    fake_musl_inc.mkdir(parents=True)
    fake_musl_lib.mkdir(parents=True)
    (fake_musl_inc / "stdlib.h").write_text(
        "/* synthetic musl header */\n", encoding="utf-8"
    )
    (fake_musl_lib / "libc.a").write_bytes(b"!<arch>\n")

    gpg_prefix = tmp_path / "fake-gpg-error"
    (gpg_prefix / "include").mkdir(parents=True)
    (gpg_prefix / "lib" / "pkgconfig").mkdir(parents=True)
    (gpg_prefix / "bin").mkdir(parents=True)

    proj = tmp_path / "proj"
    proj.mkdir()
    (proj / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(libassuan_gpgrt_fixture NONE)
set(USE_MUSL ON)
set(CMAKE_BUILD_TYPE Release)
set(DEPENDENCY_CACHE_SRC_DIR "{(tmp_path / "cache/src").as_posix()}")
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache/build").as_posix()}")
set(MUSL_DEPS_DIR_STATIC "{(tmp_path / "cache/build").as_posix()}")
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER "{shutil.which("clang")}")
set(CMAKE_CXX_COMPILER "{shutil.which("clang++") or shutil.which("clang")}")
set(CMAKE_C_COMPILER_ID Clang)
set(CMAKE_CXX_COMPILER_ID Clang)
set(MUSL_INCLUDE_DIR "{fake_musl_inc.as_posix()}")
set(MUSL_LIBDIR "{fake_musl_lib.as_posix()}")
set(MUSL_TARGET x86_64-linux-musl)
set(MUSL_COMPILER_RT_PATH /tmp/fake-compiler-rt.a)
set(ASCIICHAT_LINKER_TYPE LLD)
set(ASCIICHAT_LINKER_FLAG -fuse-ld=lld)
set(ASCIICHAT_LINKER_NAME lld)
add_library(libgpg-error INTERFACE)
add_custom_target(libgpg-error-build)
set(LIBGPG_ERROR_PREFIX "{gpg_prefix.as_posix()}")
set(LIBGPG_ERROR_BUILD_TARGET libgpg-error-build)
include("{ROOT.as_posix()}/cmake/deps/Libassuan.cmake")
file(WRITE "${{CMAKE_BINARY_DIR}}/assuan_build_dir.txt" "${{LIBASSUAN_BUILD_DIR}}")
''',
        encoding="utf-8",
    )

    build = tmp_path / "build"
    subprocess.run(
        ["cmake", "-G", "Ninja", "-S", str(proj), "-B", str(build)],
        check=True,
        capture_output=True,
        text=True,
    )
    assuan_build_dir = Path(
        (build / "assuan_build_dir.txt").read_text(encoding="utf-8").strip()
    )
    configure_script = (
        assuan_build_dir / "stamps" / "libassuan-build-configure-Release.cmake"
    )
    assert configure_script.is_file(), f"Missing {configure_script}"
    text = configure_script.read_text(encoding="utf-8")
    assert f"GPGRT_CONFIG={gpg_prefix.as_posix()}/bin/gpgrt-config" in text
    assert f"PKG_CONFIG_LIBDIR={gpg_prefix.as_posix()}/lib/pkgconfig" in text
    assert "PKG_CONFIG_PATH=" in text
    assert f"--with-libgpg-error-prefix={gpg_prefix.as_posix()}" in text


def test_aarch64_musl_symbol_ordering_fixes_full_size_sigsetjmp_link(tmp_path):
    clang = shutil.which("clang")
    lld = shutil.which("ld.lld")
    if not clang or not lld:
        pytest.skip("clang and ld.lld are required for aarch64 link verification")

    # Query asciichat_musl_link_flags() for aarch64-linux-musl with LLD.
    script = tmp_path / "query.cmake"
    out_file = tmp_path / "flags.txt"
    script.write_text(
        f'''set(MUSL_TARGET aarch64-linux-musl)
set(MUSL_LIBDIR /usr/lib/aarch64-linux-musl)
set(CMAKE_C_COMPILER_ID Clang)
set(ASCIICHAT_LINKER_TYPE LLD)
set(ASCIICHAT_LINKER_NAME lld)
set(ASCIICHAT_LINKER_FLAG -fuse-ld=lld)
include("{ROOT.as_posix()}/cmake/toolchains/MuslFlags.cmake")
asciichat_musl_link_flags(exe_flags shared_flags c_libs cxx_libs INCLUDE_LINKER_FLAG)
file(WRITE "{out_file.as_posix()}" "${{exe_flags}}")
''',
        encoding="utf-8",
    )
    subprocess.run(["cmake", "-P", str(script)], check=True)
    exe_flags = out_file.read_text(encoding="utf-8").strip()
    order_file = ROOT / "cmake/toolchains/aarch64-musl-symbol-order.order"
    assert f'--symbol-ordering-file="{order_file.as_posix()}"' in exe_flags
    assert "--no-warn-symbol-ordering" in exe_flags

    # Assemble a >5 MiB aarch64 static-PIE link where sigsetjmp branches to
    # setjmp with cbz (R_AARCH64_CONDBR19, +/-1 MiB range).
    sources = {
        "setjmp.s": ".global setjmp\n.type setjmp,%function\nsetjmp:\n mov x0, #0\n ret\n",
        "sigsetjmp.s": (
            ".global sigsetjmp\n.global __sigsetjmp\n"
            ".type sigsetjmp,%function\n.type __sigsetjmp,%function\n"
            "sigsetjmp:\n__sigsetjmp:\n cbz w1, setjmp\n mov x0, #1\n ret\n"
        ),
        "pad.s": (
            '.section .text.pad,"ax",@progbits\n'
            ".global pad_fn\n.type pad_fn,%function\n"
            "pad_fn:\n .space 5 * 1024 * 1024, 0x1f\n ret\n"
        ),
        "start.s": (
            ".global _start\n.type _start,%function\n"
            "_start:\n bl setjmp\n bl pad_fn\n bl sigsetjmp\n ret\n"
        ),
    }
    objs = {}
    for name, content in sources.items():
        src = tmp_path / name
        obj = tmp_path / f"{src.stem}.o"
        src.write_text(content, encoding="utf-8")
        subprocess.run(
            [clang, "--target=aarch64-linux-musl", "-c", str(src), "-o", str(obj)],
            check=True,
        )
        objs[src.stem] = str(obj)

    base_cmd = [
        lld,
        "-pie",
        "-static",
        "--no-dynamic-linker",
        "-e",
        "_start",
        objs["start"],
        objs["setjmp"],
        objs["pad"],
        objs["sigsetjmp"],
        "-o",
        str(tmp_path / "out.elf"),
    ]
    without_order = subprocess.run(base_cmd, capture_output=True, text=True)
    assert without_order.returncode != 0
    assert "R_AARCH64_CONDBR19" in without_order.stderr

    with_order = subprocess.run(
        base_cmd
        + [
            f"--symbol-ordering-file={order_file}",
            "--no-warn-symbol-ordering",
        ],
        capture_output=True,
        text=True,
    )
    assert with_order.returncode == 0, with_order.stderr


def test_windows_clang_debug_crt_matches_vcpkg_build_type(tmp_path):
    def query_runtime(
        build_type: str, vcpkg_build_type: str, sanitizers: str, triplet: str
    ) -> str:
        script = tmp_path / f"crt_{build_type}_{vcpkg_build_type}_{sanitizers}.cmake"
        out = tmp_path / f"crt_{build_type}_{vcpkg_build_type}_{sanitizers}.txt"
        script.write_text(
            f'''set(WIN32 TRUE)
set(CMAKE_C_SIMULATE_ID MSVC)
set(CMAKE_C_COMPILER_ID Clang)
set(CMAKE_BUILD_TYPE "{build_type}")
set(VCPKG_BUILD_TYPE "{vcpkg_build_type}")
set(VCPKG_TARGET_TRIPLET "{triplet}")
set(ASCIICHAT_ENABLE_SANITIZERS {sanitizers})
set(CMAKE_EXPORT_COMPILE_COMMANDS OFF)
include("{ROOT.as_posix()}/cmake/compilers/Detection.cmake")
file(WRITE "{out.as_posix()}" "${{CMAKE_MSVC_RUNTIME_LIBRARY}}")
''',
            encoding="utf-8",
        )
        subprocess.run(["cmake", "-P", str(script)], check=True)
        return out.read_text(encoding="utf-8").strip()

    assert (
        query_runtime("Debug", "debug", "OFF", "x64-windows") == "MultiThreadedDebugDLL"
    )
    assert (
        query_runtime("Dev", "debug", "OFF", "x64-windows") == "MultiThreadedDebugDLL"
    )
    assert (
        query_runtime("Debug", "release", "ON", "x64-windows-release")
        == "MultiThreadedDLL"
    )
    assert (
        query_runtime("Release", "release", "OFF", "x64-windows-static")
        == "MultiThreaded"
    )
    assert (
        query_runtime("Release", "release", "OFF", "x64-windows") == "MultiThreadedDLL"
    )


@pytest.mark.skipif(
    not shutil.which("clang") or not shutil.which("ninja"),
    reason="requires Clang and Ninja",
)
def test_cached_child_pruned_build_uses_artifact_hit(tmp_path):
    """Pruned child build dirs reuse verified artifacts without reconfiguring."""
    source = tmp_path / "source"
    child = tmp_path / "child"
    source.mkdir()
    child.mkdir()
    (child / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.30)\nproject(pruned_demo C)\n"
        'add_library(demo STATIC "${DEMO_SOURCE_DIR}/value.c")\n'
        'set_target_properties(demo PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")\n',
        encoding="utf-8",
    )
    (source / "value.c").write_text(
        "int demo_value(void) { return 42; }\n", encoding="utf-8"
    )
    (source / "main.c").write_text(
        "int demo_value(void);\nint main(void) { return demo_value() != 42; }\n",
        encoding="utf-8",
    )
    (source / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(pruned_child_fixture C)
set(DEPENDENCY_CACHE_BUILD_DIR "{(tmp_path / "cache").as_posix()}")
include("{ROOT.as_posix()}/cmake/utils/CachedChildLibrary.cmake")
asciichat_cached_child_library(demo "{child.as_posix()}" "${{CMAKE_CURRENT_SOURCE_DIR}}" DEMO_SOURCE_DIR demo demo demo child_binary)
file(WRITE "${{CMAKE_BINARY_DIR}}/child_binary.txt" "${{child_binary}}")
add_executable(smoke main.c)
target_link_libraries(smoke PRIVATE demo)
''',
        encoding="utf-8",
    )
    first = tmp_path / "first"
    subprocess.run(
        [
            "cmake",
            "-G",
            "Ninja",
            "-S",
            str(source),
            "-B",
            str(first),
            "-DCMAKE_BUILD_TYPE=Debug",
            "-DCMAKE_C_COMPILER=clang",
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    subprocess.run(
        ["cmake", "--build", str(first), "--target", "smoke"],
        check=True,
        capture_output=True,
        text=True,
    )
    child_binary = Path(
        (first / "child_binary.txt").read_text(encoding="utf-8").strip()
    )
    assert (child_binary / ".cached-artifacts-ready").is_file()

    # Simulate prune-deps-cache.py stripping CMake/Ninja build metadata while
    # keeping the compiled library and .cached-artifacts-ready stamp.
    for meta in ("CMakeCache.txt", "build.ninja", ".ninja_deps", ".ninja_log"):
        path = child_binary / meta
        if path.exists():
            path.unlink()
    cmake_files = child_binary / "CMakeFiles"
    if cmake_files.is_dir():
        shutil.rmtree(cmake_files)

    second = tmp_path / "second"
    subprocess.run(
        [
            "cmake",
            "-G",
            "Ninja",
            "-S",
            str(source),
            "-B",
            str(second),
            "-DCMAKE_BUILD_TYPE=Debug",
            "-DCMAKE_C_COMPILER=clang",
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    result = subprocess.run(
        ["cmake", "--build", str(second), "--target", "smoke"],
        check=True,
        capture_output=True,
        text=True,
    )
    assert "Cached dependency artifact hit (demo)" in result.stdout
    assert not (child_binary / "CMakeCache.txt").exists()
    subprocess.run(
        [str(second / ("smoke.exe" if os.name == "nt" else "smoke"))], check=True
    )


def test_sqlite3mc_prepare_validates_extracted_sources_not_just_ready_stamp(tmp_path):
    """SQLite3.cmake must re-extract when .ready exists but sqlite3mc_amalgamation.c was pruned."""
    src_cache = tmp_path / "cache-src"
    release_dir = src_cache / "sqlite3mc" / "sqlite3mc-2.7.1-sqlite-3.54.1-amalgamation"
    extracted = release_dir / "source"
    extracted.mkdir(parents=True)
    amalgamation = extracted / "sqlite3mc_amalgamation.c"
    amalgamation.write_text(
        "  int bypass = sqlite3mcExtractRawKey(userPassword, passwordLength,\n"
        "                                      keyOnly, KEYLENGTH_CHACHA20, SALTLENGTH_CHACHA20,\n"
        "                                      chacha20Cipher->m_key, chacha20Cipher->m_salt, &rc);\n"
        "#if !defined(_MSC_VER)\n"
        "#define SODIUM_MUL(out, x, y) out = ((uint128_t) x * y)\n"
        "  if (rc != SQLITE_OK)\n"
        "  {\n"
        "    /* Initialization failed, clean up cipher tables */\n",
        encoding="utf-8",
    )
    for header in ("sqlite3mc_amalgamation.h", "sqlite3.h", "sqlite3ext.h"):
        (extracted / header).write_text("/* stub */\n", encoding="utf-8")
    (extracted / ".ready").touch()

    proj = tmp_path / "proj"
    proj.mkdir()
    (proj / "CMakeLists.txt").write_text(
        f'''cmake_minimum_required(VERSION 3.30)
project(sqlite3mc_prepare_fixture C)
set(DEPENDENCY_CACHE_SRC_DIR "{src_cache.as_posix()}")
add_library(libsodium INTERFACE)
include("{ROOT.as_posix()}/cmake/deps/SQLite3.cmake")
if(NOT _asciichat_sqlite3_found)
  message(FATAL_ERROR "sqlite3 not configured")
endif()
''',
        encoding="utf-8",
    )

    # 1. With all extracted files + .ready present, configure succeeds offline
    #    even when source.zip has been pruned.
    subprocess.run(
        [
            "cmake",
            "-S",
            str(proj),
            "-B",
            str(tmp_path / "build-ok"),
        ],
        check=True,
        capture_output=True,
        text=True,
    )

    # 2. If sqlite3mc_amalgamation.c was pruned while .ready remained, prepare
    #    must enter the archive verification/extraction path rather than
    #    trusting .ready and failing on file(READ ... No such file).
    amalgamation.unlink()
    (release_dir / "source.zip").write_bytes(b"corrupt-archive")
    pruned_res = subprocess.run(
        [
            "cmake",
            "-S",
            str(proj),
            "-B",
            str(tmp_path / "build-pruned"),
        ],
        capture_output=True,
        text=True,
    )
    assert pruned_res.returncode != 0
    combined = pruned_res.stdout + pruned_res.stderr
    assert "SQLite3MC archive checksum mismatch" in combined
    assert "No such file or directory" not in combined
