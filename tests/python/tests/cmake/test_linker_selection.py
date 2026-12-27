"""Verify unified linker selection, sccache ThinLTO non-hijacking, and Ninja verification."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
VERIFY_SCRIPT = ROOT / "scripts" / "verify-linker-ninja.py"


@unittest.skipUnless(
    all(shutil.which(tool) for tool in ("cmake", "ninja", "clang", "clang++")),
    "Requires CMake, Ninja, and Clang",
)
class LinkerSelectionTest(unittest.TestCase):
    def _configure_probe(
        self,
        tmp: Path,
        name: str,
        extra_args: list[str] | None = None,
        build_type: str = "Debug",
    ) -> tuple[Path, str]:
        src = tmp / "src"
        src.mkdir(exist_ok=True)
        (src / "main.c").write_text(
            '#include <stdio.h>\nint main(void){ puts("ok"); return 0; }\n'
        )
        (src / "lib.c").write_text("int helper_fn(void){ return 7; }\n")
        (src / "CMakeLists.txt").write_text(
            f"""cmake_minimum_required(VERSION 3.30)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
include("{ROOT.as_posix()}/cmake/compilers/Linker.cmake")
asciichat_configure_linker_order()
include("{ROOT.as_posix()}/deps/cmake-utils/build_system/Multiple.cmake")
cmake_utils_select_build_system()
asciichat_select_linker()
project(linker_probe C CXX)
include("{ROOT.as_posix()}/cmake/compilers/CacheLauncher.cmake")
add_library(probe_lib SHARED lib.c)
add_executable(probe_exe main.c)
target_link_libraries(probe_exe PRIVATE probe_lib)
asciichat_resolve_effective_linker()
file(WRITE "${{CMAKE_BINARY_DIR}}/effective.txt"
  "TYPE=${{ASCIICHAT_LINKER_TYPE}}\\n"
  "NAME=${{ASCIICHAT_LINKER_NAME}}\\n"
  "EXE=${{ASCIICHAT_LINKER_EXECUTABLE}}\\n"
  "FLAG=${{ASCIICHAT_LINKER_FLAG}}\\n"
  "VER=${{ASCIICHAT_LINKER_VERSION}}\\n"
  "IPO=${{ASCIICHAT_IPO_DISPLAY}}\\n")
"""
        )
        build_dir = tmp / name
        cmd = [
            "cmake",
            "-S",
            str(src),
            "-B",
            str(build_dir),
            "-G",
            "Ninja",
            "-DCMAKE_C_COMPILER=clang",
            "-DCMAKE_CXX_COMPILER=clang++",
            f"-DCMAKE_BUILD_TYPE={build_type}",
        ]
        if extra_args:
            cmd.extend(extra_args)
        env = os.environ.copy()
        for var in ("CC", "CXX", "CFLAGS", "CXXFLAGS", "LDFLAGS"):
            env.pop(var, None)
        proc = subprocess.run(cmd, check=True, capture_output=True, text=True, env=env)
        return build_dir, proc.stdout

    def _parse_effective(self, build_dir: Path) -> dict[str, str]:
        result: dict[str, str] = {}
        for line in (build_dir / "effective.txt").read_text().splitlines():
            if "=" in line:
                k, v = line.split("=", 1)
                result[k] = v
        return result

    @unittest.skipUnless(sys.platform == "linux", "Linux ELF linker test")
    def test_linux_prefers_wild_then_mold_and_does_not_hijack_debug(self):
        has_wild = bool(shutil.which("ld.wild") or shutil.which("wild"))
        has_mold = bool(shutil.which("ld.mold") or shutil.which("mold"))
        if not has_wild and not has_mold:
            self.skipTest("Neither wild nor mold installed")
        expected = "WILD" if has_wild else "MOLD"

        with tempfile.TemporaryDirectory() as td:
            tmp = Path(td)
            build_dir, _ = self._configure_probe(
                tmp, "default_debug", build_type="Debug"
            )
            eff = self._parse_effective(build_dir)
            self.assertEqual(eff["TYPE"], expected)
            self.assertTrue(eff["EXE"], f"Expected non-empty linker path, got {eff}")
            self.assertEqual(eff["IPO"], "Disabled")

            verify = subprocess.run(
                [
                    sys.executable,
                    str(VERIFY_SCRIPT),
                    str(build_dir),
                    "--expect",
                    expected,
                ],
                capture_output=True,
                text=True,
            )
            self.assertEqual(verify.returncode, 0, verify.stdout + verify.stderr)
            subprocess.run(["cmake", "--build", str(build_dir)], check=True)

    @unittest.skipUnless(
        sys.platform == "linux" and (shutil.which("ld.mold") or shutil.which("mold")),
        "Requires mold on Linux",
    )
    def test_explicit_mold_and_lld_overrides(self):
        with tempfile.TemporaryDirectory() as td:
            tmp = Path(td)
            for name, linker_opt, expect in (
                ("explicit_mold", "-DCMAKE_UTILS_LINKER=MOLD", "MOLD"),
                ("explicit_lld", "-DCMAKE_UTILS_LINKER=LLVM", "LLD"),
            ):
                if expect == "LLD" and not shutil.which("ld.lld"):
                    continue
                build_dir, _ = self._configure_probe(tmp, name, extra_args=[linker_opt])
                eff = self._parse_effective(build_dir)
                self.assertEqual(eff["TYPE"], expect)
                verify = subprocess.run(
                    [
                        sys.executable,
                        str(VERIFY_SCRIPT),
                        str(build_dir),
                        "--expect",
                        expect,
                    ],
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(verify.returncode, 0, verify.stdout + verify.stderr)

    @unittest.skipUnless(
        sys.platform == "linux"
        and Path("/usr/lib/musl/lib/libc.a").is_file()
        and shutil.which("llvm-readelf")
        and (shutil.which("ld.wild") or shutil.which("wild"))
        and (shutil.which("ld.mold") or shutil.which("mold")),
        "Requires Linux musl, llvm-readelf, wild, and mold",
    )
    def test_musl_toolchain_wild_and_mold_static_pie(self):
        with tempfile.TemporaryDirectory() as td:
            tmp = Path(td)
            src = tmp / "src"
            src.mkdir()
            (src / "main.c").write_text(
                '#include <stdio.h>\nint main(void){ puts("musl-ok"); return 0; }\n'
            )
            (src / "CMakeLists.txt").write_text(
                f"""cmake_minimum_required(VERSION 3.30)
