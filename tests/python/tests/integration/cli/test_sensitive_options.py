"""Verify sensitive CLI and environment input before starting a network mode."""

import os
import shutil
import subprocess
import tempfile
from subprocess import Popen

import pytest

from ascii_chat_tests.cli import cli_command


_TOOL_ENVIRONMENT = os.environ.copy()


def run_options(binary, environment, *args):
    return subprocess.run(
        cli_command(binary, *args, "--show-capabilities"),
        env=environment,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=20,
    )


@pytest.mark.integration
@pytest.mark.parametrize("environment", [False, True], ids=["flags", "environment"])
def test_password_and_turn_files(binary, tmp_path, test_environment, environment):
    files = {}
    for name, value in {
        "password": "fixture-acip-passphrase",
        "turn-username": "fixture-user",
        "turn-credential": "turn-passphrase",
        "turn-secret": "fixture-turn-secret",
    }.items():
        file = tmp_path / f"{name}.txt"
        file.write_bytes(f"{value}\r\n".encode())
        files[name] = file

    args = ["server"]
    for name, path in files.items():
        if environment:
            test_environment["ASCII_CHAT_" + name.upper().replace("-", "_")] = str(path)
        else:
            args.extend([f"--{name}", str(path)])
    result = run_options(binary, test_environment, *args)
    assert result.returncode == 0, result.stderr

    files["turn-secret"].write_text("", encoding="utf-8")
    result = run_options(binary, test_environment, *args)
    assert result.returncode != 0
    assert "Secret must be nonempty" in result.stdout + result.stderr


@pytest.mark.integration
def test_password_flag_overrides_invalid_environment_file(
    binary, tmp_path, test_environment
):
    password = tmp_path / "password.txt"
    password.write_text("short\n", encoding="utf-8")
    test_environment["ASCII_CHAT_PASSWORD"] = str(password)
    result = run_options(binary, test_environment, "server")
    assert result.returncode != 0
    assert "Password too short" in result.stdout + result.stderr

    result = run_options(
        binary, test_environment, "server", "--password", "fixture-override-password"
    )
    assert result.returncode == 0, result.stderr


@pytest.mark.integration
@pytest.mark.parametrize("source", ["flag", "environment"])
def test_encrypted_ssh_identity_input(binary, tmp_path, test_environment, source):
    ssh_keygen = shutil.which("ssh-keygen")
    if not ssh_keygen:
        pytest.skip("ssh-keygen is required to generate a test key")
    key_file = tmp_path / "identity"
    passphrase = "fixture-ssh-passphrase"
    subprocess.run(
        [ssh_keygen, "-q", "-t", "ed25519", "-N", passphrase, "-f", str(key_file)],
        capture_output=True,
        check=True,
        timeout=20,
    )
    password_file = tmp_path / "ssh-passphrase"
    password_file.write_text(passphrase + "\n", encoding="utf-8")
    inline = key_file.read_text(encoding="utf-8").rstrip("\r\n")
    test_environment["ASCII_CHAT_KEY_PASSWORD"] = str(password_file)
    args = ["server"]
    if source == "environment":
        test_environment["ASCII_CHAT_KEY"] = inline
    else:
        args.extend(["--key", inline, "--key", str(key_file)])

    result = run_options(binary, test_environment, *args)
    assert result.returncode == 0, result.stderr
    password_file.write_text("fixture-wrong-passphrase", encoding="utf-8")
    result = run_options(binary, test_environment, *args)
    assert result.returncode != 0
    output = result.stdout + result.stderr
    assert "fixture-wrong-passphrase" not in output
    assert "BEGIN OPENSSH PRIVATE KEY" not in output


@pytest.mark.integration
def test_encrypted_openpgp_identity_environment(binary, tmp_path, test_environment):
    gpg = shutil.which("gpg")
    if not gpg:
        pytest.skip("GnuPG is required to generate a test key")
    passphrase = "fixture-openpgp-passphrase"
    user = "ascii-chat TLS test <test@example.invalid>"
    key_file = tmp_path / "identity.asc"
    # GnuPG's agent socket can exceed the platform path limit under pytest's
    # nested temporary directories.
    with tempfile.TemporaryDirectory(
        prefix="ac-gpg-", ignore_cleanup_errors=True
    ) as home:

        def run_gpg(args):
            # GnuPG has an explicit temporary homedir. Its Windows agent still
            # derives a socket path from the environment outside that homedir.
            with Popen(
                args,
                env=_TOOL_ENVIRONMENT,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
            ) as process:
                try:
                    output, errors = process.communicate(timeout=25)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.communicate()
                    raise
                assert process.returncode == 0, errors.decode(errors="replace")
                return output

        command = [
            gpg,
            "--homedir",
            home,
            "--batch",
            "--yes",
            "--pinentry-mode",
            "loopback",
            "--passphrase",
            passphrase,
        ]
        try:
            run_gpg([*command, "--quick-generate-key", user, "ed25519", "sign", "0"])
            key_file.write_bytes(
                run_gpg([*command, "--armor", "--export-secret-keys", user])
            )
        finally:
            gpgconf = shutil.which("gpgconf")
            if gpgconf:
                run_gpg([gpgconf, "--homedir", home, "--kill", "gpg-agent"])
    key_file.chmod(0o600)
    password_file = tmp_path / "gpg-passphrase"
    password_file.write_text(passphrase + "\n", encoding="utf-8")
    test_environment["ASCII_CHAT_KEY_PASSWORD"] = str(password_file)
    test_environment["ASCII_CHAT_KEY"] = key_file.read_text(encoding="utf-8").rstrip()

    result = run_options(binary, test_environment, "server")
    assert result.returncode == 0, result.stderr
    test_environment["ASCII_CHAT_KEY"] = str(key_file)
    result = run_options(binary, test_environment, "server")
    assert result.returncode == 0, result.stderr
