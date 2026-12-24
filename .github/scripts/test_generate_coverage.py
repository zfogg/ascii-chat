import importlib.util
from pathlib import Path
import shutil
import shlex
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import xml.etree.ElementTree as ET

spec = importlib.util.spec_from_file_location(
    "coverage_report", Path(__file__).with_name("generate-coverage.py")
)
coverage_report = importlib.util.module_from_spec(spec)
spec.loader.exec_module(coverage_report)


class CoverageReportTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.root = Path(self.directory.name)
        self.report = self.root / "coverage.xml"

    def tearDown(self):
        self.directory.cleanup()

    def write_report(self, covered="1", filename="lib/audio/recording.c"):
        self.report.write_text(
            f'<coverage lines-covered="{covered}" lines-valid="2"><packages><package><classes>'
            f'<class filename="{filename}"/></classes></package></packages></coverage>'
        )

    def test_relative_report_retains_counts(self):
        self.write_report()
        self.assertEqual(coverage_report.validate_report(self.report), (1, 2))

    def test_empty_coverage_is_rejected(self):
        self.write_report(covered="0")
        with self.assertRaisesRegex(ValueError, "no executed"):
            coverage_report.validate_report(self.report)

    def test_absolute_source_is_rejected(self):
        self.write_report(filename=self.root.as_posix() + "/source.c")
        with self.assertRaisesRegex(ValueError, "repository-relative"):
            coverage_report.validate_report(self.report)

    def test_parent_traversal_is_rejected(self):
        self.write_report(filename="../source.c")
        with self.assertRaisesRegex(ValueError, "repository-relative"):
            coverage_report.validate_report(self.report)

    def test_missing_counters_are_rejected(self):
        with self.assertRaisesRegex(ValueError, "No matching"):
            coverage_report.generate(self.root, self.root, self.report)

    def test_gcov_command_preserves_executable_path_with_spaces(self):
        build = self.root / "build"
        build.mkdir()
        (build / "fixture.gcda").touch()
        (build / "fixture.gcno").touch()
        executable = self.root / "LLVM tools" / "llvm-cov"
        self.write_report()
        with (
            patch.object(
                coverage_report, "find_llvm_cov", return_value=str(executable)
            ),
            patch.object(coverage_report.shutil, "which", return_value=sys.executable),
            patch.object(coverage_report.subprocess, "run") as run,
        ):
            coverage_report.generate(self.root, build, self.report)
        args = run.call_args.args[0]
        command = args[args.index("--gcov-executable") + 1]
        self.assertEqual(shlex.split(command), [executable.as_posix(), "gcov"])

    @unittest.skipUnless(
        sys.platform == "linux"
        and shutil.which("clang")
        and shutil.which("cmake")
        and shutil.which("ninja")
        and importlib.util.find_spec("gcovr"),
        "Requires Linux, Clang sanitizers, CMake, Ninja and gcovr",
    )
    def test_source_coverage_excludes_sanitizer_generated_branches_without_changing_debug_default(
        self,
    ):
        module = Path(__file__).resolve().parents[2] / "cmake/platform/Sanitizers.cmake"
        source = self.root / "lib/main.c"
        source.parent.mkdir()
        source.write_text(
            "int read_value(const int *value) {\n  return *value;\n}\n"
            "int main(void) {\n  int value = 7;\n  return read_value(&value) - 7;\n}\n"
        )
        (self.root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.24)\nproject(fixture C)\n"
            "include(CheckCCompilerFlag)\n"
            f'include("{module.as_posix()}")\n'
            'if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")\n'
            "  configure_sanitizers(FALSE Debug)\nendif()\n"
            "add_executable(fixture lib/main.c)\n"
            "target_compile_options(fixture PRIVATE --coverage -O0)\n"
            "target_link_options(fixture PRIVATE --coverage)\n"
            "apply_sanitizers_to_target(fixture)\n"
        )
        build = self.root / "build"
        branch_counts = []
        for extra in (
            ["-DCMAKE_BUILD_TYPE=Debug"],
            ["-DCMAKE_BUILD_TYPE=Release", "-DASCIICHAT_ENABLE_SANITIZERS=OFF"],
        ):
            subprocess.run(
                [
                    "cmake",
                    "-S",
                    str(self.root),
                    "-B",
                    str(build),
                    "-G",
                    "Ninja",
                    f"-DCMAKE_C_COMPILER={shutil.which('clang')}",
                    *extra,
                ],
                check=True,
            )
            for counter in build.rglob("*.gcda"):
                counter.unlink()
            subprocess.run(["cmake", "--build", str(build)], check=True)
            subprocess.run([str(build / "fixture")], check=True)
            coverage_report.generate(self.root, build, self.report)
            branch_counts.append(
                int(ET.parse(self.report).getroot().get("branches-valid"))
            )
        self.assertGreater(
            branch_counts[0], 0, "Debug sanitizers remain enabled by default"
        )
        self.assertEqual(
            branch_counts[1], 0, "This fixture contains no source-level decisions"
        )

    def test_compiler_cache_types_include_explicit_command_line_selection(self):
        compiler = self.root / "clang"
        llvm_cov = self.root / "llvm-cov"
        compiler.touch()
        llvm_cov.touch()
        for cache_type in ("FILEPATH", "STRING", "UNINITIALIZED"):
            with self.subTest(cache_type=cache_type):
                (self.root / "CMakeCache.txt").write_text(
                    f"CMAKE_C_COMPILER:{cache_type}={compiler}\n"
                )
                with patch.object(
                    coverage_report.subprocess,
                    "check_output",
                    side_effect=["clang version 22.1.0", "LLVM version 22.1.0"],
                ):
                    self.assertEqual(
                        coverage_report.find_llvm_cov(self.root), str(llvm_cov)
                    )

    @unittest.skipUnless(
        shutil.which("clang") and shutil.which("cmake") and shutil.which("ninja"),
        "Requires CMake, Ninja and Clang",
    )
    def test_project_ipo_defaults_preserve_Catch2_target_opt_out(self):
        module = (
            Path(__file__).resolve().parents[2]
            / "cmake/compilers/ProjectSettings.cmake"
        )
        (self.root / "cmake/compilers").mkdir(parents=True)
        shutil.copy(
            module.parent / "CPUDetection.cmake",
            self.root / "cmake/compilers/CPUDetection.cmake",
        )
        (self.root / "main.c").write_text("int main(void) { return 0; }\n")
        (self.root / "tests").mkdir()
        (self.root / "tests/CMakeLists.txt").write_text(
            "add_executable(Catch2_fixture ../main.c)\n"
            "set_target_properties(Catch2_fixture PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF "
            "INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO OFF)\n"
            "set_property(TARGET Catch2_fixture PROPERTY ASCIICHAT_KEEP_TEST_REGISTRATION TRUE)\n"
            "add_executable(general_opt_out ../main.c)\n"
            "set_property(TARGET general_opt_out PROPERTY INTERPROCEDURAL_OPTIMIZATION OFF)\n"
        )
        (self.root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.24)\nproject(fixture C)\n"
            f'include("{module.as_posix()}")\nset(ASCIICHAT_ENABLE_IPO ON)\n'
            f'include("{(module.parents[1] / "compilers/Flags.cmake").as_posix()}")\n'
            "set(ASCIICHAT_ENABLE_COVERAGE ON)\n"
            "configure_release_flags(FALSE TRUE FALSE FALSE FALSE)\n"
            "add_executable(ascii-chat main.c)\nadd_subdirectory(tests)\n"
            "asciichat_finalize_project_settings()\n"
            "get_target_property(normal_release ascii-chat INTERPROCEDURAL_OPTIMIZATION_RELEASE)\n"
            "get_target_property(normal_relwithdebinfo ascii-chat INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO)\n"
            "get_target_property(test_release Catch2_fixture INTERPROCEDURAL_OPTIMIZATION_RELEASE)\n"
            "get_target_property(test_relwithdebinfo Catch2_fixture INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO)\n"
            "get_target_property(general general_opt_out INTERPROCEDURAL_OPTIMIZATION)\n"
            'file(WRITE "${CMAKE_BINARY_DIR}/ipo.txt" '
            '"${normal_release};${normal_relwithdebinfo};${test_release};${test_relwithdebinfo};${general}")\n'
        )
        build = self.root / "build"
        subprocess.run(
            [
                "cmake",
                "-S",
                str(self.root),
                "-B",
                str(build),
                "-G",
                "Ninja",
                f"-DCMAKE_C_COMPILER={shutil.which('clang')}",
                "-DCMAKE_BUILD_TYPE=Release",
            ],
            check=True,
        )
        self.assertEqual((build / "ipo.txt").read_text(), "TRUE;TRUE;OFF;OFF;OFF")
        for target, stripped in (("ascii-chat", True), ("Catch2_fixture", False)):
            commands = subprocess.check_output(
                ["ninja", "-C", str(build), "-t", "commands", target], text=True
            )
            self.assertEqual("-Wl,--gc-sections" in commands, stripped)

    @unittest.skipUnless(shutil.which("cmake"), "Requires CMake")
    def test_windows_ffmpeg_copy_uses_installed_dll_versions(self):
        repository = Path(__file__).resolve().parents[2]
        dll_dir = self.root / "deps" / "ffmpeg-current" / "bin"
        dll_dir.mkdir(parents=True)
        names = {
            "avcodec-62.dll",
            "avformat-62.dll",
            "avutil-60.dll",
            "swresample-6.dll",
            "swscale-9.dll",
        }
        for name in names:
            (dll_dir / name).write_text(name)
        utils_dir = self.root / "cmake" / "utils"
        utils_dir.mkdir(parents=True)
        shutil.copy2(
            repository / "cmake/utils/CopyDLL.cmake", utils_dir / "CopyDLL.cmake"
        )
        shutil.copy2(
            repository / "cmake/utils/PostBuild.cmake", utils_dir / "PostBuild.cmake"
        )
        project = self.root / "CMakeLists.txt"
        project.write_text(
            "cmake_minimum_required(VERSION 3.30)\nproject(ffmpeg_fixture C)\n"
            "add_executable(fixture main.c)\n"
            "add_library(asciichat-ffmpeg INTERFACE)\n"
            f'target_link_directories(asciichat-ffmpeg INTERFACE "{(dll_dir.parent / "lib").as_posix()}")\n'
            "set(WIN32 TRUE)\nunset(ENV{VCPKG_ROOT})\n"
            f'set(DEPENDENCY_CACHE_DIR "{(self.root / "deps").as_posix()}")\n'
            'include("${CMAKE_SOURCE_DIR}/cmake/utils/CopyDLL.cmake")\n'
            'include("${CMAKE_SOURCE_DIR}/cmake/utils/PostBuild.cmake")\n'
            "function(stage_dlls_for_target)\n"
            '  cmake_parse_arguments(ARG "" "TARGET;SOURCE_DIR;COMMENT" "NAMES" ${ARGN})\n'
            "  foreach(name IN LISTS ARG_NAMES)\n"
            f'    file(COPY "${{ARG_SOURCE_DIR}}/${{name}}" DESTINATION "{(self.root / "staged").as_posix()}")\n'
            "  endforeach()\nendfunction()\ncopy_windows_dlls(fixture)\n"
        )
        (self.root / "main.c").write_text("int main(void) { return 0; }\n")
        build = self.root / "build"
        subprocess.run(
            ["cmake", "-S", str(self.root), "-B", str(build), "-G", "Ninja"],
            check=True,
            capture_output=True,
        )
        self.assertEqual(
            {item.name for item in (self.root / "staged").iterdir()}, names
        )
        for name in names:
            self.assertEqual((self.root / "staged" / name).read_text(), name)

    @unittest.skipUnless(
        shutil.which("clang") and shutil.which("cmake") and shutil.which("ninja"),
        "Requires CMake, Ninja and Clang",
    )
    def test_fresh_configuration_retains_test_flags_when_cached_compiler_changes(self):
        (self.root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.24)\nproject(fixture C)\n"
            'option(BUILD_TESTS "Build tests" OFF)\n'
            'file(WRITE "${CMAKE_BINARY_DIR}/settings.txt" "${BUILD_TESTS};${CMAKE_BUILD_TYPE}")\n'
        )
        build = self.root / "build"
        clang = shutil.which("clang")
        cached_compiler = self.root / Path(clang).name
        cached_compiler.symlink_to(clang)
        subprocess.run(
            [
                "cmake",
                "-S",
                str(self.root),
                "-B",
                str(build),
                "-G",
                "Ninja",
                f"-DCMAKE_C_COMPILER={cached_compiler}",
                "-DCMAKE_BUILD_TYPE=Release",
                "-DBUILD_TESTS=OFF",
            ],
            check=True,
        )
        preserved = build / "preserved-build-output"
        preserved.write_text("keep")
        subprocess.run(
            [
                "cmake",
                "--fresh",
                "-S",
                str(self.root),
                "-B",
                str(build),
                "-G",
                "Ninja",
                f"-DCMAKE_C_COMPILER={clang}",
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DBUILD_TESTS=ON",
            ],
            check=True,
        )
        self.assertEqual((build / "settings.txt").read_text(), "ON;Debug")
        self.assertEqual(preserved.read_text(), "keep")

    @unittest.skipUnless(
        shutil.which("clang")
        and shutil.which("cmake")
        and shutil.which("ninja")
        and shutil.which("pkg-config")
        and sys.platform != "win32",
        "Requires CMake, Ninja, Clang and OpenSSL development files",
    )
    def test_missing_cached_openssl_paths_are_rediscovered_and_link(self):
        module = Path(__file__).resolve().parents[2] / "cmake/deps/OpenSSL.cmake"
        (self.root / "main.c").write_text(
            "#include <openssl/crypto.h>\nint main(void) { return OpenSSL_version_num() == 0; }\n"
        )
        (self.root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.20)\nproject(fixture C)\n"
            f'include("{module.as_posix()}")\n'
            "find_package(OpenSSL REQUIRED COMPONENTS SSL Crypto)\n"
            "add_executable(fixture main.c)\n"
            "target_link_libraries(fixture OpenSSL::SSL OpenSSL::Crypto)\n"
        )
        build = self.root / "build"
        (self.root / "missing/include").mkdir(parents=True)
        subprocess.run(
            [
                "cmake",
                "-S",
                str(self.root),
                "-B",
                str(build),
                "-G",
                "Ninja",
                f"-DCMAKE_C_COMPILER={shutil.which('clang')}",
                f"-DOPENSSL_ROOT_DIR={self.root / 'missing'}",
                f"-DOPENSSL_INCLUDE_DIR={self.root / 'missing/include'}",
                f"-DOPENSSL_CRYPTO_LIBRARY={self.root / 'missing/libcrypto.so'}",
                f"-DOPENSSL_SSL_LIBRARY={self.root / 'missing/libssl.so'}",
            ],
            check=True,
        )
        subprocess.run(["cmake", "--build", str(build)], check=True)
        subprocess.run([str(build / "fixture")], check=True)

    @unittest.skipUnless(
        shutil.which("clang")
        and shutil.which("cmake")
        and shutil.which("ninja")
        and importlib.util.find_spec("gcovr"),
        "Requires CMake, Ninja, Clang and gcovr",
    )
    def test_release_path_mapping_preserves_coverage_source_lookup(self):
        module = (
            Path(__file__).resolve().parents[2] / "cmake/compilers/SourcePaths.cmake"
        )
        source = self.root / "lib/main.c"
        source.parent.mkdir()
        source.write_text(
            "#include <stdio.h>\nint main(void) { puts(__FILE__); return 0; }\n"
        )
        (self.root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.20)\nproject(fixture C)\n"
            f'include("{module.as_posix()}")\nconfigure_source_path_flags()\n'
            "add_executable(fixture lib/main.c)\n"
            "if(ASCIICHAT_ENABLE_COVERAGE)\n"
            "target_compile_options(fixture PRIVATE --coverage)\n"
            "target_link_options(fixture PRIVATE --coverage)\nendif()\n"
        )
        for enabled in ("OFF", "ON"):
            build = self.root / "build" / enabled
            subprocess.run(
                [
                    "cmake",
                    "-S",
                    str(self.root),
                    "-B",
                    str(build),
                    "-G",
                    "Ninja",
                    f"-DCMAKE_C_COMPILER={shutil.which('clang')}",
                    "-DCMAKE_BUILD_TYPE=Release",
                    f"-DASCIICHAT_ENABLE_COVERAGE={enabled}",
                ],
                check=True,
            )
            subprocess.run(["cmake", "--build", str(build)], check=True)
            output = subprocess.check_output(
                [str(build / "fixture")], text=True
            ).strip()
            if enabled == "OFF":
                self.assertEqual(output.replace("\\", "/"), "lib/main.c")
            else:
                self.assertEqual(
                    output.replace("\\", "/"), str(source).replace("\\", "/")
                )
                coverage_report.generate(self.root, build, self.report)
                entry = ET.parse(self.report).find('.//class[@filename="lib/main.c"]')
                self.assertIsNotNone(entry)
                self.assertGreater(int(entry.find("lines/line").get("hits")), 0)

    @unittest.skipUnless(
        shutil.which("clang") and importlib.util.find_spec("gcovr"),
        "Requires Clang and gcovr",
    )
    def test_real_counters_merge_without_losing_same_basename_sources(self):
        build = self.root / "build"
        build.mkdir()
        clang = shutil.which("clang")
        (build / "CMakeCache.txt").write_text(f"CMAKE_C_COMPILER:FILEPATH={clang}\n")
        objects = []
        for name in ("one", "two"):
            source = self.root / "lib" / name / "same.c"
            source.parent.mkdir(parents=True)
            source.write_text(f"int {name}(void) {{ return 1; }}\n")
            obj = build / f"{name}.o"
            subprocess.run(
                [clang, "--coverage", "-c", str(source), "-o", str(obj)], check=True
            )
            objects.append(str(obj))
        main = self.root / "lib" / "main.c"
        main.write_text(
            "int one(void); int two(void); int main(void) { return one() + two() == 2 ? 0 : 1; }\n"
        )
        executable = build / "coverage-fixture"
        subprocess.run(
            [clang, "--coverage", str(main), *objects, "-o", str(executable)],
            check=True,
        )
        subprocess.run([str(executable)], check=True)
        coverage_report.generate(self.root, build, self.report)
        entries = {
            item.get("filename"): item
            for item in ET.parse(self.report).findall(".//class")
        }
        for name in ("one", "two"):
            entry = entries[f"lib/{name}/same.c"]
            self.assertGreater(int(entry.find("lines/line").get("hits")), 0)


if __name__ == "__main__":
    unittest.main()
