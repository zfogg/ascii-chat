#!/usr/bin/env python3
"""Prune a CMake .deps-cache directory down to minimal reusable build artifacts.

Keeps compiled libraries (.a/.lib/.so/.dylib/.dll), headers, pkg-config/.cmake
metadata, host tool binaries, and cache stamps while discarding build trees,
object files, Cargo intermediates, downloaded archives, test suites, docs, and
redundant vcpkg staging directories.

Safe to run before uploading CI caches (with --keep-latest-only) or locally
with --dry-run to inspect reclaimable space.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import sys
from pathlib import Path

HEX16_RE = re.compile(r"^[0-9a-f]{16}$")
HEX20_RE = re.compile(r"^[0-9a-f]{20}$")

HEADER_EXTS = {
    ".h",
    ".hpp",
    ".hh",
    ".hxx",
    ".h++",
    ".inc",
    ".inl",
    ".def",
    ".tcc",
    ".ipp",
    ".modulemap",
}

LIB_EXTS = {".a", ".lib", ".so", ".dylib", ".dll"}

ARCHIVE_AND_MEDIA_EXTS = {
    ".pack",
    ".idx",
    ".tar",
    ".tgz",
    ".gz",
    ".xz",
    ".bz2",
    ".zst",
    ".zip",
    ".apk",
    ".mov",
    ".mp4",
    ".mkv",
    ".avi",
    ".wav",
    ".flac",
    ".mp3",
    ".png",
    ".jpg",
    ".jpeg",
    ".gif",
    ".bmp",
    ".svg",
    ".ico",
    ".pdf",
    ".html",
    ".htm",
    ".ps",
    ".eps",
    ".dvi",
    ".pdb",
    ".ilk",
    ".idb",
    ".tlog",
    ".o",
    ".obj",
    ".lo",
    ".la",
    ".d",
    ".1",
    ".3",
    ".5",
    ".7",
}

SRC_IMPL_EXTS = {
    ".c",
    ".cc",
    ".cpp",
    ".cxx",
    ".c++",
    ".m",
    ".mm",
    ".s",
    ".asm",
    ".nasm",
    ".yasm",
    ".rs",
    ".go",
    ".py",
    ".pl",
    ".pm",
    ".rb",
    ".java",
    ".js",
    ".ts",
    ".txt",
    ".md",
    ".rst",
    ".rst.in",
    ".json",
    ".xml",
    ".yml",
    ".yaml",
    ".toml",
    ".in",
    ".am",
    ".ac",
    ".m4",
    ".sh",
    ".bat",
    ".ps1",
    ".po",
    ".pot",
    ".gmo",
    ".res",
}

PRUNE_SRC_DIR_NAMES = {
    ".git",
    "test",
    "tests",
    "testing",
    "testdata",
    "doc",
    "docs",
    "documentation",
    "example",
    "examples",
    "sample",
    "samples",
    "bench",
    "benchmark",
    "benchmarks",
    "fuzz",
    "fuzzer",
    "fuzzers",
    "demos",
    "man",
    "website",
}


class Pruner:
    def __init__(self, dry_run: bool, verbose: bool) -> None:
        self.dry_run = dry_run
        self.verbose = verbose
        self.reclaimed_bytes = 0
        self.removed_files = 0
        self.removed_dirs = 0

    def _size_of(self, path: Path) -> tuple[int, int]:
        if path.is_symlink() or path.is_file():
            try:
                return path.lstat().st_size, 1
            except OSError:
                return 0, 0
        total = 0
        count = 0
        for root, dirs, files in os.walk(path, followlinks=False):
            for name in files:
                p = os.path.join(root, name)
                try:
                    total += os.lstat(p).st_size
                    count += 1
                except OSError:
                    pass
            for name in dirs:
                p = os.path.join(root, name)
                if os.path.islink(p):
                    try:
                        total += os.lstat(p).st_size
                        count += 1
                    except OSError:
                        pass
        return total, count

    def remove_path(self, path: Path, reason: str) -> None:
        if not path.exists() and not path.is_symlink():
            return
        size, files = self._size_of(path)
        self.reclaimed_bytes += size
        self.removed_files += files
        is_dir = path.is_dir() and not path.is_symlink()
        if is_dir:
            self.removed_dirs += 1
        if self.verbose:
            mb = size / (1024 * 1024)
            if mb >= 0.5:
                print(f"  prune ({reason}): {mb:7.1f} MB  {path}")
        if self.dry_run:
            return
        if is_dir:
            shutil.rmtree(path, ignore_errors=True)
        else:
            try:
                path.unlink()
            except OSError:
                pass


def is_library_file(path: Path) -> bool:
    name = path.name.lower()
    if path.suffix.lower() in LIB_EXTS:
        return True
    # Versioned shared libraries: libfoo.so.1.2.3 or libfoo.1.dylib
    if ".so." in name or name.endswith(".dll.a"):
        return True
    return False


def is_header_file(path: Path) -> bool:
    return path.suffix.lower() in HEADER_EXTS


def dir_size(path: Path) -> int:
    total = 0
    for root, _, files in os.walk(path, followlinks=False):
        for fn in files:
            try:
                total += os.lstat(os.path.join(root, fn)).st_size
            except OSError:
                pass
    return total


def prune_vcpkg_root(vcpkg_root: Path, pruner: Pruner) -> None:
    """Keep only headers, libs, DLLs, pkgconfig, and tiny .cmake config files."""
    internal = vcpkg_root / "vcpkg"
    for transient in ("blds", "pkgs", "downloads", "compiler-file-hash-cache.json"):
        pruner.remove_path(internal / transient, "vcpkg-transient")

    for child in sorted(vcpkg_root.iterdir()):
        if not child.is_dir() or child.name == "vcpkg":
            continue
        # Triplet directory (e.g. x64-windows-static, x64-windows, arm64-windows-static)
        pruner.remove_path(child / "tools", "vcpkg-tools")
        for sub in ("bin", "debug/bin"):
            bin_dir = child / sub
            if not bin_dir.is_dir():
                continue
            for item in sorted(bin_dir.iterdir()):
                if item.is_dir():
                    continue
                if item.suffix.lower() != ".dll":
                    pruner.remove_path(item, "vcpkg-bin-nondll")

        for root, dirs, files in os.walk(child, followlinks=False):
            root_path = Path(root)
            for fn in files:
                p = root_path / fn
                if p.suffix.lower() in {".pdb", ".ilk", ".exp"}:
                    pruner.remove_path(p, "vcpkg-pdb")

        share_dir = child / "share"
        if share_dir.is_dir():
            for doc_dir in ("doc", "man", "ffmpeg", "icu"):
                pruner.remove_path(share_dir / doc_dir, "vcpkg-share-docs")
            for root, dirs, files in os.walk(share_dir, followlinks=False):
                root_path = Path(root)
                for fn in files:
                    p = root_path / fn
                    if p.suffix.lower() != ".cmake":
                        pruner.remove_path(p, "vcpkg-share-noncmake")


def has_ready_stamp(install_dir: Path) -> bool:
    if not install_dir.is_dir():
        return False
    return any(install_dir.glob(".ready-*"))


def has_lib_files(directory: Path) -> bool:
    if not directory.is_dir():
        return False
    for root, _, files in os.walk(directory, followlinks=False):
        for fn in files:
            if is_library_file(Path(fn)):
                return True
    return False


def prune_cached_child_build(build_dir: Path, pruner: Pruner) -> None:
    """Keep compiled libraries, headers, CMake artifact manifests, and ready stamp."""
    if not (build_dir / ".cached-artifacts-ready").exists():
        return

    for top_prune in ("CMakeFiles", "Testing", "_deps"):
        pruner.remove_path(build_dir / top_prune, "child-cmake-meta")

    for meta_file in (
        "build.ninja",
        ".ninja_deps",
        ".ninja_log",
        "Makefile",
        "CMakeCache.txt",
        "cmake_install.cmake",
        "CTestTestfile.cmake",
        "compile_commands.json",
    ):
        pruner.remove_path(build_dir / meta_file, "child-build-meta")

    keep_names = {
        ".cached-artifacts-ready",
        "abseil-archives.cmake",
        "catch2-artifacts.cmake",
    }

    for root, dirs, files in os.walk(build_dir, topdown=True, followlinks=False):
        root_path = Path(root)
        # Keep top-level lib/, bin/, interface/, include/ mostly intact (still drop .pdb/.o)
        for d in list(dirs):
            if d in {"CMakeFiles", "Testing", "tests", "examples"}:
                pruner.remove_path(root_path / d, "child-subdir")
                dirs.remove(d)
        for fn in files:
            p = root_path / fn
            if fn in keep_names or fn.endswith(".stamp"):
                continue
            if is_library_file(p) or is_header_file(p) or p.suffix.lower() == ".pc":
                continue
            # Keep DLLs/libs/headers anywhere; drop objects, pdbs, build scripts, sources
            if (
                p.suffix.lower() in ARCHIVE_AND_MEDIA_EXTS
                or p.suffix.lower() in SRC_IMPL_EXTS
            ):
                pruner.remove_path(p, "child-intermediate")
            elif fn in {
                "Makefile",
                "cmake_install.cmake",
                "CTestTestfile.cmake",
                "CMakeCache.txt",
                "build.ninja",
            }:
                pruner.remove_path(p, "child-intermediate")


def prune_quic_build(quic_dir: Path, pruner: Pruner) -> None:
    """Prune ngtcp2/nghttp3 build dirs when compiled libs + version.h exist."""
    for version_h in list(quic_dir.rglob("lib/includes/*/version.h")):
        # version_h is <build>/lib/includes/<pkg>/version.h
        build_dir = version_h.parents[3]
        if not has_lib_files(build_dir / "lib"):
            continue
        for top_prune in ("CMakeFiles", "Testing", "tests", "examples", "doc"):
            pruner.remove_path(build_dir / top_prune, "quic-intermediate")
        for meta_file in (
            "build.ninja",
            ".ninja_deps",
            ".ninja_log",
            "Makefile",
            "CMakeCache.txt",
            "cmake_install.cmake",
            "CTestTestfile.cmake",
        ):
            pruner.remove_path(build_dir / meta_file, "quic-meta")
        for root, dirs, files in os.walk(build_dir, topdown=True, followlinks=False):
            root_path = Path(root)
            for d in list(dirs):
                if d == "CMakeFiles":
                    pruner.remove_path(root_path / d, "quic-cmakefiles")
                    dirs.remove(d)
            for fn in files:
                p = root_path / fn
                if p.suffix.lower() in {".o", ".obj", ".d", ".pdb", ".ilk", ".idb"}:
                    pruner.remove_path(p, "quic-obj")


def prune_platform_build_dir(
    platform_dir: Path, pruner: Pruner, keep_latest_only: bool
) -> set[str]:
    """Prune one .deps-cache/<Config>/build/<platform> directory.

    Returns the set of dependency names that have verified compiled artifacts.
    """
    ready_deps: set[str] = set()

    # FetchContent subbuild scratch dir
    pruner.remove_path(platform_dir / "fetchcontent", "fetchcontent-scratch")

    # Raplace Cargo target dir (raplace binary is cached separately via setup-raplace)
    pruner.remove_path(platform_dir / "raplace", "raplace-cargo-target")

    for dep_dir in sorted(platform_dir.iterdir()):
        if not dep_dir.is_dir():
            continue
        dep_name = dep_dir.name

        # Special-case ICU
        if dep_name == "icu":
            installed_lib = dep_dir / "installed" / "lib"
            if has_lib_files(installed_lib):
                ready_deps.add("icu")
                pruner.remove_path(dep_dir / "host-build", "icu-host-build")
                pruner.remove_path(dep_dir / "host", "icu-host-src")
                pruner.remove_path(dep_dir / "installed" / "sbin", "icu-sbin")
                pruner.remove_path(dep_dir / "installed" / "share", "icu-share")
                icu_bin = dep_dir / "installed" / "bin"
                if icu_bin.is_dir():
                    for item in sorted(icu_bin.iterdir()):
                        if item.is_file() and item.suffix.lower() != ".dll":
                            pruner.remove_path(item, "icu-bin-nondll")
                for sub in sorted(dep_dir.iterdir()):
                    if sub.is_dir() and HEX16_RE.match(sub.name):
                        pruner.remove_path(sub / "build", "icu-build")
            continue

        # Special-case OpenSSL
        if dep_name == "openssl":
            install_root = dep_dir / "install"
            if has_lib_files(install_root):
                ready_deps.add("openssl")
                pruner.remove_path(dep_dir / "build", "openssl-build")
                for ver_dir in sorted(install_root.iterdir()):
                    if ver_dir.is_dir():
                        pruner.remove_path(ver_dir / "share", "openssl-share")
                        pruner.remove_path(ver_dir / "ssl", "openssl-ssl-misc")
            continue

        # Special-case BearSSL
        if dep_name == "bearssl":
            for sub in sorted(dep_dir.iterdir()):
                if sub.is_dir() and HEX16_RE.match(sub.name):
                    if (sub / "libbearssl.a").exists() or (
                        sub / "bearssls.lib"
                    ).exists():
                        ready_deps.add("bearssl")
                        pruner.remove_path(sub / "work", "bearssl-work")
            continue

        # Special-case host-tools (recast)
        if dep_name == "host-tools":
            for tool_dir in sorted(dep_dir.iterdir()):
                if not tool_dir.is_dir():
                    continue
                exe_found = any(
                    (tool_dir / cand).is_file()
                    for cand in (
                        tool_dir.name,
                        f"{tool_dir.name}.exe",
                        "bin/" + tool_dir.name,
                        "bin/" + tool_dir.name + ".exe",
                    )
                )
                if exe_found:
                    for top_prune in ("CMakeFiles", "Testing"):
                        pruner.remove_path(tool_dir / top_prune, "host-tool-meta")
                    for root, dirs, files in os.walk(
                        tool_dir, topdown=True, followlinks=False
                    ):
                        root_path = Path(root)
                        for d in list(dirs):
                            if d == "CMakeFiles":
                                pruner.remove_path(
                                    root_path / d, "host-tool-cmakefiles"
                                )
                                dirs.remove(d)
                        for fn in files:
                            p = root_path / fn
                            if p.suffix.lower() in {
                                ".o",
                                ".obj",
                                ".d",
                                ".pdb",
                                ".ilk",
                                ".idb",
                            }:
                                pruner.remove_path(p, "host-tool-obj")
            continue

        # Special-case QUIC (ngtcp2 / nghttp3)
        if dep_name in {"ngtcp2", "nghttp3"}:
            prune_quic_build(dep_dir, pruner)
            if has_lib_files(dep_dir):
                ready_deps.add(dep_name)
            continue

        # General hash-keyed dependency directories (<dep>/<16-hex>/)
        hash_dirs = [
            d for d in dep_dir.iterdir() if d.is_dir() and HEX16_RE.match(d.name)
        ]
        if keep_latest_only and len(hash_dirs) > 1:
            # Keep only the most recently touched identity hash for this dep
            def latest_mtime(d: Path) -> float:
                best = d.stat().st_mtime
                for marker in (
                    d / "build" / ".cached-artifacts-ready",
                    d / "b" / ".cached-artifacts-ready",
                    d / "initial.cmake",
                ):
                    if marker.exists():
                        best = max(best, marker.stat().st_mtime)
                for stamp in (
                    (d / "install").glob(".ready-*") if (d / "install").is_dir() else []
                ):
                    best = max(best, stamp.stat().st_mtime)
                return best

            hash_dirs.sort(key=latest_mtime, reverse=True)
            for stale in hash_dirs[1:]:
                pruner.remove_path(stale, f"stale-hash-{dep_name}")
            hash_dirs = hash_dirs[:1]

        for hdir in hash_dirs:
            install_dir = hdir / "install"
            if has_ready_stamp(install_dir) and has_lib_files(install_dir):
                ready_deps.add(dep_name)
                pruner.remove_path(hdir / "build", f"extdep-build-{dep_name}")
                pruner.remove_path(
                    install_dir / "share" / "doc", f"extdep-doc-{dep_name}"
                )
                pruner.remove_path(
                    install_dir / "share" / "man", f"extdep-man-{dep_name}"
                )
                continue

            for child_name in ("build", "b"):
                cdir = hdir / child_name
                if (cdir / ".cached-artifacts-ready").exists():
                    ready_deps.add(dep_name)
                    prune_cached_child_build(cdir, pruner)

    return ready_deps


def prune_platform_src_dir(src_dir: Path, ready_deps: set[str], pruner: Pruner) -> None:
    """Prune .deps-cache/<Config>/src/<platform> down to headers & metadata."""
    for entry in sorted(src_dir.iterdir()):
        if entry.name == ".metadata" or not entry.is_dir():
            continue

        # Vendored CachedSource copies (<name>/<20-hex>/.complete) are copied
        # locally from deps/ascii-chat-deps/ in milliseconds — don't store in CI cache.
        vendored_copies = [
            d
            for d in entry.iterdir()
            if d.is_dir() and HEX20_RE.match(d.name) and (d / ".complete").exists()
        ]
        if vendored_copies:
            for vc in vendored_copies:
                pruner.remove_path(vc, f"vendored-src-copy-{entry.name}")
            continue

        dep_ready = entry.name in ready_deps

        # Always prune obvious non-header bloat from downloaded source trees
        for root, dirs, files in os.walk(entry, topdown=True, followlinks=False):
            root_path = Path(root)
            for d in list(dirs):
                if d.lower() in PRUNE_SRC_DIR_NAMES:
                    pruner.remove_path(root_path / d, f"src-bloat-dir-{entry.name}")
                    dirs.remove(d)
            for fn in files:
                p = root_path / fn
                ext = p.suffix.lower()
                if is_header_file(p):
                    continue
                if ext in ARCHIVE_AND_MEDIA_EXTS:
                    pruner.remove_path(p, f"src-bloat-file-{entry.name}")
                elif dep_ready and ext in SRC_IMPL_EXTS:
                    pruner.remove_path(p, f"src-compiled-impl-{entry.name}")

        # Keep DependencyCache.cmake's non-empty check happy even if all files were pruned
        if dep_ready and not pruner.dry_run:
            if not any(entry.iterdir()):
                (entry / "CACHED_HEADERS_ONLY").touch()


def prune_deps_cache(
    root: Path, dry_run: bool, keep_latest_only: bool, verbose: bool
) -> None:
    if not root.is_dir():
        print(f"Cache directory does not exist: {root}")
        return

    before_bytes = dir_size(root)
    pruner = Pruner(dry_run=dry_run, verbose=verbose)

    # 1. Top-level *-subbuild scratch dirs
    for child in sorted(root.iterdir()):
        if child.is_dir() and child.name.endswith("-subbuild"):
            pruner.remove_path(child, "top-subbuild")

    # 2. vcpkg installed trees (vcpkg, vcpkg-windows-asan, vcpkg-windows-release)
    for vcpkg_name in ("vcpkg", "vcpkg-windows-asan", "vcpkg-windows-release"):
        vcpkg_dir = root / vcpkg_name
        if vcpkg_dir.is_dir():
            prune_vcpkg_root(vcpkg_dir, pruner)

    # 3. Any stray llvm-dev archives inside .deps-cache
    for llvm_dir in sorted(root.glob("llvm-dev-*")):
        if llvm_dir.is_dir():
            for tar in llvm_dir.glob("*.tar.xz"):
                pruner.remove_path(tar, "llvm-dev-tarball")

    # 4. BuildType subdirs (Debug, Release, RelWithDebInfo, Dev, wasm, etc.)
    for cfg_dir in sorted(root.iterdir()):
        if not cfg_dir.is_dir() or cfg_dir.name in {
            "vcpkg",
            "vcpkg-windows-asan",
            "vcpkg-windows-release",
        }:
            continue

        build_root = cfg_dir / "build"
        src_root = cfg_dir / "src"
        ready_by_platform: dict[str, set[str]] = {}

        if build_root.is_dir():
            for plat_dir in sorted(build_root.iterdir()):
                if plat_dir.is_dir():
                    ready_by_platform[plat_dir.name] = prune_platform_build_dir(
                        plat_dir, pruner, keep_latest_only=keep_latest_only
                    )

        if src_root.is_dir():
            for plat_dir in sorted(src_root.iterdir()):
                if plat_dir.is_dir():
                    ready = ready_by_platform.get(plat_dir.name, set())
                    prune_platform_src_dir(plat_dir, ready, pruner)

    after_bytes = (
        max(0, before_bytes - pruner.reclaimed_bytes) if dry_run else dir_size(root)
    )
    action = "Would reclaim" if dry_run else "Reclaimed"
    print(
        f"prune-deps-cache ({root}): "
        f"{before_bytes / (1024 * 1024):.1f} MB -> {after_bytes / (1024 * 1024):.1f} MB "
        f"({action} {pruner.reclaimed_bytes / (1024 * 1024):.1f} MB across "
        f"{pruner.removed_files} files, {pruner.removed_dirs} dirs)"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "cache_dir", nargs="?", default=".deps-cache", help="Path to .deps-cache"
    )
    parser.add_argument(
        "--dry-run", action="store_true", help="Report savings without deleting"
    )
    parser.add_argument(
        "--keep-latest-only",
        action="store_true",
        help="Keep only the newest identity hash per dependency (recommended for CI)",
    )
    parser.add_argument(
        "-v", "--verbose", action="store_true", help="Print pruned paths >= 0.5 MB"
    )
    args = parser.parse_args()
    prune_deps_cache(
        Path(args.cache_dir),
        dry_run=args.dry_run,
        keep_latest_only=args.keep_latest_only,
        verbose=args.verbose,
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
