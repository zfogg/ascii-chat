"""Loopback server startup, discovery policy, media clients, and cleanup."""

import base64
import contextlib
import json
import re
from ascii_chat_tests.discovery_database import discovery_rows
import time
import urllib.request

import pytest
from ascii_chat_tests.process import check_client, free_port, server_options

pytestmark = [pytest.mark.integration, pytest.mark.network]


def check_server(
    binary,
    directory,
    service_factory,
    name,
    extra,
    expected,
    clients=False,
    before_stop=None,
):
    tcp_port, ws_port = free_port(), free_port()
    with service_factory(
        name, "server", server_options(tcp_port, ws_port) + extra
    ) as service:
        service.wait_for("Server accepting connections")
        for message in expected:
            service.wait_for(message)
        with urllib.request.urlopen(
            f"http://127.0.0.1:{ws_port}/health", timeout=3
        ) as response:
            assert json.load(response)["status"] == "ok"
        if clients:
            check_client(binary, directory, f"127.0.0.1:{tcp_port}", "tcp-pattern")
            check_client(binary, directory, f"ws://127.0.0.1:{ws_port}", "ws-pattern")
        if before_stop:
            before_stop()
    assert "Server shutdown complete" in service.text()


def test_basic_server_and_media_clients(binary, tmp_path, service_factory):
    check_server(
        binary,
        tmp_path,
        service_factory,
        "basic",
        [],
        ["ACDS registration disabled"],
        clients=True,
    )


@pytest.mark.parametrize(
    "password,expected",
    [(False, "Cannot create ACDS session"), (True, "Failed to connect to ACDS server")],
)
def test_discovery_unavailable(binary, tmp_path, service_factory, password, expected):
    discovery = [
        "--discovery",
        "--discovery-service",
        "127.0.0.1",
        "--discovery-service-port",
        str(free_port()),
    ]
    if password:
        discovery += ["--password", "test-password"]
    check_server(
        binary, tmp_path, service_factory, "unavailable", discovery, [expected]
    )


@contextlib.contextmanager
def local_discovery_service(tmp_path, service_factory):
    # Public Ed25519 test vector, used only by this local fixture.
    identity = tmp_path / "acds-test-key"
    identity.write_bytes(
        bytes.fromhex(
            "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60"
            "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"
        )
    )
    public_key = tmp_path / "acds-test-key.pub"
    blob = b"\x00\x00\x00\x0bssh-ed25519\x00\x00\x00\x20" + identity.read_bytes()[-32:]
    public_key.write_bytes(b"ssh-ed25519 " + base64.b64encode(blob) + b"\n")
    acds_port, acds_ws = free_port(), free_port()
    with service_factory(
        "acds",
        "discovery-service",
        [
            "--key",
            str(identity),
            "--port",
            str(acds_port),
            "--websocket-port",
            str(acds_ws),
            "--database-password",
            "FixtureOnly!7ChaCha",
            "--database",
            str(tmp_path / "acds.db"),
            "--status-screen=false",
        ],
    ) as acds:
        acds.wait_for("Server accepting connections")
        yield acds, acds_port, public_key


@pytest.mark.parametrize("public", [False, True])
def test_discovery_privacy_and_host_join(binary, tmp_path, service_factory, public):
    with local_discovery_service(tmp_path, service_factory) as (
        acds,
        acds_port,
        public_key,
    ):
        discovery = [
            "--discovery",
            "--discovery-service-key",
            str(public_key),
            "--discovery-service",
            "127.0.0.1",
            "--discovery-service-port",
            str(acds_port),
            "--stun-servers",
            "stun:127.0.0.1:9",
        ]
        auth = (
            [
                "--discovery-expose-ip",
                "--turn-servers",
                "turn:127.0.0.1:9",
                "--turn-username",
                "test",
                "--turn-credential",
                "test",
            ]
            if public
            else ["--password", "test-password"]
        )

        def verify_and_stop_acds():
            path = tmp_path / "acds.db"
            rows = discovery_rows(
                binary, path, "SELECT has_password, expose_ip_publicly FROM sessions"
            )
            assert rows == ([["0", "1"]] if public else [["1", "0"]])
            deadline = time.monotonic() + 20
            participants_sql = "SELECT COUNT(*) FROM participants"
            participants = int(discovery_rows(binary, path, participants_sql)[0][0])
            while participants == 0 and time.monotonic() < deadline:
                assert acds.process.poll() is None, (
                    "Discovery service exited before the host joined"
                )
                time.sleep(0.05)
                participants = int(discovery_rows(binary, path, participants_sql)[0][0])
            assert participants == 1
            # The receive thread needs the signaling peer closed before it joins.
            acds.stop()

        check_server(
            binary,
            tmp_path,
            service_factory,
            "server",
            discovery + auth,
            ["Session created:", "ACDS session type: WebRTC"],
            before_stop=verify_and_stop_acds,
        )


def test_implicit_discovery_call_handshakes_before_media(tmp_path, service_factory):
    with local_discovery_service(tmp_path, service_factory) as (
        _,
        acds_port,
        public_key,
    ):
        options = [
            "--discovery-service-key",
            str(public_key),
            "--discovery-service",
            "127.0.0.1",
            "--discovery-service-port",
            str(acds_port),
            "--no-webrtc",
            "--audio=false",
            "--stun-servers",
            "stun:127.0.0.1:9",
            "--width",
            "40",
            "--height",
            "12",
        ]
        with service_factory(
            "host",
            "--test-pattern=1",
            [*options, "--port", str(free_port()), "--discovery-expose-ip"],
        ) as host:
            host.wait_for("Host render thread started")
            invitation = re.search(
                r"Session created: ([a-z]+-[a-z]+-[a-z]+)", host.text()
            )
            assert invitation, host.text()
            with service_factory(
                "guest",
                invitation[1],
                [*options, "--test-pattern=0", "--snapshot", "--snapshot-delay=0"],
            ) as guest:
                guest.wait_for("Discovery decoded video: frames=1")
                assert guest.process.wait(timeout=20) == 0
