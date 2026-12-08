"""Generate public, synthetic discovery fixtures with SQLite3MC 2.7.1."""

import argparse
import hashlib
from contextlib import closing
import shutil
import sqlite3
import subprocess
import tempfile
from pathlib import Path

FIXTURES = Path(__file__).resolve().parent
PASSWORD = "FixtureOnly!7ChaCha"


def generate(shell: Path, probe: Path) -> None:
    with tempfile.TemporaryDirectory() as temp:
        plain = Path(temp) / "legacy-plaintext.db"
        encrypted = Path(temp) / "legacy-encrypted.db"
        with closing(sqlite3.connect(plain, autocommit=True)) as db:
            db.executescript(
                "PRAGMA foreign_keys=ON;\n"
                + (FIXTURES / "schema.sql").read_text(encoding="utf-8")
                + (FIXTURES / "legacy-data.sql").read_text(encoding="utf-8")
            )
            if db.execute("PRAGMA foreign_key_check").fetchall():
                raise RuntimeError("Fixture has foreign key violations")
        shutil.copyfile(plain, encrypted)
        subprocess.run(
            [str(shell), "-batch", "-bail", str(encrypted)],
            input=(
                "PRAGMA cipher='chacha20'; PRAGMA legacy=0; PRAGMA kdf_iter=64007;"
                f"PRAGMA rekey='{PASSWORD}';"
            ).encode(),
            check=True,
        )
        result = subprocess.run(
            [str(shell), "-batch", "-bail", str(encrypted)],
            input=(
                "PRAGMA cipher='chacha20'; PRAGMA legacy=0; PRAGMA kdf_iter=64007;"
                f"PRAGMA key='{PASSWORD}'; PRAGMA integrity_check;"
            ).encode(),
            check=True,
            stdout=subprocess.PIPE,
        )
        if result.stdout.splitlines()[-1] != b"ok" or encrypted.read_bytes().startswith(
            b"SQLite format 3"
        ):
            raise RuntimeError("Encrypted fixture failed its reopen check")

        xchacha = Path(temp) / "xchacha20-encrypted.db"
        shutil.copyfile(plain, xchacha)
        subprocess.run([str(probe), "--encrypt-fixture", str(xchacha)], check=True)
        verified = subprocess.check_output([str(probe), str(xchacha), "PRAGMA integrity_check"])
        if verified.strip() != b"ok" or xchacha.read_bytes().startswith(b"SQLite format 3"):
            raise RuntimeError("XChaCha20 fixture failed its reopen check")

        for fixture in (plain, encrypted, xchacha):
            shutil.copyfile(fixture, FIXTURES / fixture.name)
            print(f"{hashlib.sha256(fixture.read_bytes()).hexdigest()}  {fixture.name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sqlite3mc_shell", type=Path)
    parser.add_argument("database_probe", type=Path)
    args = parser.parse_args()
    generate(args.sqlite3mc_shell.resolve(strict=True), args.database_probe.resolve(strict=True))
