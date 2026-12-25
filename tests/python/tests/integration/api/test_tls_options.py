"""Exercise inline PEM, files, and startup validation through the native CLI."""

import json
import shutil
import socket
import ssl
import subprocess
import time
import urllib.error
import urllib.request

import pytest

from ascii_chat_tests.cli import cli_command
from ascii_chat_tests.process import free_port


PASSPHRASE = "fixture-tls-password"


@pytest.fixture(scope="module")
def tls_material(tmp_path_factory):
    openssl = shutil.which("openssl")
    if not openssl:
        pytest.skip("OpenSSL CLI is required to produce a TLS test certificate")
    directory = tmp_path_factory.mktemp("tls-options")
    cert = directory / "server.pem"
    key = directory / "server-key.pem"
    password = directory / "key-password.txt"
    password.write_bytes(f"{PASSPHRASE}\r\n".encode())
    subprocess.run(
        [
            openssl,
            "req",
            "-x509",
            "-newkey",
            "rsa:2048",
            "-days",
            "1",
            "-subj",
            "/CN=127.0.0.1",
            "-addext",
            "subjectAltName=IP:127.0.0.1",
            "-passout",
            f"pass:{PASSPHRASE}",
            "-out",
            str(cert),
            "-keyout",
            str(key),
        ],
        check=True,
        capture_output=True,
        timeout=20,
    )
    return cert, key, password


@pytest.mark.integration
@pytest.mark.network
@pytest.mark.parametrize("source", ["files", "inline", "env-files", "env-inline"])
def test_api_server_tls_inputs(
    binary, test_environment, tmp_path, tls_material, source
):
    cert, key, password = tls_material
    port = free_port()
    args = [
        "api-server",
        "--address",
        "127.0.0.1",
        "--port",
        str(port),
    ]
    inline = source.endswith("inline")
    values = {
        "tls-cert": cert.read_text() if inline else str(cert),
        "tls-key": key.read_text() if inline else str(key),
        "tls-key-password": PASSPHRASE if inline else str(password),
    }
    for name, value in values.items():
        if source.startswith("env"):
            test_environment["ASCII_CHAT_" + name.upper().replace("-", "_")] = value
        else:
            args.extend([f"--{name}", value])
    context = ssl.create_default_context(cafile=str(cert))
    output = tmp_path / "tls-api.log"
    with output.open("wb") as log:
        process = subprocess.Popen(
            cli_command(binary, *args), env=test_environment, stdout=log, stderr=log
        )
        try:
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline and process.poll() is None:
                try:
                    with urllib.request.urlopen(
                        f"https://127.0.0.1:{port}/health", context=context, timeout=1
                    ) as response:
                        assert json.load(response)["service"] == "ascii-chat-api"
                        break
                except urllib.error.URLError, ConnectionResetError:
                    time.sleep(0.1)
            else:
                pytest.fail(output.read_text(encoding="utf-8", errors="replace"))
        finally:
            process.terminate()
            process.wait(timeout=10)


@pytest.mark.integration
@pytest.mark.parametrize(
    ("mode", "flag", "value", "diagnostic"),
    [
        (
            "api-server",
            "--tls-cert",
            "-----BEGIN CERTIFICATE-----\ninvalid\n",
            "--tls-cert",
        ),
        ("api-server", "--tls-key", "missing-private-key.pem", "--tls-key"),
        ("api-server", "--tls-key-password", "short", "Password too short"),
        (
            "client",
            "--tls-ca-cert",
            "-----BEGIN CERTIFICATE-----\ninvalid\n",
            "--tls-ca-cert",
        ),
        ("client", "--tls-ca-file", "missing-ca-cert.pem", "--tls-ca-cert"),
    ],
)
def test_invalid_tls_values_rejected_during_options(
    binary, test_environment, mode, flag, value, diagnostic
):
    result = subprocess.run(
        cli_command(binary, mode, flag, value),
        env=test_environment,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=10,
    )
    output = result.stdout + result.stderr
    assert result.returncode != 0
    assert diagnostic in output
    if flag == "--tls-key-password":
        assert "--tls-key-password short" not in output


@pytest.mark.integration
def test_encrypted_tls_key_rejects_wrong_password(
    binary, test_environment, tls_material
):
    cert, key, _ = tls_material
    result = subprocess.run(
        cli_command(
            binary,
            "api-server",
            "--tls-cert",
            str(cert),
            "--tls-key",
            str(key),
            "--tls-key-password",
            "fixture-wrong-password",
        ),
        env=test_environment,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=10,
    )
    output = result.stdout + result.stderr
    assert result.returncode != 0
    assert "Cannot decode --tls-key" in output
    assert "fixture-wrong-password" not in output


@pytest.mark.integration
@pytest.mark.network
def test_native_quic_trusts_ca_from_flag_and_environment(
    binary, test_environment, tmp_path, tls_material
):
    cert, key, password = tls_material
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as reservation:
        reservation.bind(("127.0.0.1", 0))
        quic_port = reservation.getsockname()[1]
    server_log = tmp_path / "server.log"
    websocket_port = free_port()
    test_environment["ASCII_CHAT_TLS_CERT"] = cert.read_text()
    test_environment["ASCII_CHAT_TLS_KEY"] = key.read_text()
    test_environment["ASCII_CHAT_TLS_KEY_PASSWORD"] = str(password)
    test_environment["ASCII_CHAT_INSECURE_NO_HOST_IDENTITY_CHECK"] = "1"
    command = cli_command(
        binary,
        "server",
        "127.0.0.1",
        "--port",
        str(free_port()),
        "--websocket-port",
        str(websocket_port),
        "--quic-bind-address",
        "127.0.0.1",
        "--quic-port",
        str(quic_port),
        "--password",
        "fixture-acip-passphrase",
        "--status-screen=false",
    )
    with server_log.open("wb") as log:
        server = subprocess.Popen(
            command, env=test_environment, stdout=log, stderr=subprocess.STDOUT
        )
        try:
            deadline = time.monotonic() + 20
            while time.monotonic() < deadline and server.poll() is None:
                if "Server accepting connections" in server_log.read_text(
                    errors="replace"
                ):
                    break
                time.sleep(0.1)
            else:
                pytest.fail(server_log.read_text(errors="replace"))

            context = ssl.create_default_context(cafile=str(cert))
            with socket.create_connection(
                ("127.0.0.1", websocket_port), timeout=3
            ) as sock:
                with context.wrap_socket(
                    sock, server_hostname="127.0.0.1"
                ) as connection:
                    assert connection.getpeercert()

            client_environment = {
                name: value
                for name, value in test_environment.items()
                if not name.startswith("ASCII_CHAT_TLS_")
            }
            client = [
                "client",
                f"quic://127.0.0.1:{quic_port}",
                "--password",
                "fixture-acip-passphrase",
                "--test-pattern",
                "--audio=false",
                "--snapshot",
                "--snapshot-delay",
                "0",
                "--splash-screen=false",
                "--color-mode",
                "none",
                "--reconnect-attempts",
                "0",
            ]
            for extra, environment in [
                (["--tls-ca-cert", cert.read_text()], client_environment),
                ([], {**client_environment, "ASCII_CHAT_TLS_CA_CERT": str(cert)}),
            ]:
                result = subprocess.run(
                    cli_command(binary, *client, *extra),
                    env=environment,
                    capture_output=True,
                    text=True,
                    encoding="utf-8",
                    errors="replace",
                    timeout=25,
                )
                assert result.returncode == 0, result.stderr
                assert result.stdout.strip()
        finally:
            server.terminate()
            server.wait(timeout=10)
