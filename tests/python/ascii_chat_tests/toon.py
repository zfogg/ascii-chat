"""Minimal TOON (Token-Oriented Object Notation) decoder for MCP test responses."""

from __future__ import annotations

import json
import re
from typing import Any

_INT_RE = re.compile(r"^-?(?:0|[1-9][0-9]*)$")
_FLOAT_RE = re.compile(r"^-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?$")


def _unescape_quoted(text: str, pos: int) -> tuple[str, int]:
    """Decode a double-quoted TOON/JSON string starting at `pos`."""
    assert text[pos] == '"'
    out: list[str] = []
    i = pos + 1
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == '"':
            return "".join(out), i + 1
        if ch == "\\":
            i += 1
            if i >= n:
                raise ValueError(f"Unterminated escape in TOON string: {text!r}")
            esc = text[i]
            if esc == "\\":
                out.append("\\")
            elif esc == '"':
                out.append('"')
            elif esc == "n":
                out.append("\n")
            elif esc == "r":
                out.append("\r")
            elif esc == "t":
                out.append("\t")
            elif esc == "b":
                out.append("\b")
            elif esc == "f":
                out.append("\f")
            elif esc == "/":
                out.append("/")
            elif esc == "u":
                hex_part = text[i + 1 : i + 5]
                if len(hex_part) != 4:
                    raise ValueError(f"Invalid \\u escape in TOON string: {text!r}")
                out.append(chr(int(hex_part, 16)))
                i += 4
            else:
                raise ValueError(f"Invalid escape \\{esc} in TOON string: {text!r}")
            i += 1
        else:
            out.append(ch)
            i += 1
    raise ValueError(f"Unterminated TOON string: {text!r}")


def _parse_primitive(token: str) -> Any:
    token = token.strip()
    if not token:
        return ""
    if token.startswith('"'):
        val, end = _unescape_quoted(token, 0)
        if end != len(token):
            raise ValueError(f"Trailing characters after quoted TOON value: {token!r}")
        return val
    if token == "null":
        return None
    if token == "true":
        return True
    if token == "false":
        return False
    if token == "[]":
        return []
    if _INT_RE.match(token):
        return int(token)
    if _FLOAT_RE.match(token):
        return float(token)
    return token


def _split_delimited(text: str, delim: str = ",") -> list[str]:
    """Split a TOON delimited row respecting double-quoted strings."""
    parts: list[str] = []
    start = 0
    i = 0
    n = len(text)
    in_quotes = False
    while i < n:
        ch = text[i]
        if in_quotes:
            if ch == "\\":
                i += 2
                continue
            if ch == '"':
                in_quotes = False
        else:
            if ch == '"':
                in_quotes = True
            elif ch == delim:
                parts.append(text[start:i])
                start = i + 1
        i += 1
    parts.append(text[start:])
    return parts


def _parse_field_spec(text: str, pos: int = 0) -> tuple[list[Any], int]:
    """Parse `{f1,f2{s1,s2},...}` inside braces into a nested field list."""
    fields: list[Any] = []
    n = len(text)
    while pos < n:
        while pos < n and text[pos] in " \t":
            pos += 1
        if pos >= n or text[pos] == "}":
            return fields, pos
        if text[pos] == '"':
            name, pos = _unescape_quoted(text, pos)
        else:
            start = pos
            while pos < n and text[pos] not in ",{}":
                pos += 1
            name = text[start:pos].strip()
        if pos < n and text[pos] == "{":
            sub, pos = _parse_field_spec(text, pos + 1)
            if pos < n and text[pos] == "}":
                pos += 1
            fields.append((name, sub))
        else:
            fields.append(name)
        if pos < n and text[pos] == ",":
            pos += 1
    return fields, pos


def _inflate_row(
    fields: list[Any], values: list[Any], idx: int = 0
) -> tuple[dict[str, Any], int]:
    obj: dict[str, Any] = {}
    for spec in fields:
        if isinstance(spec, tuple):
            name, sub = spec
            obj[name], idx = _inflate_row(sub, values, idx)
        else:
            obj[spec] = values[idx]
            idx += 1
    return obj, idx


def _parse_header_line(
    content: str,
) -> tuple[str | None, int | None, str, list[Any] | None, str]:
    """Parse `<key?>[<count><delim?>]{<fields?>}:<rest>` or `<key>{<fields>}:<rest>`."""
    i = 0
    n = len(content)
    key: str | None = None
    if i < n and content[i] == '"':
        key, i = _unescape_quoted(content, i)
    elif i < n and content[i] not in "[{":
        start = i
        while i < n and content[i] not in ":[{":
            i += 1
        key = content[start:i].strip()

    count: int | None = None
    delim = ","
    if i < n and content[i] == "[":
        close = content.find("]", i + 1)
        if close < 0:
            raise ValueError(f"Invalid TOON array header: {content!r}")
        inner = content[i + 1 : close]
        if inner.startswith("#"):
            inner = inner[1:]
        if inner and not inner[-1].isdigit():
            delim = inner[-1]
            inner = inner[:-1]
        count = int(inner)
        i = close + 1

    fields: list[Any] | None = None
    if i < n and content[i] == "{":
        fields, end_pos = _parse_field_spec(content, i + 1)
        if end_pos >= n or content[end_pos] != "}":
            raise ValueError(f"Unterminated TOON field spec: {content!r}")
        i = end_pos + 1

    if i >= n or content[i] != ":":
        raise ValueError(f"Expected ':' in TOON line: {content!r}")
    rest = content[i + 1 :].strip()
    return key, count, delim, fields, rest


