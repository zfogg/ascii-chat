import os
import shutil
import socket
import sqlite3
import subprocess
from pathlib import Path

import pytest

FIXTURES = Path(__file__).resolve().parents[4] / "fixtures" / "discovery"
KEY = "FixtureOnly!7ChaCha"
SECRET_CANARY = "PrivateCanary!8Argv"


def command(binary, tmp_path, test_environment, *args, env=None):
    environment = {**test_environment, **(env or {})}
    result = subprocess.run(
        [str(binary), "--log-level", "dev", *args],
        cwd=tmp_path,
        env=environment,
        capture_output=True,
        timeout=25,
    )
    return result.returncode, result.stdout + result.stderr


@pytest.mark.parametrize(
    "mode", ["client", "server", "mirror", "mcp-server", "api-server"]
)
@pytest.mark.parametrize("inline", [True, False])
def test_database_password_is_mode_limited_and_redacted(
    binary, tmp_path, test_environment, mode, inline
):
    flag = (
        [f"--database-password={SECRET_CANARY}"]
        if inline
        else ["--database-password", SECRET_CANARY]
    )
    code, output = command(binary, tmp_path, test_environment, mode, *flag)
    assert code
    assert SECRET_CANARY.encode() not in output
    assert b"database-password" in output.lower()


def test_database_password_help_is_mode_specific(binary, tmp_path, test_environment):
    code, output = command(
        binary, tmp_path, test_environment, "discovery-service", "--help"
    )
    assert code == 0
    assert b"--database-password" in output
    assert b"--database-password-file" in output
    code, output = command(binary, tmp_path, test_environment, "server", "--help")
    assert code == 0
    assert b"--database-password" not in output


@pytest.mark.parametrize("source", ["file-first", "password-first", "environment"])
def test_database_password_sources_conflict(binary, tmp_path, test_environment, source):
    database = tmp_path / "service.db"
    shutil.copyfile(FIXTURES / "legacy-plaintext.db", database)
    original = database.read_bytes()
    secret = tmp_path / "password"
    secret.write_bytes(KEY.encode())
    if os.name != "nt":
        secret.chmod(0o600)

    password_option = [f"--database-password={SECRET_CANARY}"]
    file_option = ["--database-password-file", str(secret)]
    environment = None
    if source == "environment":
        options = password_option
        environment = {"ASCII_CHAT_DATABASE_PASSWORD_FILE": str(secret)}
    elif source == "file-first":
        options = file_option + password_option
    else:
        options = password_option + file_option

    code, output = command(
        binary,
        tmp_path,
        test_environment,
        "discovery-service",
        "--database",
        str(database),
        "--database-migrate",
        *options,
        env=environment,
    )
    assert code != 0
    assert b"--database-password conflicts with --database-password-file" in output
    assert SECRET_CANARY.encode() not in output
    assert KEY.encode() not in output
    assert database.read_bytes() == original
    assert not (tmp_path / "service.db.migration").exists()


@pytest.mark.parametrize("other", ["cli", "file"])
def test_direct_environment_password_conflicts(
    binary, tmp_path, test_environment, other
):
    secret = tmp_path / "password"
    secret.write_text(KEY)
    if os.name != "nt":
        secret.chmod(0o600)
    option = (
        ["--database-password", KEY]
        if other == "cli"
        else ["--database-password-file", str(secret)]
    )
    code, output = command(
        binary,
        tmp_path,
        test_environment,
        "discovery-service",
        "--database",
        str(tmp_path / "new.db"),
        *option,
        env={"ASCII_CHAT_DATABASE_PASSWORD": SECRET_CANARY},
    )
    assert code
    assert b"one discovery database password source" in output
    assert SECRET_CANARY.encode() not in output
    assert not (tmp_path / "new.db").exists()


def test_direct_environment_password_migrates(binary, tmp_path, test_environment):
    source = tmp_path / "service.db"
    shutil.copyfile(FIXTURES / "legacy-plaintext.db", source)
    code, output = command(
        binary,
        tmp_path,
        test_environment,
        "discovery-service",
        "--database",
        str(source),
        "--database-migrate",
        env={"ASCII_CHAT_DATABASE_PASSWORD": KEY},
    )
    assert code == 0, output
    assert KEY.encode() not in output
    assert not source.read_bytes().startswith(b"SQLite format 3\0")


