from ascii_chat_tests.patterns import require_match

"""Exercise bidirectional synthetic audio and mixed video in discovery."""
import base64
import re
import time

import pytest
from ascii_chat_tests.process import Service, free_port

pytestmark = [pytest.mark.integration, pytest.mark.network]


def test_discovery_audio(binary, tmp_path):
    directory = tmp_path
    for suffix in ["ascii-chat", ".config/ascii-chat"]:
        (directory / suffix).mkdir(parents=True, exist_ok=True)
    identity = directory / "identity"
    identity.write_bytes(
        bytes.fromhex(
            "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"
        )
    )
    public_key = directory / "identity.pub"
    blob = b"\x00\x00\x00\x0bssh-ed25519\x00\x00\x00\x20" + identity.read_bytes()[-32:]
    public_key.write_bytes(b"ssh-ed25519 " + base64.b64encode(blob) + b"\n")
    services = []
    try:
        ports = set()
        while len(ports) < 3:
            ports.add(free_port())
        ap, wp, hp = ports
        env = {
            "ASCII_CHAT_QUESTION_PROMPT_RESPONSE": "y;y;y",
            "ASCII_CHAT_INSECURE_NO_HOST_IDENTITY_CHECK": "1",
        }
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
                str(ap),
                "--websocket-port",
                str(wp),
                "--database-password",
                "FixtureOnly!7ChaCha",
                "--database",
                str(directory / "acds.db"),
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
            str(ap),
            "--audio",
            "--test-audio",
            "--no-audio-playback",
            "--width",
            "40",
            "--height",
            "12",
            "--color-mode",
            "none",
            "--splash-screen=false",
            "--webrtc-skip-stun",
            "--webrtc-disable-turn",
        ]
        host = Service(
            binary,
            directory,
            "host",
            "--test-pattern",
            common + ["--port", str(hp)],
            env,
        )
        services.append(host)
        host.wait_for("Session created:", timeout=25)
        name = require_match(r"Session created: ([a-z]+-[a-z]+-[a-z]+)", host.text())[1]
        print("Session", name, flush=True)
        client = Service(
            binary, directory, "client", name, common + ["--test-pattern"], env
        )
        services.append(client)
        client.wait_for("WebRTC Media Channel ACTIVE", timeout=35)
        host.wait_for("Frame received from client", timeout=20)
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            text = client.output.read_text(errors="replace")
            text = re.sub(r"\x1b\[[0-?]*[ -/]*[@-~]", "", text)
            rows = [row for row in text.splitlines() if len(row) == 40]
            # A mixed frame contains both participants separated by a vertical bar.
            mixed = [
                row
                for row in rows
                if "|" in row
                and row.split("|", 1)[0].strip()
                and row.split("|", 1)[1].strip()
            ]
            if len(mixed) >= 12:
                break
            if client.process.poll() is not None:
                raise AssertionError(
                    "Discovery client exited before displaying a mixed frame"
                )
            time.sleep(0.02)
        else:
            raise AssertionError("No complete mixed ASCII frame was displayed")
        # These diagnostics are emitted only after decoding remote non-silent PCM.
        # Both peers must receive it; local test-source monitoring cannot satisfy this.
        client.wait_for("Discovery decoded remote audio:", timeout=20)
        host.wait_for("Audio batch received from client", timeout=20)
        print("BIDIRECTIONAL DISCOVERY AUDIO AND MIXED VIDEO RECEIVED", flush=True)
    finally:
        # Attempt every shutdown and propagate cleanup failures after all children stop.
        failures = []
        for service in reversed(services):
            try:
                service.stop()
            except Exception as error:
                failures.append(error)
        if failures:
            raise AssertionError(
                "Discovery service cleanup failed: " + "; ".join(map(str, failures))
            )
