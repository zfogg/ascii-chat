"""Check the native launcher policy with both cache programs installed."""

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]


@unittest.skipUnless(
    all(
        shutil.which(tool)
        for tool in ("cmake", "ninja", "clang", "clang++", "sccache", "ccache")
    ),
    "Requires CMake, Ninja, Clang and both compiler caches",
)
class LauncherTest(unittest.TestCase):
    def test_shared_launcher(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory)
            (
                source / "CMakeLists.txt"
            ).write_text(f"""cmake_minimum_required(VERSION 3.30)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
project(probe C CXX)
if(LEGACY)
  find_program(ASCIICHAT_CCACHE_EXECUTABLE ccache REQUIRED)
  set(CMAKE_C_COMPILER_LAUNCHER "${{ASCIICHAT_CCACHE_EXECUTABLE}}" CACHE STRING "C compiler launcher")
  set(CMAKE_CXX_COMPILER_LAUNCHER "${{ASCIICHAT_CCACHE_EXECUTABLE}}" CACHE FILEPATH "C++ compiler cache launcher")
endif()
include("{ROOT.as_posix()}/cmake/compilers/CacheLauncher.cmake")
foreach(lang C CXX)
  file(WRITE "${{CMAKE_BINARY_DIR}}/${{lang}}.txt" "${{CMAKE_${{lang}}_COMPILER_LAUNCHER}}")
endforeach()
add_library(probe OBJECT probe.c probe.cpp)
""")
            for ext in ("c", "cpp"):
                (source / f"probe.{ext}").write_text(
                    "int cache_probe(void) { return 42; }\n"
                )
            for name, option in (
                ("fresh", ""),
                ("legacy", "-DLEGACY=ON"),
                ("explicit", "-DCMAKE_C_COMPILER_LAUNCHER=ccache"),
                ("off", "-DUSE_CACHE_LAUNCHER=OFF"),
            ):
                build = source / name
                args = [
                    "cmake",
                    "-S",
                    str(source),
                    "-B",
                    str(build),
                    "-G",
                    "Ninja",
                    "-DCMAKE_C_COMPILER=clang",
                    "-DCMAKE_CXX_COMPILER=clang++",
                    "-DCMAKE_BUILD_TYPE=Release",
                ]
                if option:
                    args.append(option)
                # Exercise module selection, even when CI exports its own launcher.
                env = os.environ.copy()
                for lang in ("C", "CXX"):
                    env.pop(f"CMAKE_{lang}_COMPILER_LAUNCHER", None)
                subprocess.run(args, check=True, env=env)
                for lang in ("C", "CXX"):
                    launcher = (build / f"{lang}.txt").read_text()
                    if name == "off":
                        self.assertEqual(launcher, "")
                    elif name == "explicit" and lang == "C":
                        self.assertEqual(launcher, "ccache")
                    else:
                        self.assertRegex(launcher, r"[/\\]sccache(?:\.exe)?$")
                        self.assertNotIn("SCCACHE_BASEDIRS=", launcher)
                        parts = launcher.split(";")
                        cmake_invocations = sum(
                            1
                            for part in parts
                            if Path(part).name.lower() in ("cmake", "cmake.exe")
                        )
                        self.assertLessEqual(cmake_invocations, 1)
                if name in ("fresh", "legacy"):
                    subprocess.run(["cmake", "--build", str(build), "-v"], check=True)
