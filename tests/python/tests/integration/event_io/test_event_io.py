import pytest

"""Native event backend interoperability and slow-peer isolation checks."""

from ascii_chat_tests.cli import run_cli
from ascii_chat_tests.cli import clean_environment
from ascii_chat_tests.cli import logs_for_test
import os

import base64
import socket
import struct

from ascii_chat_tests.protocol import crc32c, version_packet
from ascii_chat_tests.process import check_client, free_port, running, server_options


pytestmark = [pytest.mark.integration, pytest.mark.network]


def reject_client(binary, directory, destination, name, extra):
    env = clean_environment()
    env.update(
        CLAUDECODE="1",
        HOME=str(directory),
        USERPROFILE=str(directory),
        APPDATA=str(directory),
        XDG_CONFIG_HOME=str(directory),
    )
    log = directory / (name + ".log")
    result = run_cli(
        str(binary),
        "--log-file",
        str(log),
        "client",
        destination,
        "--test-pattern",
        "--audio=false",
        "--snapshot",
        "--snapshot-delay",
        "0",
        "--width",
        "40",
        "--height",
        "12",
        "--splash-screen=false",
        "--reconnect-attempts",
        "0",
        *extra,
        cwd=directory,
        env=env,
        capture_output=True,
        timeout=20,
    )
    generated = logs_for_test(
        os.environ.get("PYTEST_CURRENT_TEST", "").split(" ", 1)[0]
    )
    log = generated[-1] if generated else log
    text = log.read_text(encoding="utf-8", errors="replace")
    assert result.returncode != 0 and not result.stdout.strip(), (
        f"{name}: exit={result.returncode}, stdout={result.stdout[-3000:]!r}, "
        f"stderr={result.stderr[-3000:]!r}"
    )
    assert "CLIENT_CONNECTION_RUNNING" not in text, (
        f"{name}: rejected peer became active"
    )
    assert "CLIENT_CONNECTION_RELEASED" in text, (
        f"{name}: failed startup retained its owner"
    )


def send_packet(peer, kind, payload):
    peer.sendall(
        struct.pack("!QHIII", 0xA5C11C4A1, kind, len(payload), crc32c(payload), 0)
        + payload
    )


def receive_packet(peer):
    def exact(length):
        data = b""
        while len(data) < length:
            part = peer.recv(length - len(data))
            if not part:
                raise AssertionError("Handshake closed before its response")
            data += part
        return data

    magic, kind, length, crc, _ = struct.unpack("!QHIII", exact(22))
    payload = exact(length)
    assert magic == 0xA5C11C4A1 and crc32c(payload) == crc
    return kind, payload


@pytest.mark.parametrize("legacy_version", [True, False], ids=["v2", "old-cipher"])
def test_incompatible_acip_peer_gets_protocol_error(binary, tmp_path, legacy_version):
    port, ws_port = free_port(), free_port()
    with running(
        binary, tmp_path, "protocol-mismatch", "server", server_options(port, ws_port)
    ) as server:
        server.wait_for("TCP event backend:")
        with socket.create_connection(("127.0.0.1", port), timeout=5) as peer:
            version = version_packet(binary, encryption=3)
            if legacy_version:
                version = struct.pack("!HHH", 2, 4, 0) + version[6:]
            send_packet(peer, 1, version)
            if not legacy_version:
                assert receive_packet(peer)[0] == 1
                # A peer claiming v3 but supporting only the v2 cipher.
                send_packet(peer, 1100, struct.pack("!HHHBBBB", 1, 1, 1, 1, 1, 1, 0))
            kind, payload = receive_packet(peer)
            assert kind == 2003
            code, length = struct.unpack("!II", payload[:8])
            assert code == 44  # ERROR_NETWORK_PROTOCOL
            assert length == len(payload) - 8
            assert b"protocol" in payload[8:].lower()


def legacy_identity_handshake(binary, port):
    with socket.create_connection(("127.0.0.1", port), timeout=5) as peer:
        send_packet(peer, 1, version_packet(binary, encryption=3))
        assert receive_packet(peer)[0] == 1
        send_packet(peer, 1100, struct.pack("!HHHBBBB", 1, 1, 2, 1, 1, 2, 1))
        assert receive_packet(peer)[0] == 1101
        # RFC 7748 X25519 public key: the legacy client sends this without HELLO.
        key = bytes.fromhex(
            "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a"
        )
        send_packet(peer, 1103, key)
        assert receive_packet(peer)[0] == 1102
        # The retained response must advance the handshake, not wait for a resend.
        assert receive_packet(peer)[0] in (1104, 1108)


