"""Verify WebSocket dependency probes reject unavailable platform APIs."""

from pathlib import Path
import subprocess
import sys

import pytest

pytestmark = pytest.mark.unit


def test_websocket_dependency_probes(tmp_path, c_compiler):
    if sys.platform == "win32":
        pytest.skip("POSIX WebSocket dependency probe")
    root = Path(__file__).resolve().parents[4]
    fixture = tmp_path
    vendor = fixture / "vendor"
    # The dependency module applies its normal source patches to the fixture.
    for relative in (
        "lib/CMakeLists.txt",
        "lib/tls/CMakeLists.txt",
        "lib/tls/openssl/lws-genec.c",
        "lib/tls/openssl/lws-genrsa.c",
        "include/libwebsockets/lws-genhash.h",
    ):
        path = vendor / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("", encoding="utf-8")
    (vendor / "empty.c").write_text(
        "void websocket_probe_fixture(void) {}\n", encoding="utf-8"
    )
    (vendor / "CMakeLists.txt").write_text(
        """
include(CheckFunctionExists)
check_function_exists(malloc LWS_HAVE_MALLOC)
check_function_exists(asciichat_missing_platform_api LWS_HAVE_MISSING)
if(NOT LWS_HAVE_MALLOC OR LWS_HAVE_MISSING)
    message(FATAL_ERROR "Platform function probes did not verify symbol availability")
endif()
add_library(websockets STATIC empty.c)
""",
        encoding="utf-8",
    )
    (fixture / "CMakeLists.txt").write_text(
        f"""
cmake_minimum_required(VERSION 3.20)
project(websocket_probes C)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(BUILD_SHARED_LIBS OFF)
set(ASCIICHAT_BUILD_DEPS_FROM_SOURCE ON)
set(DEPENDENCY_CACHE_ROOT "${{CMAKE_CURRENT_BINARY_DIR}}/deps")
include("{root.as_posix()}/deps/cmake-utils/DependencyCache.cmake")
set(FETCHCONTENT_SOURCE_DIR_LIBWEBSOCKETS "${{CMAKE_CURRENT_SOURCE_DIR}}/vendor")
include("{root.as_posix()}/cmake/deps/Libwebsockets.cmake")
""",
        encoding="utf-8",
    )
    subprocess.run(
        [
            "cmake",
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Debug",
            "-S",
            str(fixture),
            "-B",
            str(fixture / "build"),
            f"-DCMAKE_C_COMPILER={c_compiler}",
        ],
        check=True,
    )
