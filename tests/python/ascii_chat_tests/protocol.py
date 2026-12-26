"""Helpers for exercising the native wire protocol."""

import re
import struct
from pathlib import Path


def version_packet(binary, encryption=0, feature_flags=0):
    for parent in Path(binary).resolve().parents:
        for directory in ("generated", "include"):
            header = parent / directory / "ascii-chat/version.h"
            if header.is_file():
                break
        else:
            continue
        break
    else:
        raise FileNotFoundError(f"Cannot locate the generated version.h for {binary}")
    constants = header.read_text(encoding="utf-8")
    versions = []
    for part in ("MAJOR", "MINOR", "PATCH"):
        match = re.search(
            rf"^#define PROTOCOL_VERSION_{part} (\d+)$", constants, re.MULTILINE
        )
        if match is None:
            raise ValueError(f"Missing protocol version {part}")
        versions.append(int(match.group(1)))
    return struct.pack("!HHHBBBH5x", *versions, encryption, 0, 0, feature_flags)


def crc32c(data):
    crc = 0xFFFFFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0x82F63B78 if crc & 1 else 0)
    return crc ^ 0xFFFFFFFF
