#!/usr/bin/env python3
"""Run an isolated loopback server and verify a client renders a snapshot."""

import argparse
from pathlib import Path
import re
import subprocess
import sys
from tempfile import mkdtemp

ROOT = Path(__file__).resolve().parents[1]
SANITIZER = re.compile(
    r"AddressSanitizer|UndefinedBehaviorSanitizer|ThreadSanitizer|runtime error:"
)


def positive_int(value):
    number = int(value)
    if number < 1:
        raise argparse.ArgumentTypeError("expected a positive integer")
    return number


def smoke(binary, logs, transport, timeout, codec):
    from ascii_chat_tests.process import free_port, running, server_options

    port, ws_port = free_port(), free_port()
    options = server_options(port, ws_port)
    if transport == "wss":
        cert, key = logs / "localhost.pem", logs / "localhost.key"
        subprocess.run(
            [
                "openssl",
                "req",
                "-x509",
                "-newkey",
                "rsa:2048",
                "-nodes",
                "-keyout",
                str(key),
                "-out",
                str(cert),
                "-subj",
                "/CN=localhost",
                "-addext",
                "subjectAltName=DNS:localhost,IP:127.0.0.1",
                "-days",
                "1",
            ],
            check=True,
            capture_output=True,
            timeout=timeout,
        )
        options += ["--tls-cert", str(cert), "--tls-key", str(key)]
    destination = (
        f"127.0.0.1:{port}"
        if transport == "tcp"
        else f"{transport}://127.0.0.1:{ws_port}"
    )
    with running(
        binary,
        logs,
        "server",
        "server",
        options,
    ) as server:
        server.wait_for("Server accepting connections", timeout=timeout)
        with running(
            binary,
            logs,
            "client",
            "client",
            [
                destination,
                "--test-pattern",
                "--audio=false",
                "--video-codec",
                codec,
                "--snapshot",
                "--snapshot-delay",
                "0",
                "--width",
                "40",
                "--height",
                "12",
                "--color-mode",
                "truecolor",
                "--splash-screen=false",
            ],
        ) as client:
            client.process.wait(timeout=timeout)
        client_output = client.output.read_text(encoding="utf-8", errors="replace")
        if len(client_output.strip()) < 100:
            raise AssertionError("the client returned without a rendered snapshot")
        server.wait_for("Client removed:", timeout=timeout)
    for path in [server.log, server.output, client.log, client.output]:
        if SANITIZER.search(path.read_text(encoding="utf-8", errors="replace")):
            raise AssertionError(f"sanitizer failure in {path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument(
        "--binary", type=Path, help="ascii-chat executable (overrides --build-dir)"
    )
    parser.add_argument(
        "--output-dir", type=Path, help="parent for per-run logs (default: system temp)"
    )
    parser.add_argument(
        "--transport",
        choices=("tcp", "ws", "wss"),
        default="ws",
        help="loopback transport (wss requires openssl)",
    )
    parser.add_argument(
        "--timeout",
        type=positive_int,
        default=20,
        help="seconds per readiness or client deadline",
    )
    parser.add_argument("--repeat", type=positive_int, default=1)
    parser.add_argument("--video-codec", choices=("raw", "hevc", "h264"), default="raw")
    args = parser.parse_args()
    name = "ascii-chat.exe" if sys.platform == "win32" else "ascii-chat"
    binary = (args.binary or (args.build_dir / "bin" / name)).resolve()
    if not binary.is_file():
        parser.error(f"ascii-chat executable not found: {binary}")
    if args.output_dir:
        args.output_dir.mkdir(parents=True, exist_ok=True)
    for _ in range(args.repeat):
        logs = Path(mkdtemp(prefix="ascii-chat-smoke-", dir=args.output_dir)).resolve()
        print(f"Server: {logs / 'server.log'}")
        print(f"Client: {logs / 'client.log'}")
        print(f"Client stdout: {logs / 'client.txt'}", flush=True)
        try:
            smoke(binary, logs, args.transport, args.timeout, args.video_codec)
        except (AssertionError, OSError, subprocess.SubprocessError) as error:
            print(f"session-smoke: {error}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
