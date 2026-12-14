"""Keep dependency build artifacts and patch bookkeeping out of the cache root."""

from pathlib import Path
import hashlib
import os
import subprocess
import tarfile

import pytest

ROOT = Path(__file__).resolve().parents[4]
pytestmark = pytest.mark.unit


def test_downloaded_source_revision_selects_child_build(tmp_path):
    """Old archive timestamps must not make a new revision reuse stale objects."""
    source = tmp_path / "source"
    child = tmp_path / "child"
    source.mkdir()
    child.mkdir()
    (child / "CMakeLists.txt").write_text(
        'cmake_minimum_required(VERSION 3.30)\nproject(child C)\n'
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
    assert "ninja: no work to do." in configure_and_build("third", 2)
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
    for platform, apply in (
        ("Linux-amd64-clang", "OFF"),
        ("Windows-amd64-clang", "ON"),
    ):
        result = tmp_path / f"{platform}.txt"
        command = [
            "cmake",
            f"-DVENDOR={vendor.as_posix()}",
            f"-DPATCH={patch.as_posix()}",
            f"-DDEPENDENCY_CACHE_SRC_DIR={(tmp_path / 'src' / platform).as_posix()}",
            f"-DDEPENDENCY_CACHE_BUILD_DIR={(tmp_path / 'build' / platform).as_posix()}",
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
target_link_libraries(app PRIVATE asciichat-rnnoise)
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
target_link_libraries(app PRIVATE asciichat-utf8proc)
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
target_link_libraries(app PRIVATE asciichat-fftw-float)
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
            assert "ninja: no work to do." in result.stdout
            assert "CMakeFiles/ctoon.dir" not in result.stdout
        app = build / ("app.exe" if os.name == "nt" else "app")
        subprocess.run([str(app)], check=True)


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
            assert "ninja: no work to do." in result.stdout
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
add_library(asciichat-project-options INTERFACE)
target_compile_definitions(asciichat-project-options INTERFACE DEBUG_MEMORY)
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
            assert "ninja: no work to do." in result.stdout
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
