"""Exercise QUIC discovery against a disclosed server endpoint."""

from pathlib import Path as _TestPath
import sys as _test_sys

_test_sys.path.insert(
    0,
    str(
        next(
            p
            for p in _TestPath(__file__).resolve().parents
            if (p / "tests" / "_environment.py").is_file()
        )
        / "tests"
    ),
)
import _environment  # noqa: F401

from pathlib import Path
import base64
import re
import io
import os
import socket
import subprocess
import sys
import tempfile
from ascii_chat_tests.process import Service, free_port


def main():
    if isinstance(sys.stdout, io.TextIOWrapper):
        sys.stdout.reconfigure(encoding="utf-8")
    binary, fixture = map(lambda p: Path(p).resolve(), sys.argv[1:3])
    with tempfile.TemporaryDirectory(prefix="ascii-discovery-quic-") as temporary:
        directory = Path(temporary)
        for suffix in [
            "ascii-chat",
            "AppData/Roaming/ascii-chat",
            ".config/ascii-chat",
        ]:
            (directory / suffix).mkdir(parents=True, exist_ok=True)
        identity = directory / "acds-test-key"
        identity.write_bytes(
            bytes.fromhex(
                "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60"
                "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"
            )
        )
        public_key = directory / "acds-test-key.pub"
        blob = (
            b"\x00\x00\x00\x0bssh-ed25519\x00\x00\x00\x20" + identity.read_bytes()[-32:]
        )
        public_key.write_bytes(b"ssh-ed25519 " + base64.b64encode(blob) + b"\n")
        cert, key, other_cert, other_key = (
            directory / name
            for name in ("cert.pem", "key.pem", "other.pem", "other.key")
        )
        subprocess.run(
            [str(fixture), str(cert), str(key), str(other_cert), str(other_key)],
            check=True,
            timeout=45,
        )
        host_key = directory / "host-id"
        subprocess.run(
            ["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", str(host_key)],
            check=True,
            timeout=15,
        )
        acds_port, acds_ws, ws_port = [free_port() for _ in range(3)]
        tcp_port = free_port()
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", 0))
            quic_port = probe.getsockname()[1]
        if quic_port == tcp_port:
            tcp_port = free_port()
        environment = {
            "ASCII_CHAT_DISABLE_FIRST_USE": "1",
            "ASCII_CHAT_QUESTION_PROMPT_RESPONSE": "y;y;y",
            "ASCII_CHAT_INSECURE_NO_HOST_IDENTITY_CHECK": "1",
            "SSH_AUTH_SOCK": "",
        }
        acds = host = udp_blackhole = None
        clients = []
        try:
            acds = Service(
                binary,
                directory,
                "acds",
                "discovery-service",
                [
                    "127.0.0.1",
                    "--key",
                    str(identity),
                    "--port",
                    str(acds_port),
                    "--websocket-port",
                    str(acds_ws),
                    "--database-password",
                    "FixtureOnly!7ChaCha",
                    "--database",
                    str(directory / "acds.db"),
                    "--status-screen=false",
                ],
                environment,
            )
            acds.wait_for("Server accepting connections")
            discovery = [
                "--discovery-service-key",
                str(public_key),
                "--discovery-service",
                "127.0.0.1",
                "--discovery-service-port",
                str(acds_port),
            ]
            host_common = [
                "--width",
                "40",
                "--height",
                "12",
                "--color-mode",
                "none",
                "--splash-screen=false",
                "--audio=false",
                "--webrtc-skip-stun",
                "--webrtc-disable-turn",
                "--no-webrtc",
                "--discovery-expose-ip",
                "--password",
                "route-test-password",
                "--key",
                str(host_key),
            ]
            host = Service(
                binary,
                directory,
                "host",
                "--test-pattern",
                discovery
                + host_common
                + [
                    "--port",
                    str(tcp_port),
                    "--quic-bind-address",
                    "127.0.0.1",
                    "--quic-port",
                    str(quic_port),
                    "--tls-cert",
                    str(cert),
                    "--tls-key",
                    str(key),
                ],
                environment,
            )
            host.wait_for("Session created:")
            match = re.search(r"Session created: ([a-z]+-[a-z]+-[a-z]+)", host.text())
            assert match, host.text()[-8000:]
            session = match[1]
            for index in range(2):
                client = Service(
                    binary,
                    directory,
                    f"client-{index}",
                    session,
                    discovery
                    + [
                        "--discovery-quic",
                        "--tls-ca-file",
                        str(cert),
                        "--server-key",
                        str(host_key) + ".pub",
                        "--password",
                        "route-test-password",
                        "--quic-audio-datagrams",
                        "--quic-visual-datagrams",
                        "--test-pattern",
                        "--audio=false",
                        "--width",
                        "40",
                        "--height",
                        "12",
                        "--color-mode",
                        "none",
                        "--splash-screen=false",
                    ],
                    environment,
                )
                clients.append(client)
                client.wait_for(
                    "Discovery connection route: direct QUIC (--discovery-quic)"
                )
                client.wait_for("using native QUIC")
                client.wait_for("Server identity key verified against --server-key")
                client.wait_for("Discovery decoded video: frames=1")
            host.wait_for(
                f"Native QUIC listener initialized on 127.0.0.1 UDP port {quic_port}",
                timeout=30,
            )
            # A failed QUIC certificate must not trigger the configured TCP fallback.
            negative_log = directory / "wrong-ca.log"
            env = {
                key: value
                for key, value in os.environ.items()
                if not key.startswith("ASCII_CHAT_")
            }
            env.update(
                CLAUDECODE="1",
                HOME=str(directory),
                USERPROFILE=str(directory),
                APPDATA=str(directory),
                XDG_CONFIG_HOME=str(directory),
                ASCII_CHAT_OTEL_ENABLED_TELEMETRY="none",
                **environment,
            )
            result = subprocess.run(
                [
                    str(binary),
                    "--no-check-update",
                    "--log-file",
                    str(negative_log),
                    "--log-level",
                    "debug",
                    session,
                    *discovery,
                    "--discovery-quic",
                    "--tls-ca-file",
                    str(other_cert),
                    "--quic-fallback-port",
                    str(tcp_port),
                    "--server-key",
                    str(host_key) + ".pub",
                    "--password",
                    "route-test-password",
                    "--test-pattern",
                    "--audio=false",
                    "--splash-screen=false",
                ],
                cwd=directory,
                env=env,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=35,
                check=False,
            )
            negative = (
                negative_log.read_text(encoding="utf-8", errors="replace")
                if negative_log.exists()
                else ""
            )
            if (
                result.returncode == 0
                or "trying authenticated TCP fallback" in negative
                or "Discovery connection route: direct QUIC" not in negative
                or "QUIC connection establishment failed" not in negative
            ):
                raise AssertionError(
                    f"Wrong certificate unexpectedly succeeded or downgraded: {negative[-8000:]}"
                )
            assert (
                "AddressSanitizer"
                not in host.text()
                + acds.text()
                + "".join(c.text() for c in clients)
                + negative
            )
            for client in clients:
                client.stop()
            clients.clear()
            host.stop()
            host = None

            for _ in range(100):
                fallback_port = free_port()
                udp_blackhole = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                try:
                    udp_blackhole.bind(("127.0.0.1", fallback_port))
                    break
                except OSError:
                    udp_blackhole.close()
                    udp_blackhole = None
            else:
                raise RuntimeError("No shared TCP/UDP port is available for fallback")
            host = Service(
                binary,
                directory,
                "fallback-host",
                "--test-pattern",
                discovery
                + host_common
                + [
                    "--port",
                    str(fallback_port),
                ],
                environment,
            )
            host.wait_for("Session created:")
            match = re.search(r"Session created: ([a-z]+-[a-z]+-[a-z]+)", host.text())
            assert match, host.text()[-8000:]
            session = match[1]
            client = Service(
                binary,
                directory,
                "fallback-client",
                session,
                discovery
                + [
                    "--discovery-quic",
                    "--tls-ca-file",
                    str(cert),
                    "--quic-fallback-port",
                    str(fallback_port),
                    "--server-key",
                    str(host_key) + ".pub",
                    "--password",
                    "route-test-password",
                    "--test-pattern",
                    "--audio=false",
                    "--width",
                    "40",
                    "--height",
                    "12",
                    "--color-mode",
                    "none",
                    "--splash-screen=false",
                ],
                environment,
            )
            clients.append(client)
            client.wait_for("trying authenticated TCP fallback", timeout=30)
            udp_blackhole.settimeout(2)
            data, _ = udp_blackhole.recvfrom(65535)
            if not data:
                raise AssertionError("QUIC client sent no traffic to the UDP blackhole")
            client.wait_for("Server identity key verified against --server-key")
            client.wait_for("Discovery decoded video: frames=1")
            print(
                "PASS: two discovery participants use authenticated QUIC and receive video"
            )
        finally:
            for client in clients:
                client.stop()
            if host:
                host.stop()
            if acds:
                acds.stop()
            if udp_blackhole:
                udp_blackhole.close()


if __name__ == "__main__":
    main()