def _parse_block(
    lines: list[tuple[int, str]], index: int, indent: int
) -> tuple[Any, int]:
    """Parse an object block starting at `(index, indent)`."""
    obj: dict[str, Any] = {}
    n = len(lines)
    while index < n:
        cur_indent, text = lines[index]
        if cur_indent < indent:
            break
        if cur_indent > indent:
            raise ValueError(f"Unexpected indentation at line {index}: {text!r}")
        key, count, delim, fields, rest = _parse_header_line(text)
        if key is None:
            raise ValueError(f"Expected key in object at line {index}: {text!r}")
        index += 1
        val, index = _parse_field_value(
            lines, index, cur_indent, count, delim, fields, rest
        )
        obj[key] = val
    return obj, index


def _parse_field_value(
    lines: list[tuple[int, str]],
    index: int,
    parent_indent: int,
    count: int | None,
    delim: str,
    fields: list[Any] | None,
    rest: str,
) -> tuple[Any, int]:
    n = len(lines)
    if count is not None:
        if count == 0:
            return [], index
        if rest:
            return [_parse_primitive(v) for v in _split_delimited(rest, delim)], index
        if fields is not None:
            items: list[Any] = []
            for _ in range(count):
                if index >= n:
                    raise ValueError("Unexpected EOF in TOON tabular array")
                row_indent, row_text = lines[index]
                if row_indent <= parent_indent:
                    raise ValueError(f"Unexpected indent in tabular row: {row_text!r}")
                values = [
                    _parse_primitive(v) for v in _split_delimited(row_text, delim)
                ]
                row_obj, _ = _inflate_row(fields, values)
                items.append(row_obj)
                index += 1
            return items, index
        # List-item array
        items = []
        while index < n and len(items) < count:
            item_indent, item_text = lines[index]
            if item_indent <= parent_indent:
                break
            if item_text == "-":
                items.append({})
                index += 1
                continue
            if not item_text.startswith("- "):
                raise ValueError(f"Expected list item '- ': {item_text!r}")
            body = item_text[2:]
            index += 1
            if body.startswith("["):
                _, sub_count, sub_delim, sub_fields, sub_rest = _parse_header_line(body)
                val, index = _parse_field_value(
                    lines,
                    index,
                    item_indent,
                    sub_count,
                    sub_delim,
                    sub_fields,
                    sub_rest,
                )
                items.append(val)
            else:
                # Could be an inline object item (`- key: val`) or a primitive item.
                try:
                    k, c, d, f, r = _parse_header_line(body)
                except ValueError:
                    items.append(_parse_primitive(body))
                    continue
                if k is None:
                    items.append(_parse_primitive(body))
                    continue
                item_obj: dict[str, Any] = {}
                # List-item object fields sit at `item_indent + 2`.
                first_val, index = _parse_field_value(
                    lines, index, item_indent + 2, c, d, f, r
                )
                item_obj[k] = first_val
                while index < n and lines[index][0] >= item_indent + 2:
                    fi_indent, fi_text = lines[index]
                    if fi_indent != item_indent + 2:
                        break
                    fk, fc, fd, ff, fr = _parse_header_line(fi_text)
                    if fk is None:
                        break
                    index += 1
                    fv, index = _parse_field_value(
                        lines, index, fi_indent, fc, fd, ff, fr
                    )
                    item_obj[fk] = fv
                items.append(item_obj)
        return items, index

    if fields is not None:
        # Keyed tabular object (§9.5): each indented row starts with the key cell.
        keyed: dict[str, Any] = {}
        while index < n and lines[index][0] > parent_indent:
            _, row_text = lines[index]
            values = [_parse_primitive(v) for v in _split_delimited(row_text, delim)]
            row_key = str(values[0])
            row_obj, _ = _inflate_row(fields, values[1:])
            keyed[row_key] = row_obj
            index += 1
        return keyed, index

    if rest:
        return _parse_primitive(rest), index

    # Empty object or nested object on indented lines
    if index < n and lines[index][0] > parent_indent:
        return _parse_block(lines, index, lines[index][0])
    return {}, index


def loads(data: str | bytes) -> Any:
    """Parse a UTF-8 TOON (or JSON) document into Python values."""
    if isinstance(data, bytes):
        text = data.decode("utf-8")
    else:
        text = data
    stripped = text.strip()
    if not stripped:
        raise ValueError("Empty TOON document")
    if stripped[0] in "{[":
        return json.loads(stripped)

    parsed_lines: list[tuple[int, str]] = []
    for raw in text.splitlines():
        if not raw.strip():
            continue
        indent = len(raw) - len(raw.lstrip(" "))
        parsed_lines.append((indent, raw[indent:].rstrip()))

    first_indent, first_text = parsed_lines[0]
    if first_text.startswith("["):
        _, count, delim, fields, rest = _parse_header_line(first_text)
        val, _ = _parse_field_value(
            parsed_lines, 1, first_indent, count, delim, fields, rest
        )
        return val
    val, _ = _parse_block(parsed_lines, 0, first_indent)
    return val
