"""TOON decoding helpers backed by the repository's native ctoon library."""

from __future__ import annotations

import ctypes
import json
import os
from pathlib import Path
import subprocess
import sys

_CTOON_CACHE: dict[str, ctypes.CDLL] = {}
_LIBC: ctypes.CDLL | None = None


def _get_libc() -> ctypes.CDLL:
    global _LIBC
    if _LIBC is None:
        _LIBC = ctypes.CDLL("msvcrt" if os.name == "nt" else None)
        _LIBC.free.argtypes = [ctypes.c_void_p]
        _LIBC.free.restype = None
    return _LIBC


def _find_ctoon_library(binary: str | Path | None = None) -> Path:
    candidates: list[Path] = []
    target = (
        binary
        or os.environ.get("ASCII_CHAT_TEST_BINARY")
        or os.environ.get("ASCII_CHAT_BINARY")
    )
    if target:
        binary_path = Path(target).resolve()
        if sys.platform == "darwin":
            try:
                out = subprocess.check_output(
                    ["otool", "-L", str(binary_path)], text=True
                )
                for line in out.splitlines():
                    token = line.strip().split(" ", 1)[0]
                    if "ctoon" in token and Path(token).is_file():
                        candidates.append(Path(token))
            except (OSError, subprocess.SubprocessError):
                pass
        elif sys.platform.startswith("linux"):
            try:
                out = subprocess.check_output(["ldd", str(binary_path)], text=True)
                for line in out.splitlines():
                    if "ctoon" in line and "=>" in line:
                        token = line.split("=>", 1)[1].strip().split(" ", 1)[0]
                        if Path(token).is_file():
                            candidates.append(Path(token))
            except (OSError, subprocess.SubprocessError):
                pass
        for lib_name in ("libctoon.dylib", "libctoon.so", "ctoon.dll"):
            for parent in (binary_path.parent, binary_path.parent.parent / "lib"):
                candidate = parent / lib_name
                if candidate.is_file():
                    candidates.append(candidate)

    repo_root = Path(__file__).resolve().parents[3]
    cache_root = repo_root / ".deps-cache"
    if cache_root.is_dir():
        for ext in ("libctoon.dylib", "libctoon.so", "ctoon.dll"):
            matches = sorted(
                cache_root.glob(f"*/build/*/ctoon/*/build/lib/{ext}"),
                key=lambda p: p.stat().st_mtime,
                reverse=True,
            )
            candidates.extend(matches)

    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise RuntimeError("Could not locate native ctoon shared library for TOON decoding")


def _load_ctoon(binary: str | Path | None = None) -> ctypes.CDLL:
    path = str(_find_ctoon_library(binary))
    lib = _CTOON_CACHE.get(path)
    if lib is None:
        lib = ctypes.CDLL(path)
        lib.ctoon_read_opts.argtypes = [
            ctypes.c_char_p,
            ctypes.c_size_t,
            ctypes.c_uint32,
            ctypes.c_void_p,
            ctypes.c_void_p,
        ]
        lib.ctoon_read_opts.restype = ctypes.c_void_p
        lib.ctoon_write_json.argtypes = [
            ctypes.c_void_p,
            ctypes.c_int,
            ctypes.c_uint32,
            ctypes.c_void_p,
            ctypes.POINTER(ctypes.c_size_t),
            ctypes.c_void_p,
        ]
        lib.ctoon_write_json.restype = ctypes.c_void_p
        _CTOON_CACHE[path] = lib
    return lib


def decode_toon(payload: bytes | str, *, binary: str | Path | None = None):
    """Decode UTF-8 TOON (or JSON) bytes/text into Python objects."""
    raw = payload.encode("utf-8") if isinstance(payload, str) else bytes(payload)
    stripped = raw.strip()
    if not stripped:
        raise ValueError("Empty TOON payload")
    if stripped[:1] in (b"{", b"["):
        return json.loads(stripped)
    lib = _load_ctoon(binary)
    libc = _get_libc()
    doc = lib.ctoon_read_opts(raw, len(raw), 0, None, None)
    if not doc:
        raise ValueError(f"Invalid TOON payload: {raw[:200]!r}")
    out_len = ctypes.c_size_t(0)
    json_ptr = lib.ctoon_write_json(doc, 0, 0, None, ctypes.byref(out_len), None)
    if not json_ptr:
        libc.free(doc)
        raise ValueError(f"Failed to serialize TOON document to JSON: {raw[:200]!r}")
    try:
        json_bytes = ctypes.string_at(json_ptr, out_len.value)
    finally:
        libc.free(json_ptr)
        libc.free(doc)
    return json.loads(json_bytes)