@pytest.mark.skipif(os.name == "nt", reason="requires a Unix pseudo-terminal")
def test_cli_password_warns_in_terminal(binary, tmp_path, test_environment):
    import pty

    source = tmp_path / "service.db"
    shutil.copyfile(FIXTURES / "legacy-plaintext.db", source)
    master, slave = pty.openpty()
    try:
        result = subprocess.run(
            [
                str(binary),
                "--log-level",
                "dev",
                "discovery-service",
                "--database",
                str(source),
                "--database-migrate",
                "--database-password",
                KEY,
            ],
            cwd=tmp_path,
            env=test_environment,
            stdin=slave,
            capture_output=True,
            timeout=25,
        )
    finally:
        os.close(master)
        os.close(slave)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output
    assert b"shell history" in output
    assert b"ASCII_CHAT_DATABASE_PASSWORD" in output
    assert KEY.encode() not in output


@pytest.mark.parametrize("relative_path", ["config.toml", "nested/config.toml"])
def test_generated_configuration_omits_database_secrets(
    binary, tmp_path, test_environment, relative_path
):
    output_file = tmp_path / relative_path
    code, output = command(
        binary,
        tmp_path,
        test_environment,
        "--config-create",
        "toml",
        str(output_file),
    )
    assert code == 0, output
    generated = output_file.read_bytes()
    assert b"database_password =" not in generated
    assert b"database_migrate =" not in generated


@pytest.mark.parametrize(
    "key", ["lowercasecanary", "Ab1!x", "Ab1!" + "x" * 253, "Foo Bar!12345"]
)
def test_invalid_password_does_not_touch_database(
    binary, tmp_path, test_environment, key
):
    path = tmp_path / "new.db"
    code, output = command(
        binary,
        tmp_path,
        test_environment,
        "discovery-service",
        "--database",
        str(path),
        "--database-password",
        key,
        "--database-migrate",
    )
    assert code
    assert b"password" in output.lower()
    assert key.encode() not in output
    assert not path.exists()


@pytest.mark.parametrize("classes", range(16), ids=lambda mask: f"classes-{mask:04b}")
def test_cli_enforces_each_password_class_combination(
    binary, tmp_path, test_environment, classes
):
    # Four distinct code points per class. Repeat the selection to satisfy
    # the length rule independently of the class mask.
    samples = ("ABCD", "wxyz", "1234", "!@#$")
    selected = "".join(
        sample for bit, sample in enumerate(samples) if classes & (1 << bit)
    )
    key = selected * 3
    valid = classes in {0b0111, 0b1011, 0b1101, 0b1110, 0b1111, 0b1100}
    source = tmp_path / "service.db"
    shutil.copyfile(FIXTURES / "legacy-plaintext.db", source)
    original = source.read_bytes()
    code, output = command(
        binary,
        tmp_path,
        test_environment,
        "discovery-service",
        "--database",
        str(source),
        f"--database-password={key}",
        "--database-migrate",
    )
    if key:
        assert key.encode() not in output
    assert (code == 0) is valid, output
    if valid:
        assert not source.read_bytes().startswith(b"SQLite format 3\0")
    else:
        assert source.read_bytes() == original
        if classes:
            assert b"at least three" in output


@pytest.mark.parametrize("length", [11, 12, 256, 257])
def test_cli_password_counts_code_points(binary, tmp_path, test_environment, length):
    key = "Éé١" + "字" * (length - 3)
    source = tmp_path / "service.db"
    shutil.copyfile(FIXTURES / "legacy-plaintext.db", source)
    original = source.read_bytes()
    code, output = command(
        binary,
        tmp_path,
        test_environment,
        "discovery-service",
        "--database",
        str(source),
        f"--database-password={key}",
        "--database-migrate",
    )
    assert key.encode() not in output
    if length in (12, 256):
        assert code == 0, output
        assert not source.read_bytes().startswith(b"SQLite format 3\0")
    else:
        assert code
        assert b"12 to 256 Unicode code points" in output
        assert source.read_bytes() == original


