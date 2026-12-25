#!/usr/bin/env python3
"""
Generate O(1) hash table dispatch code for C packet handlers.

This script reads packet type definitions from a C header file and generates
a hash table with linear probing for O(1) packet type -> handler dispatch.

Examples:
    uv run --frozen python scripts/gen_dispatch_table.py --config lib/network/packet/gen_dispatch.config.json
    uv run --frozen python scripts/gen_dispatch_table.py include/ascii-chat/network/packet/types.h --list-types
"""

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Optional


def read_packet_header(header_path: Path) -> str:
    content = header_path.read_text(encoding="utf-8")
    if header_path.name == "packet.h" and '#include "types.h"' in content:
        content = header_path.with_name("types.h").read_text(encoding="utf-8")
    return content


def registry_rows(content: str) -> list[tuple[str, str, str]]:
    return re.findall(
        r"\bX\(\s*(PACKET_TYPE_\w+)\s*,\s*(0x[0-9A-Fa-f]+|\d+)\s*,\s*(\w+)\s*,",
        content.replace("\\\n", ""),
    )


def parse_enum_values(
    header_path: Path, enum_prefix: str = "PACKET_TYPE_"
) -> dict[str, int]:
    """Parse enum values from a C header file."""
    content = read_packet_header(header_path)
    rows = registry_rows(content)
    if rows:
        return {
            name: int(number, 0)
            for name, number, _ in rows
            if name.startswith(enum_prefix)
        }

    # Match enum definitions like: PACKET_TYPE_FOO = 123,
    # Also handles hex values and expressions
    pattern = rf"({enum_prefix}\w+)\s*=\s*([^,\n]+)"

    values = {}
    for match in re.finditer(pattern, content):
        name = match.group(1)
        value_str = match.group(2).strip()

        # Handle simple integer values
        try:
            if value_str.startswith("0x"):
                value = int(value_str, 16)
            else:
                value = int(value_str)
            values[name] = value
        except ValueError:
            # Skip complex expressions for now
            pass

    return values


def compute_hash_table(
    entries: list[tuple[str, int, int]],  # (name, packet_type, handler_idx)
    table_size: int = 32,
) -> tuple[list[tuple[int, str, int, str]], int]:
    """
    Compute hash table with linear probing.

    Returns:
        - List of (slot, name, handler_idx, comment) tuples
        - Maximum probe count
    """
    table: list[Optional[tuple[str, int, int]]] = [None] * table_size
    results = []
    max_probes = 0

    for name, ptype, handler_idx in entries:
        h = ptype % table_size
        orig_h = h
        probes = 0

        while table[h] is not None:
            h = (h + 1) % table_size
            probes += 1
            if probes >= table_size:
                raise ValueError(
                    f"Hash table overflow! Increase table_size (currently {table_size})"
                )

        table[h] = (name, ptype, handler_idx)
        max_probes = max(max_probes, probes)

        comment = f"hash({ptype})={orig_h}"
        if probes > 0:
            comment += f", probed->{h}"

        results.append((h, name, handler_idx, comment))

    return sorted(results, key=lambda x: x[0]), max_probes


