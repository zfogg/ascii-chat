"""Exercise QUIC ExternalProject stamps independently of the dependency cache."""

from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[4]
pytestmark = pytest.mark.unit


@pytest.mark.skipif(not shutil.which("ninja"), reason="requires Ninja")
@pytest.mark.parametrize("generator", ["Ninja", "Ninja Multi-Config"])
def test_quic_parent_only_restore(tmp_path, generator):
    source = tmp_path / "source"
    build = tmp_path / "build"
    deps = tmp_path / "dependencies"
    (source / "cmake/utils").mkdir(parents=True)
    (source / "cmake/deps").mkdir()
    (source / "cmake/toolchains").mkdir()
    (source / "cmake/deps/QuicExternalSetup.cmake").touch()
    (source / "cmake/toolchains/MuslFlags.cmake").write_text(
        f'include("{ROOT.as_posix()}/cmake/toolchains/MuslFlags.cmake")\n'
    )
    (source / "cmake/utils/CachedSource.cmake").write_text(
        "function(asciichat_cached_source_copy out path name)\n"
        '  set(${out} "${path}" PARENT_SCOPE)\n'
        "endfunction()\n"
    )
    (source / "CMakeLists.txt").write_text(
        f"""cmake_minimum_required(VERSION 3.30)
project(parent NONE)
include("{ROOT.as_posix()}/cmake/deps/Quic.cmake")
function(asciichat_check_quic_tls)
endfunction()
asciichat_configure_quic()
"""
    )
    targets = {"ngtcp2": "ngtcp2_crypto_ossl_static", "nghttp3": "nghttp3_static"}
    for name, target in targets.items():
        child = source / "deps/ascii-chat-deps" / name
        child.mkdir(parents=True)
        (child / "CMakeLists.txt").write_text(
            f"""cmake_minimum_required(VERSION 3.30)
project({name} NONE)
file(APPEND "${{CMAKE_CURRENT_SOURCE_DIR}}/configured" "x")
add_custom_target({target})
"""
        )

    def configure_and_build():
        subprocess.run(
            [
                "cmake",
                "-G",
                generator,
                "-S",
                str(source),
                "-B",
                str(build),
                f"-DDEPENDENCY_CACHE_BUILD_DIR={deps.as_posix()}",
            ],
            check=True,
        )
        subprocess.run(
            [
                "cmake",
                "--build",
                str(build),
                "--target",
                *(f"{name}-build" for name in targets),
            ],
            check=True,
        )

    configure_and_build()
    # Keep all parent stamps, but simulate a miss for the separate dependency cache.
    deps.rename(tmp_path / "old-dependencies")
    configure_and_build()
    configure_and_build()
    for name in targets:
        assert list((deps / name).rglob("CMakeCache.txt"))
        assert (
            source / "deps/ascii-chat-deps" / name / "configured"
        ).read_text() == "xx"