@pytest.mark.parametrize(
    ("suffix", "diagnostic"),
    [
        (b"\xe2\x82", b"well-formed UTF-8"),
        (b"\xc0\xaf", b"well-formed UTF-8"),
        (b"\xed\xa0\x80", b"well-formed UTF-8"),
        (b"\xf4\x90\x80\x80", b"well-formed UTF-8"),
        (b"\x00", b"cannot contain NUL"),
        (b"\t", b"cannot contain NUL"),
        ("\u00a0".encode(), b"cannot contain NUL"),
    ],
)
def test_malformed_password_file_is_rejected_without_leakage(
    binary, tmp_path, test_environment, suffix, diagnostic
):
    secret = tmp_path / "private-password"
    secret.write_bytes(SECRET_CANARY.encode() + suffix)
    if os.name != "nt":
        secret.chmod(0o600)
    source = tmp_path / "new.db"
    # The password error must take precedence over startup or bind failures.
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        code, output = command(
            binary,
            tmp_path,
            test_environment,
            "discovery-service",
            "127.0.0.1",
            "--port",
            str(listener.getsockname()[1]),
            "--database",
            str(source),
            "--database-password-file",
            str(secret),
        )
    assert code
    assert diagnostic in output
    assert b"Discovery Service (acds) starting" not in output
    assert SECRET_CANARY.encode() not in output
    assert not source.exists()


@pytest.mark.parametrize("provision_from_file", [False, True])
def test_cli_migrates_with_unicode_key_through_both_provisioning_paths(
    binary, tmp_path, test_environment, provision_from_file
):
    key = "-Écho!7Password"
    source = tmp_path / "service.db"
    shutil.copyfile(FIXTURES / "legacy-plaintext.db", source)
    args = ["discovery-service", "--database", str(source), "--database-migrate"]
    test_environment = {**test_environment, "ASCII_CHAT_NO_CHECK_UPDATE": "0"}
    secret = tmp_path / "secret"
    secret.write_bytes(key.encode() + b"\r\n")
    if os.name != "nt":
        secret.chmod(0o600)
    key_path_env = {"ASCII_CHAT_DATABASE_PASSWORD_FILE": str(secret)}
    password_arg = [f"--database-password={key}"]
    code, output = command(
        binary,
        tmp_path,
        test_environment,
        *args,
        *([] if provision_from_file else password_arg),
        env=key_path_env if provision_from_file else None,
    )
    assert code == 0, output
    assert key.encode() not in output
    assert b"Checking for updates" not in output
    assert b"fixture-storage-canary" not in source.read_bytes()
    with sqlite3.connect(source) as stock:
        with pytest.raises(sqlite3.DatabaseError):
            stock.execute("SELECT * FROM sqlite_schema").fetchall()

    original = source.read_bytes()
    recovery = source.with_name(source.name + ".migration")
    for diagnostic in (
        b".migration directory already exists",
        b"plaintext or legacy ChaCha20 discovery database",
    ):
        code, output = command(
            binary,
            tmp_path,
            test_environment,
            *args,
            *([] if provision_from_file else password_arg),
            env=key_path_env if provision_from_file else None,
        )
        assert code
        assert diagnostic in output
        assert key.encode() not in output
        assert source.read_bytes() == original
        if recovery.exists():
            recovery.rename(tmp_path / "verified-recovery")
    assert not recovery.exists()


def test_duplicate_or_wrong_cli_password_never_reaches_diagnostics(
    binary, tmp_path, test_environment
):
    source = tmp_path / "service.db"
    shutil.copyfile(FIXTURES / "xchacha20-encrypted.db", source)
    original = source.read_bytes()
    args = ["discovery-service", "--database", str(source), "--status-screen=false"]
    for options in (
        [],
        [f"--database-password={SECRET_CANARY}"],
        ["--database-password", f"--database-password={SECRET_CANARY}"],
    ):
        code, output = command(binary, tmp_path, test_environment, *args, *options)
        assert code
        assert SECRET_CANARY.encode() not in output
        assert KEY.encode() not in output
        assert source.read_bytes() == original


def test_database_password_is_redacted_after_option_delimiter(
    binary, tmp_path, test_environment
):
    _, output = command(
        binary,
        tmp_path,
        test_environment,
        "server",
        "--help",
        "--",
        f"--database-password={SECRET_CANARY}",
    )
    assert SECRET_CANARY.encode() not in output
