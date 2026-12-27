#!/usr/bin/env python3
"""Verify that generated Ninja build files use the configured fast linker.

Checks CMakeCache.txt and build.ninja in a build directory (and optionally
nested subbuilds / cached dependency builds) to ensure:
  1. Executable and shared-library link rules contain the expected linker flag
     for the configured CMAKE_LINKER_TYPE (e.g. WILD, MOLD, LLD).
  2. No unexpected linker overrides (e.g. -fuse-ld=lld when WILD/MOLD is set)
     or duplicate -fuse-ld= / --ld-path= flags appear on the same link line.
  3. Debug and Dev builds do not accidentally inherit -flto from sccache DTLTO.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

LINKER_FLAG_RE = re.compile(r"(?:^|\s)(--ld-path=\S+|-fuse-ld=\S+)")
LTO_FLAG_RE = re.compile(r"(?:^|\s)-flto(?:=\S+)?(?:\s|$)")
EXPECTED_PATTERNS = {
    "WILD": re.compile(r"(?:--ld-path=\S*wild|-fuse-ld=\S*wild)"),
    "MOLD": re.compile(r"-fuse-ld=\S*mold"),
    "LLD": re.compile(r"-fuse-ld=\S*lld"),
    "BFD": re.compile(r"-fuse-ld=\S*bfd"),
    "GOLD": re.compile(r"-fuse-ld=\S*gold"),
    "SYSTEM": None,
    "LD": None,
    "MSVC": None,
    "DEFAULT": None,
}


def parse_cmake_cache(cache_path: Path) -> dict[str, str]:
    values: dict[str, str] = {}
    if not cache_path.is_file():
        return values
    for raw_line in cache_path.read_text(
        encoding="utf-8", errors="replace"
    ).splitlines():
        line = raw_line.strip()
        if not line or line.startswith(("//", "#")):
            continue
        if ":" not in line or "=" not in line:
            continue
        key_type, val = line.split("=", 1)
        key = key_type.split(":", 1)[0]
        values[key] = val
    return values


def inspect_ninja(
    build_dir: Path,
    expected_linker: str | None = None,
    forbid_debug_lto: bool = True,
) -> tuple[list[str], dict[str, object]]:
    errors: list[str] = []
    cache = parse_cmake_cache(build_dir / "CMakeCache.txt")
    ninja_path = build_dir / "build.ninja"
    if not ninja_path.is_file():
        return [f"{build_dir}: build.ninja not found"], {}

    linker_type = (
        expected_linker
        or cache.get("ASCIICHAT_LINKER_TYPE")
        or cache.get("CMAKE_LINKER_TYPE")
        or "DEFAULT"
    ).upper()
    build_type = cache.get("CMAKE_BUILD_TYPE", "")
    text = ninja_path.read_text(encoding="utf-8", errors="replace")

    link_lines: list[tuple[str, str]] = []
    current_build = "<unknown>"
    for line in text.splitlines():
        if line.startswith("build "):
            current_build = line.split(":", 1)[0].removeprefix("build ").strip()
        elif line.startswith("  LINK_FLAGS = "):
            link_lines.append(
                (current_build, line.removeprefix("  LINK_FLAGS = ").strip())
            )

    # Only check executable/shared link targets (exclude static library rules if any emit empty LINK_FLAGS).
    expected_re = EXPECTED_PATTERNS.get(linker_type)
    seen_flags: set[str] = set()
    checked = 0
    missing_expected: list[str] = []
    duplicate_flags: list[str] = []
    wrong_flags: list[str] = []

    for target, flags in link_lines:
        # Skip static archive targets (CMake emits LINK_FLAGS only on link steps,
        # but guard against .a/.lib artifacts just in case).
        if target.endswith((".a", ".lib")):
            continue
        checked += 1
        found = [m.group(1) for m in LINKER_FLAG_RE.finditer(flags)]
        seen_flags.update(found)
        if len(found) > 1:
            duplicate_flags.append(f"{target}: {found}")
        if expected_re is not None:
            if not found:
                missing_expected.append(f"{target}: (no linker flag)")
            elif not expected_re.search(found[-1]):
                wrong_flags.append(
                    f"{target}: got {found[-1]!r}, expected {linker_type}"
                )

    if expected_re is not None and checked == 0:
        errors.append(f"{build_dir}: found 0 link steps in build.ninja")
    if missing_expected:
        sample = "; ".join(missing_expected[:5])
        errors.append(
            f"{build_dir}: {len(missing_expected)}/{checked} link targets missing {linker_type} flag ({sample})"
        )
    if wrong_flags:
        sample = "; ".join(wrong_flags[:5])
        errors.append(
            f"{build_dir}: {len(wrong_flags)}/{checked} link targets used wrong linker ({sample})"
        )
    if duplicate_flags:
        sample = "; ".join(duplicate_flags[:5])
        errors.append(
            f"{build_dir}: {len(duplicate_flags)}/{checked} link targets have duplicate linker flags ({sample})"
        )

    lto_count = 0
    if forbid_debug_lto and build_type in ("Debug", "Dev", "Sanitize", "TSan"):
        lto_count = sum(1 for line in text.splitlines() if LTO_FLAG_RE.search(line))
        if lto_count > 0:
            errors.append(
                f"{build_dir}: {build_type} build.ninja contains {lto_count} unintended -flto occurrences"
            )

    summary = {
        "build_dir": str(build_dir),
        "build_type": build_type or "<multi/unspecified>",
        "linker_type": linker_type,
        "linker_executable": cache.get("ASCIICHAT_LINKER_EXECUTABLE", ""),
        "checked_targets": checked,
        "seen_flags": sorted(seen_flags),
        "lto_lines": lto_count,
    }
    return errors, summary


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "build_dir", type=Path, help="Primary CMake Ninja build directory"
    )
    parser.add_argument(
        "--expect",
        dest="expect",
        default=None,
        help="Expected linker type (WILD, MOLD, LLD, BFD, SYSTEM). Defaults to CMakeCache value.",
    )
    parser.add_argument(
        "--expect-one-of",
        dest="expect_one_of",
        default=None,
        help="Comma-separated list of acceptable linker types (e.g. WILD,MOLD).",
    )
    parser.add_argument(
        "--allow-debug-lto",
        action="store_true",
        help="Do not fail if -flto appears in Debug/Dev build.ninja.",
    )
    parser.add_argument(
        "--scan-subbuilds",
        action="store_true",
        help="Also inspect nested build.ninja files (benchmarks, dispatch-table-tool).",
    )
    args = parser.parse_args(argv)

    all_errors: list[str] = []
    cache = parse_cmake_cache(args.build_dir / "CMakeCache.txt")
    effective_type = (
        args.expect
        or cache.get("ASCIICHAT_LINKER_TYPE")
        or cache.get("CMAKE_LINKER_TYPE")
        or "DEFAULT"
    ).upper()

    if args.expect_one_of:
        allowed = {
            x.strip().upper() for x in args.expect_one_of.split(",") if x.strip()
        }
        if effective_type not in allowed:
            all_errors.append(
                f"{args.build_dir}: configured linker type {effective_type!r} not in allowed set {sorted(allowed)}"
            )

    errs, summary = inspect_ninja(
        args.build_dir,
        expected_linker=args.expect,
        forbid_debug_lto=not args.allow_debug_lto,
    )
    all_errors.extend(errs)
    if summary:
        print(
            f"[verify-linker] {summary['build_dir']}: "
            f"type={summary['linker_type']} "
            f"build={summary['build_type']} "
            f"targets={summary['checked_targets']} "
            f"flags={summary['seen_flags']} "
            f"exe={summary['linker_executable']}"
        )

    if args.scan_subbuilds:
        for sub_name in ("benchmarks", "dispatch-table-tool"):
            sub_dir = args.build_dir / sub_name
            if (sub_dir / "build.ninja").is_file():
                sub_errs, sub_sum = inspect_ninja(
                    sub_dir,
                    expected_linker=None,
                    forbid_debug_lto=not args.allow_debug_lto,
                )
                all_errors.extend(sub_errs)
                if sub_sum:
                    print(
                        f"[verify-linker] {sub_sum['build_dir']}: "
                        f"type={sub_sum['linker_type']} "
                        f"targets={sub_sum['checked_targets']} "
                        f"flags={sub_sum['seen_flags']}"
                    )

    if all_errors:
        for err in all_errors:
            print(f"ERROR: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
