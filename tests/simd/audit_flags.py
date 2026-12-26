"""Reject optional ISA flags outside their isolated first-party backend sources."""

# Apply the shared test policy before importing helpers or starting native children.
from pathlib import Path as _TestPath
import sys as _test_sys

_test_sys.path.insert(
    0,
    str(
        next(
            p
            for p in _TestPath(__file__).resolve().parents
            if (p / "tests" / "_environment.py").is_file()
        )
        / "tests"
    ),
)
import _environment  # noqa: F401

import json
from pathlib import Path
import re
import sys


def main():
    entries = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    checked = 0
    isolated = set()
    for entry in entries:
        source = entry["file"].replace("\\", "/")
        command = entry.get("command", " ".join(entry.get("arguments", [])))
        # Project modules and yyjson feed the shared library. Executable commands
        # may legitimately override a toolchain's default -fPIC with -fPIE.
        pic_flags = re.findall(r"(?<!\S)-f(?:PIC|PIE|pic|pie)(?!\S)", command)
        shared_input = "-DBUILDING_ASCIICHAT_DLL" in command or source.endswith(
            "/yyjson/src/yyjson.c"
        )
        if shared_input and any(flag.lower() == "-fpie" for flag in pic_flags):
            raise RuntimeError(
                f"Executable-only PIE flag in shared-library input: {source}"
            )
        if any(
            part in source
            for part in ("/.deps-cache/", "/_deps/", "/deps/", "/vcpkg_installed/")
        ):
            continue
        checked += 1
        match = re.search(r"/ascii/(sse2|ssse3|avx2|neon|sve)/", source)
        backend = match.group(1) if match else None
        allowed = {"-march=x86-64", "-march=armv8-a", "-msse2", "-mno-mmx"}
        if backend:
            isolated.add(backend)
            allowed.add(
                {
                    "sse2": "-msse2",
                    "ssse3": "-mssse3",
                    "avx2": "-mavx2",
                    "neon": "-mfpu=neon",
                    "sve": "-march=armv8-a+sve",
                }[backend]
            )
            if "-fno-lto" not in command or "include-pch" in command:
                raise RuntimeError(f"Backend must be isolated from LTO/PCH: {source}")
        for flag in re.findall(
            r"(?<!\S)(-m(?:arch|cpu|fpu)=[^\s\"]+|-m(?:avx|sse|ssse)[^\s\"]*)", command
        ):
            if flag not in allowed:
                raise RuntimeError(f"Nonportable flag {flag} in {source}")
    if not checked:
        raise RuntimeError("No first-party compile commands audited")
    print(
        f"Audited {checked} first-party compile commands; isolated backends: {', '.join(sorted(isolated))}"
    )


if __name__ == "__main__":
    main()