project(musl_linker_probe C)
include("{ROOT.as_posix()}/cmake/compilers/Linker.cmake")
add_executable(musl_probe main.c)
target_compile_options(musl_probe PRIVATE -fPIE)
target_link_options(musl_probe PRIVATE "LINKER:-z,relro" "LINKER:-z,now" "LINKER:--gc-sections")
if(CMAKE_LINKER_TYPE STREQUAL "WILD")
  target_link_options(musl_probe PRIVATE "LINKER:--build-id=sha1")
endif()
execute_process(
  COMMAND "${{CMAKE_C_COMPILER}}" "--target=${{MUSL_TARGET}}" -rtlib=compiler-rt -print-libgcc-file-name
  OUTPUT_VARIABLE _rt OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
target_link_libraries(musl_probe PRIVATE "${{_rt}}")
asciichat_resolve_effective_linker()
file(WRITE "${{CMAKE_BINARY_DIR}}/effective.txt"
  "TYPE=${{ASCIICHAT_LINKER_TYPE}}\\nNAME=${{ASCIICHAT_LINKER_NAME}}\\nEXE=${{ASCIICHAT_LINKER_EXECUTABLE}}\\n")
"""
            )
            env = os.environ.copy()
            for var in ("CC", "CXX", "CFLAGS", "CXXFLAGS", "LDFLAGS"):
                env.pop(var, None)
            cache_src = tmp / "cache_src"
            cache_bld = tmp / "cache_bld"
            cache_src.mkdir()
            cache_bld.mkdir()

            for name, expect, extra in (
                ("musl_wild", "WILD", []),
                ("musl_mold", "MOLD", ["-DCMAKE_UTILS_LINKER=MOLD"]),
            ):
                bdir = tmp / name
                cmd = [
                    "cmake",
                    "-S",
                    str(src),
                    "-B",
                    str(bdir),
                    "-G",
                    "Ninja",
                    "-DUSE_MUSL=ON",
                    f"-DDEPENDENCY_CACHE_ROOT={tmp.as_posix()}",
                    f"-DDEPENDENCY_CACHE_SRC_DIR={cache_src.as_posix()}",
                    f"-DDEPENDENCY_CACHE_BUILD_DIR={cache_bld.as_posix()}",
                    f"-DCMAKE_TOOLCHAIN_FILE={(ROOT / 'cmake/toolchains/Musl.cmake').as_posix()}",
                    "-DCMAKE_BUILD_TYPE=Release",
                ] + extra
                subprocess.run(cmd, check=True, capture_output=True, text=True, env=env)
                eff = self._parse_effective(bdir)
                self.assertEqual(eff["TYPE"], expect, eff)

                verify = subprocess.run(
                    [sys.executable, str(VERIFY_SCRIPT), str(bdir), "--expect", expect],
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(verify.returncode, 0, verify.stdout + verify.stderr)

                subprocess.run(["cmake", "--build", str(bdir)], check=True, env=env)
                exe = bdir / "musl_probe"
                run = subprocess.run(
                    [str(exe)], check=True, capture_output=True, text=True
                )
                self.assertEqual(run.stdout.strip(), "musl-ok")

                for mode in ("hardening", "static"):
                    val = subprocess.run(
                        [
                            "cmake",
                            f"-DMODE={mode}",
                            f"-DBINARY={exe}",
                            f"-DLLVM_READELF={shutil.which('llvm-readelf')}",
                            "-P",
                            str(ROOT / "cmake/utils/ValidateBinary.cmake"),
                        ],
                        capture_output=True,
                        text=True,
                    )
                    self.assertEqual(val.returncode, 0, val.stdout + val.stderr)

    def test_verify_script_catches_hijack_duplicates_and_debug_lto(self):
        with tempfile.TemporaryDirectory() as td:
            b = Path(td)
            (b / "CMakeCache.txt").write_text(
                "CMAKE_BUILD_TYPE:STRING=Debug\nCMAKE_LINKER_TYPE:STRING=WILD\n"
            )
            # Hijacked to -fuse-ld=lld + duplicate flag + -flto in Debug
            (b / "build.ninja").write_text(
                "build bin/app: C_EXECUTABLE_LINKER main.o\n"
                "  FLAGS = -flto=thin\n"
                "  LINK_FLAGS = -fuse-ld=lld -Xlinker --allow-multiple-definition -fuse-ld=lld\n"
            )
            proc = subprocess.run(
                [sys.executable, str(VERIFY_SCRIPT), str(b), "--expect", "WILD"],
                capture_output=True,
                text=True,
            )
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn("wrong linker", proc.stderr)
            self.assertIn("duplicate linker flags", proc.stderr)
            self.assertIn("unintended -flto", proc.stderr)