def idle_rate_limit(binary, directory):
    port, ws_port = free_port(), free_port()
    with running(
        binary, directory, "idle-limit", "server", server_options(port, ws_port)
    ) as server:
        server.wait_for("TCP event backend:")
        peers = []
        rejected = 0
        try:
            for _ in range(90):
                peer = socket.create_connection(("127.0.0.1", port), timeout=5)
                peers.append(peer)
                peer.settimeout(0.1)
                try:
                    # Rejections carry an ACIP error packet before the socket closes.
                    if peer.recv(1, socket.MSG_PEEK):
                        kind, payload = receive_packet(peer)
                        assert kind == 2003 and len(payload) >= 8, (kind, payload)
                        code, length = struct.unpack("!II", payload[:8])
                        assert code != 0 and length == len(payload) - 8, payload
                    rejected += 1
                except ConnectionResetError:
                    rejected += 1
                except socket.timeout:
                    pass
            assert rejected >= 10, (
                f"Idle connections bypassed rate limit: {rejected} rejected"
            )
        finally:
            for peer in peers:
                peer.close()


def test_video_upload_generation_discards_late_frames(binary, tmp_path):
    port, ws_port = free_port(), free_port()
    settings = server_options(port, ws_port) + [
        "--no-encrypt",
        "--no-auth",
    ]
    video = struct.pack("!I", 1)
    capabilities = bytearray(168)
    struct.pack_into("!IIIIHH", capabilities, 0, 0x80000000, 3, 0xFFFFFF, 0, 80, 24)
    struct.pack_into("!I", capabilities, 85, 1)
    struct.pack_into("!I", capabilities, 89, 1)
    capabilities[157] = 15

    def receive(peer, expected):
        for _ in range(120):
            kind, data = receive_packet(peer)
            if kind == expected:
                return data
            assert kind != 2003, data
        raise AssertionError(f"Server did not send packet {expected}")

    def upload(peer, generation, width):
        rgb = bytes([128]) * (width * 12 * 3)
        header = struct.pack("!IIIIII", width, 12, 1, 0, 0, generation)
        send_packet(peer, 3001, header + rgb)

    with running(
        binary, tmp_path, "upload-generation", "server", settings, log_level="dev"
    ) as server:
        server.wait_for("TCP event backend:")
        with socket.create_connection(("127.0.0.1", port), timeout=5) as peer:
            send_packet(peer, 1, version_packet(binary))
            receive(peer, 1)
            receive(peer, 5008)
            send_packet(peer, 5000, capabilities)
            send_packet(peer, 5005, video)
            width, height, _, generation = struct.unpack("!IIII", receive(peer, 5009))
            assert width and height and generation
            upload(peer, 0, 20)
            upload(peer, generation, 24)
            server.wait_for("width=24 height=12")
            upload(peer, 0, 28)
            send_packet(peer, 5006, video)
            width, height, fit, reset = struct.unpack("!IIII", receive(peer, 5009))
            assert (width, height, fit) == (0, 0, 0)
            assert reset > generation
            upload(peer, generation, 32)
            send_packet(peer, 5005, video)
            upload(peer, generation, 36)
            upload(peer, reset, 40)
            send_packet(peer, 5001, b"")
            receive(peer, 5002)
            server.wait_for("width=40 height=12")
            callbacks = [
                line
                for line in server.text().splitlines()
                if "CALLBACK_IMAGE_FRAME:" in line
            ]
            assert [line.split("width=", 1)[1].split()[0] for line in callbacks] == [
                "24",
                "40",
            ]


