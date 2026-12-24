"""Regression coverage for discovery-owned session creation and rendering."""

import base64
import time

import pytest
from ascii_chat_tests.patterns import require_match
from ascii_chat_tests.performance import assert_frame_rate
from ascii_chat_tests.process import Service, free_port


pytestmark = [pytest.mark.integration, pytest.mark.network]
WIDTH = 40
HEIGHT = 12


def _rendered_rows(service):
    return [
        row for row in service.output.read_bytes().splitlines() if len(row) == WIDTH
    ]


def _wait_for_mixed_rows(service, minimum=HEIGHT, timeout=20):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        rows = (row.partition(b"|") for row in _rendered_rows(service))
        if (
            sum(
                bool(sep and left.strip() and right.strip())
                for left, sep, right in rows
            )
            >= minimum
        ):
            return
        if service.process.poll() is not None:
            raise AssertionError(
                f"{service.log.name} exited before rendering ASCII art"
            )
        time.sleep(0.05)
    raise AssertionError(
        f"{service.log.name} did not render {minimum} mixed ASCII rows"
    )


@pytest.fixture
def discovery_host(binary, tmp_path):
    identity = tmp_path / "identity"
    identity.write_bytes(
        bytes.fromhex(
            "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60"
            "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"
        )
    )
    public_key = tmp_path / "identity.pub"
    blob = b"\x00\x00\x00\x0bssh-ed25519\x00\x00\x00\x20" + identity.read_bytes()[-32:]
    public_key.write_bytes(b"ssh-ed25519 " + base64.b64encode(blob) + b"\n")
    services = []
    try:
        acds_port, websocket_port, host_port = (free_port(), free_port(), free_port())
        env = {
            "ASCII_CHAT_QUESTION_PROMPT_RESPONSE": "y;y;y",
            "ASCII_CHAT_INSECURE_NO_HOST_IDENTITY_CHECK": "1",
        }
        acds = Service(
            binary,
            tmp_path,
            "acds",
            "discovery-service",
            [
                "127.0.0.1",
                "--key",
                str(identity),
                "--port",
                str(acds_port),
                "--websocket-port",
                str(websocket_port),
                "--database-password",
                "FixtureOnly!7ChaCha",
                "--database",
                str(tmp_path / "acds.db"),
                "--status-screen=false",
            ],
            env,
        )
        services.append(acds)
        acds.wait_for("Server accepting connections")

        common = [
            "--discovery-service-key",
            str(public_key),
            "--discovery-service",
            "127.0.0.1",
            "--discovery-service-port",
            str(acds_port),
            "--audio=false",
            "--width",
            str(WIDTH),
            "--height",
            str(HEIGHT),
            "--renderer",
            "luminance",
            "--color-mode",
            "none",
            "--strip-ansi",
            "--splash-screen=false",
            "--webrtc-skip-stun",
            "--webrtc-disable-turn",
            "--fps",
            "60",
        ]
        # No explicit mode means discovery mode. It creates the share code.
        host = Service(
            binary,
            tmp_path,
            "host",
            "--test-pattern",
            common + ["--port", str(host_port)],
            env,
            log_level="info",
        )
        services.append(host)
        host.wait_for("Session created:", timeout=25)
        host.wait_for("Using user-specified FPS: 60")
        session = require_match(
            r"Session created: ([a-z]+-[a-z]+-[a-z]+)", host.text()
        )[1]

        client = Service(
            binary,
            tmp_path,
            "client",
            session,
            common + ["--test-pattern"],
            env,
            log_level="info",
        )
        services.append(client)
        client.wait_for("WebRTC Media Channel ACTIVE", timeout=35)
        client.wait_for("Using user-specified FPS: 60")
        yield host, client
    finally:
        failures = []
        for service in reversed(services):
            try:
                service.stop()
            except Exception as error:
                failures.append(error)
        if failures:
            raise AssertionError(
                "Discovery cleanup failed: " + "; ".join(map(str, failures))
            )


def test_discovery_session_is_owned_by_discovery_mode(discovery_host):
    host, client = discovery_host
    _wait_for_mixed_rows(host)
    _wait_for_mixed_rows(client)


@pytest.mark.performance
def test_discovery_host_frame_rate(discovery_host):
    host, _ = discovery_host
    _wait_for_mixed_rows(host)
    before = len(_rendered_rows(host))
    started = time.monotonic()
    time.sleep(5)
    after = len(_rendered_rows(host))
    assert_frame_rate((after - before) // HEIGHT, time.monotonic() - started, 50)


def test_server_mode_does_not_create_or_announce_session(binary, tmp_path):
    service = Service(
        binary,
        tmp_path,
        "server",
        "server",
        [
            "127.0.0.1",
            "--port",
            str(free_port()),
            "--status-screen=false",
        ],
    )
    try:
        service.wait_for("Server accepting connections")
        time.sleep(2)
        output = service.text()
        assert "SESSION READY" not in output
        assert "Session String:" not in output
        assert "Session created:" not in output
    finally:
        service.stop()
