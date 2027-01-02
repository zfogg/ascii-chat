"""The outer ZIP is created by upload-artifact. All paths are relative to its root."""

from hashlib import sha256
from pathlib import Path, PurePosixPath
from zipfile import ZipFile
import json
import re
import sys

SENSITIVE = (".exe", ".dll", ".ps1", ".msi", ".zip")


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def version(tag):
    require(
        re.fullmatch(r"v(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}", tag),
        "Invalid release tag",
    )
    return tag[1:]


def inventory(tag):
    v = version(tag)
    files = {
        "install.ps1": [],
        "ascii-chat-install.ps1": [],
        "libasciichat-install.ps1": [],
        f"ascii-chat-{v}-Windows-amd64.msi": [],
    }
    for arch in ("amd64", "arm64"):
        suffix = f"{v}-Windows-{arch}.zip"
        runtime = ["bin/ascii-chat.exe"]
        if arch == "amd64":
            runtime.append("doc/completions/ascii-chat.ps1")
        files["ascii-chat-" + suffix] = runtime
        files["libasciichat-" + suffix] = ["bin/asciichat.dll"]
    return files


def members(z):
    seen = set()
    for item in z.infolist():
        name = item.filename
        path = PurePosixPath(name)
        require(
            name.lower() not in seen
            and not path.is_absolute()
            and ".." not in path.parts
            and str(path) == name.rstrip("/")
            and not re.search(r"[\\:]|[. ](/|$)", name)
            and (item.external_attr >> 28) != 10,
            f"Unsafe or duplicate entry {name}",
        )
        seen.add(name.lower())
        if not item.is_dir():
            yield name


def manifest(root, tag, arch=None):
    expected = inventory(tag)
    if arch:
        expected = {k: v for k, v in expected.items() if f"-Windows-{arch}." in k}
    require(
        {p.name for p in root.iterdir()} == expected.keys(),
        "Unexpected or missing Windows package",
    )
    result = {}
    for name, owned in expected.items():
        p = root / name
        require(p.is_file() and p.stat().st_size, f"Empty {name}")
        result[name] = sha256(p.read_bytes()).hexdigest()
        if name.endswith(".zip"):
            with ZipFile(p) as z:
                paths = list(members(z))
                require(
                    sorted(x for x in paths if x.lower().endswith(SENSITIVE))
                    == sorted(owned),
                    f"Signing inventory mismatch in {name}",
                )
                if name.startswith("libasciichat-"):
                    require("lib/asciichat.lib" in paths, "Missing import library")
                if name.startswith("lib"):
                    require("lib/libasciichat.a" in paths, "Missing static library")
                for x in paths:
                    result[name + "/" + x] = sha256(z.read(x)).hexdigest()
    return result


if __name__ == "__main__":
    print(
        json.dumps(manifest(Path(sys.argv[1]), *sys.argv[2:]), sort_keys=True, indent=2)
    )