def test_event_io(binary, tmp_path):
    directory = tmp_path
    print(f"Event I/O logs: {directory}", flush=True)
    idle_rate_limit(binary, directory)
    port, ws_port = free_port(), free_port()
    with running(
        binary, directory, "server", "server", server_options(port, ws_port)
    ) as server:
        server.wait_for("TCP event backend:")
        # A peer that never finishes its header must not occupy the event loop
        # or prevent a complete encrypted handshake and media exchange.
        stalled = []
        try:
            for _ in range(24):
                peer = socket.create_connection(("127.0.0.1", port), timeout=5)
                peer.sendall(b"\x00")
                stalled.append(peer)
            for attempt in range(3):
                check_client(
                    binary, directory, f"127.0.0.1:{port}", f"encrypted-{attempt}"
                )
        finally:
            for peer in stalled:
                peer.close()
        check_client(binary, directory, f"ws://127.0.0.1:{ws_port}", "websocket")
    if "Server shutdown complete" not in server.text():
        raise AssertionError("Event server did not finish shutdown")
    for name, options in [
        ("password", ["--password", "event-test-password"]),
        ("plaintext", ["--no-encrypt", "--no-auth"]),
    ]:
        port, ws_port = free_port(), free_port()
        with running(
            binary, directory, name, "server", server_options(port, ws_port) + options
        ) as server:
            server.wait_for("TCP event backend:")
            check_client(
                binary, directory, f"127.0.0.1:{port}", name + "-client", options
            )
            check_client(
                binary,
                directory,
                f"ws://127.0.0.1:{ws_port}",
                name + "-ws-client",
                options,
            )
            if name == "password":
                for protocol, endpoint in [
                    ("tcp", f"127.0.0.1:{port}"),
                    ("ws", f"ws://127.0.0.1:{ws_port}"),
                ]:
                    reject_client(
                        binary,
                        directory,
                        endpoint,
                        f"password-rejected-{protocol}",
                        ["--password", "wrong-password"],
                    )
                    check_client(
                        binary,
                        directory,
                        endpoint,
                        f"password-recovered-{protocol}",
                        options,
                    )
    # Public RFC 8032 test vector, used only as a local fixture.
    public = bytes.fromhex(
        "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"
    )
    identity = directory / "server-identity"
    seed = bytes.fromhex(
        "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60"
    )
    pinned = directory / "server-identity.pub"
    wire = b"\x00\x00\x00\x0bssh-ed25519\x00\x00\x00\x20" + public

    def field(value):
        return struct.pack("!I", len(value)) + value

    private = (
        struct.pack("!II", 1, 1)
        + field(b"ssh-ed25519")
        + field(public)
        + field(seed + public)
        + field(b"")
    )
    private += bytes(range(1, 9 - len(private) % 8))
    key = (
        b"openssh-key-v1\x00"
        + field(b"none")
        + field(b"none")
        + field(b"")
        + struct.pack("!I", 1)
    )
    key += field(wire) + field(private)
    encoded = base64.b64encode(key).decode()
    identity.write_text(
        "-----BEGIN OPENSSH PRIVATE KEY-----\n"
        + "\n".join(encoded[i : i + 70] for i in range(0, len(encoded), 70))
        + "\n-----END OPENSSH PRIVATE KEY-----\n"
    )
    identity.chmod(0o600)
    pinned.write_text(
        "ssh-ed25519 " + base64.b64encode(wire).decode() + " event-test\n"
    )
    port, ws_port = free_port(), free_port()
    # Seed trust for the fixture identity so Release does not need a TOFU prompt.
    config = directory / "ascii-chat"
    config.mkdir(exist_ok=True)
    known_hosts = config / "known_hosts"
    known_hosts.write_text(
        f"127.0.0.1:{port} x25519 {public.hex()} ascii-chat\n"
        + f"127.0.0.1:{ws_port} x25519 {public.hex()} ascii-chat\n"
    )
    known_hosts.chmod(0o600)
    with running(
        binary,
        directory,
        "identity",
        "server",
        server_options(port, ws_port) + ["--key", str(identity)],
    ) as server:
        server.wait_for("TCP event backend:")
        legacy_identity_handshake(binary, port)
        check_client(
            binary,
            directory,
            f"127.0.0.1:{port}",
            "pinned-client",
            ["--server-key", str(pinned)],
        )
        check_client(
            binary,
            directory,
            f"ws://127.0.0.1:{ws_port}",
            "pinned-ws-client",
            ["--server-key", str(pinned)],
        )
    port, ws_port = free_port(), free_port()
    with known_hosts.open("a") as trust:
        trust.write(
            f"127.0.0.1:{port} x25519 {public.hex()} ascii-chat\n"
            + f"127.0.0.1:{ws_port} x25519 {public.hex()} ascii-chat\n"
        )
    with running(
        binary,
        directory,
        "whitelist",
        "server",
        server_options(port, ws_port)
        + ["--key", str(identity), "--client-keys", str(pinned)],
    ) as server:
        server.wait_for("TCP event backend:")
        for protocol, endpoint in [
            ("tcp", f"127.0.0.1:{port}"),
            ("ws", f"ws://127.0.0.1:{ws_port}"),
        ]:
            reject_client(
                binary,
                directory,
                endpoint,
                f"whitelist-rejected-{protocol}",
                ["--server-key", str(pinned)],
            )
            check_client(
                binary,
                directory,
                endpoint,
                f"whitelist-accepted-{protocol}",
                ["--key", str(identity), "--server-key", str(pinned)],
            )
    print(
        "PASS: stalled peers, crypto modes, automatic copy avoidance, WebSocket, reconnects, shutdown",
        flush=True,
    )