def generate_c_code(
    entries: list[tuple[int, str, int, str]],
    table_size: int,
    handler_count: int,
    handlers: list[str],
    table_name: str = "g_dispatch_hash",
    handler_array_name: str = "g_dispatch_handlers",
    handler_typedef: str = "packet_handler_t",
    entry_typedef: str = "dispatch_entry_t",
    prefix: str = "",
) -> str:
    """Generate C code for the hash table."""

    lines = []

    # Constants
    lines.append(f"#define {prefix}DISPATCH_HASH_SIZE {table_size}")
    lines.append(f"#define {prefix}DISPATCH_HANDLER_COUNT {handler_count}")
    lines.append("")

    # Entry type
    lines.append("typedef struct {")
    lines.append("  packet_type_t key;")
    lines.append("  uint8_t handler_idx;")
    lines.append(f"}} {entry_typedef};")
    lines.append("")

    # Hash function
    lines.append(
        f"#define {prefix}DISPATCH_HASH(type) ((type) % {prefix}DISPATCH_HASH_SIZE)"
    )
    lines.append("")

    # Lookup function
    lines.append(
        f"static inline int {prefix.lower()}dispatch_hash_lookup(const {entry_typedef} *table, packet_type_t type) {{"
    )
    lines.append(f"  uint32_t h = {prefix}DISPATCH_HASH(type);")
    lines.append(f"  for (int i = 0; i < {prefix}DISPATCH_HASH_SIZE; i++) {{")
    lines.append(f"    uint32_t slot = (h + i) % {prefix}DISPATCH_HASH_SIZE;")
    lines.append("    if (table[slot].key == 0) return -1;")
    lines.append("    if (table[slot].key == type) return table[slot].handler_idx;")
    lines.append("  }")
    lines.append("  return -1;")
    lines.append("}")
    lines.append("")

    # Handler array
    lines.append("// Handler array (indexed by hash lookup result)")
    lines.append(
        f"static const {handler_typedef} {handler_array_name}[{prefix}DISPATCH_HANDLER_COUNT] = {{"
    )
    for i, handler in enumerate(handlers):
        lines.append(f"    ({handler_typedef}){handler},  // {i}")
    lines.append("};")
    lines.append("")

    # Hash table
    lines.append("// Hash table mapping packet type -> handler index")
    lines.append("// clang-format off")
    lines.append(
        f"static const {entry_typedef} {table_name}[{prefix}DISPATCH_HASH_SIZE] = {{"
    )

    for slot, name, handler_idx, comment in entries:
        lines.append(
            f"    [{slot:2}] = {{{name + ',':<40} {handler_idx:2}}},  // {comment}"
        )

    lines.append("};")
    lines.append("// clang-format on")

    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(
        description="Generate O(1) hash table dispatch code for C packet handlers",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__,
    )

    parser.add_argument(
        "header",
        nargs="?",
        type=Path,
        help="Path to C header file with enum definitions",
    )
    parser.add_argument(
        "--config",
        type=Path,
        help="JSON config with ordered packet/handler entries and a config-relative header path",
    )
    output = parser.add_mutually_exclusive_group()
    output.add_argument("--output", type=Path, help="Write generated C to this file")
    output.add_argument(
        "--check", type=Path, help="Fail if this file differs from generated C"
    )
    parser.add_argument(
        "--types",
        type=str,
        help="Comma-separated list of packet type names (same order as handlers)",
    )
    parser.add_argument(
        "--handlers",
        type=str,
        help="Comma-separated list of handler function names (same order as types)",
    )
    parser.add_argument(
        "--list-types",
        action="store_true",
        help="List all packet types found in header",
    )
    parser.add_argument(
        "--table-size", type=int, default=32, help="Hash table size (default: 32)"
    )
    parser.add_argument(
        "--prefix",
        type=str,
        default="",
        help="Prefix for generated constants (e.g., 'CLIENT_')",
    )
    parser.add_argument(
        "--table-name",
        type=str,
        default="g_dispatch_hash",
        help="Name for hash table variable",
    )
    parser.add_argument(
        "--handler-array",
        type=str,
        default="g_dispatch_handlers",
        help="Name for handler array variable",
    )
    parser.add_argument(
        "--handler-typedef",
        type=str,
        default="packet_handler_t",
        help="Typedef for handler function pointer",
    )
    parser.add_argument(
        "--entry-typedef",
        type=str,
        default="dispatch_entry_t",
        help="Typedef for hash table entry",
    )

    args = parser.parse_args()

    if args.config:
        try:
            config = json.loads(args.config.read_text(encoding="utf-8"))
            if not isinstance(config, dict):
                raise ValueError("expected a JSON object")
            if "header" in config:
                args.header = args.config.parent / config["header"]
            if "routes" in config:
                if config["routes"] != "legacy" or "entries" in config:
                    raise ValueError("routes must be legacy and used without entries")
                if args.header is None:
                    raise ValueError("the registry header is required")
                rows = registry_rows(read_packet_header(args.header))
                handlers = [
                    (name, handler) for name, _, handler in rows if handler != "NULL"
                ]
                args.types = ",".join(name for name, _ in handlers)
                args.handlers = ",".join(handler for _, handler in handlers)
            elif "entries" in config:
                args.types = ",".join(entry["packet"] for entry in config["entries"])
                args.handlers = ",".join(
                    entry["handler"] for entry in config["entries"]
                )
            for name in (
                "types",
                "handlers",
                "table_size",
                "prefix",
                "table_name",
                "handler_array",
                "handler_typedef",
                "entry_typedef",
            ):
                if name in config:
                    setattr(args, name, config[name])
        except (OSError, ValueError, TypeError, KeyError) as error:
            parser.error(f"{args.config}: {error}")

    if not args.header:
        parser.error("Header file required (positional argument or in config)")

    try:
        enum_values = parse_enum_values(args.header)
    except OSError as error:
        parser.error(str(error))

    if args.list_types:
        print(f"Packet types found in {args.header}:")
        for name, value in sorted(enum_values.items(), key=lambda x: x[1]):
            print(f"  {name} = {value}")
        sys.exit(0)

    if not args.types or not args.handlers:
        parser.error("--types and --handlers required (or use --config)")

    # Parse type and handler lists
    type_names = [t.strip() for t in args.types.split(",")]
    handlers = [h.strip() for h in args.handlers.split(",")]
    if type(args.table_size) is not int or args.table_size <= 0:
        parser.error("table size must be a positive integer")
    if len(type_names) > 256:
        parser.error("handler indices must fit in uint8_t")
    if len(set(type_names)) != len(type_names):
        parser.error("packet types must be unique")
    if any(
        not re.fullmatch(r"[A-Za-z_]\w*", handler, re.ASCII) for handler in handlers
    ):
        parser.error("handler names must be C identifiers")

    if len(type_names) != len(handlers):
        print(
            f"Error: Number of types ({len(type_names)}) must match handlers ({len(handlers)})",
            file=sys.stderr,
        )
        sys.exit(1)

    # Build entries list
    entries = []
    for i, (type_name, handler) in enumerate(zip(type_names, handlers)):
        if type_name not in enum_values:
            print(f"Error: Unknown packet type: {type_name}", file=sys.stderr)
            print(
                f"Available types: {', '.join(sorted(enum_values.keys()))}",
                file=sys.stderr,
            )
            sys.exit(1)
        entries.append((type_name, enum_values[type_name], i))

    # Compute hash table
    try:
        hash_entries, max_probes = compute_hash_table(entries, args.table_size)
    except ValueError as e:
        print(f"Error: {e}", file=sys.stderr)
        sys.exit(1)

    # Generate C code
    code = generate_c_code(
        hash_entries,
        args.table_size,
        len(handlers),
        handlers,
        table_name=args.table_name,
        handler_array_name=args.handler_array,
        handler_typedef=args.handler_typedef,
        entry_typedef=args.entry_typedef,
        prefix=args.prefix,
    )

    if args.config:
        code = (
            f"/* Generated by scripts/gen_dispatch_table.py from {args.config.name}. */\n\n"
            + code
        )
    code += "\n"
    try:
        if args.check:
            if args.check.read_text(encoding="utf-8") != code:
                parser.error(
                    f"{args.check} is stale. Regenerate it with --output {args.check}"
                )
        elif args.output:
            args.output.write_text(code, encoding="utf-8", newline="\n")
        else:
            print(code, end="")
    except OSError as error:
        parser.error(str(error))

    # Print stats to stderr
    load_factor = len(entries) / args.table_size * 100
    print(
        f"\n// Stats: {len(entries)} entries, table size {args.table_size}, "
        f"load factor {load_factor:.1f}%, max probes {max_probes}",
        file=sys.stderr,
    )


if __name__ == "__main__":
    main()
