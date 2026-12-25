"""Read-only assertions against an encrypted test service database."""

import subprocess
from pathlib import Path


def discovery_rows(
    binary: Path, path: Path, sql: str, *bindings: str
) -> list[list[str]]:
    probe = binary.with_name(f"test-discovery-database-query{binary.suffix}")
    result = subprocess.run(
        [str(probe), str(path), sql, *bindings],
        text=True,
        capture_output=True,
        check=True,
        timeout=10,
    )
    return [line.split("\t") for line in result.stdout.splitlines()]
