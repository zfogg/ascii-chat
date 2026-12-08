import os
import shutil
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

    # An already encrypted database must not enter the plaintext migration path.
    original = source.read_bytes()
    code, output = command(
        binary,
        tmp_path,
        test_environment,
        *args,
        *(password_arg if provision_from_file else []),
        env=None if provision_from_file else key_path_env,
    )
    assert code
    assert b"existing plaintext discovery database" in output
    assert key.encode() not in output
    assert source.read_bytes() == original


def test_duplicate_or_wrong_cli_password_never_reaches_diagnostics(
    binary, tmp_path, test_environment
):
    source = tmp_path / "service.db"
    shutil.copyfile(FIXTURES / "legacy-encrypted.db", source)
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
