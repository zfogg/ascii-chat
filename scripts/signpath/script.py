"""Reject a changed installer even when it has a valid signature."""

import sys
from pathlib import Path


def content(data):
    encoding = "utf-16" if data.startswith(b"\xff\xfe") else "utf-8-sig"
    return data.decode(encoding).replace("\r\n", "\n")


def check(source, signed):
    body, marker, block = content(signed).partition("# SIG # Begin signature block")
    if (
        not marker
        or not block.rstrip().endswith("# SIG # End signature block")
        or body.rstrip("\n") != content(source).rstrip("\n")
    ):
        raise ValueError(
            "PowerShell content differs from release source or is unsigned"
        )


if __name__ == "__main__":
    check(*(Path(arg).read_bytes() for arg in sys.argv[1:]))
