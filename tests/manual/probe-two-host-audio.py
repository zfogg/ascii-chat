#!/usr/bin/env python3
"""Inspect audio devices or run one hardware audio client on each of two hosts."""

import argparse
from pathlib import Path
import subprocess
import sys
from tempfile import mkdtemp

from _remote_probe import remote_probe, ssh_command


def print_report(label, text):
    lines = text.splitlines()
    print(f"\n{label}")
    for index, line in enumerate(lines):
        if "AUDIO ANALYSIS REPORT" in line:
            print("\n".join(lines[index : index + 81]))
            break
    else:
        print("Audio analysis report was not recorded.")
    metrics = [line for line in lines if "AEC3:" in line]
    if metrics:
        print("\n".join(metrics[-5:]))


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        epilog="The remote host needs GNU timeout and a built ascii-chat.",
    )
    parser.add_argument("--host", required=True, help="SSH host for the second client")
    parser.add_argument(
        "--remote-binary",
        required=True,
        help="absolute ascii-chat path on the SSH host",
    )
    parser.add_argument(
        "--binary", required=True, type=Path, help="local ascii-chat binary"
    )
    parser.add_argument(
        "--devices",
        action="store_true",
        help="list microphones and speakers on both hosts",
    )
    parser.add_argument(
        "--address", help="local server address reachable by the remote client"
    )
    parser.add_argument("--port", type=int, default=37228, help="local TCP listen port")
    parser.add_argument(
        "--seconds", type=int, default=30, help="seconds to capture audio"
    )
    args = parser.parse_args()
    if not args.remote_binary.startswith("/"):
        parser.error("--remote-binary must be an absolute remote path")
    if not args.devices and not args.address:
        parser.error("--address is required for audio capture")
    if not 1 <= args.port <= 65535 or args.seconds < 1:
        parser.error("supply a valid port and positive capture duration")
    binary = args.binary.resolve()
    try:
        if args.devices:
            for flag in ("--list-microphones", "--list-speakers"):
                subprocess.run([binary, flag], check=True, timeout=15)
                subprocess.run(
                    ssh_command(args.host, [args.remote_binary, flag]),
                    check=True,
                    timeout=15,
                )
            return 0

        from ascii_chat_tests.process import Service, free_port, running

        logs = Path(mkdtemp(prefix="ascii-chat-two-host-audio-")).resolve()
        print(f"Local artifacts and SSH log: {logs}", flush=True)
        env = dict(
            ASCIICHAT_DUMP_AUDIO="1", TEMP=str(logs), TMP=str(logs), TMPDIR=str(logs)
        )
        options = [
            "--test-pattern",
            "--audio=true",
            "--audio-analysis",
            "--splash-screen=false",
        ]
        with running(
            binary,
            logs,
            "server",
            "server",
            [
                "0.0.0.0",
                "--port",
                str(args.port),
                "--websocket-port",
                str(free_port()),
                "--status-screen=false",
            ],
        ) as server:
            server.wait_for("Server accepting connections")
            local = Service(
                binary,
                logs,
                "local-client",
                "client",
                [f"127.0.0.1:{args.port}", *options],
                env,
            )
            try:
                remote_log = logs / "remote-client.log"
                address = (
                    f"[{args.address}]"
                    if ":" in args.address and not args.address.startswith("[")
                    else args.address
                )
                with remote_probe(
                    args.host,
                    "/usr/bin/env",
                    [
                        "ASCIICHAT_DUMP_AUDIO=1",
                        args.remote_binary,
                        "--log-level",
                        "debug",
                        "client",
                        f"{address}:{args.port}",
                        *options,
                    ],
                    remote_log,
                    args.seconds,
                ) as remote:
                    local.wait_for("CLIENT_CONNECTION_RUNNING")
                    if remote.wait(timeout=args.seconds + 10) not in (0, 124, 130):
                        raise RuntimeError(f"remote client failed; see {remote_log}")
            finally:
                # The service helper sends SIGINT on Unix so audio data can flush.
                local.stop()
            print_report("Local audio analysis", local.text())
            print_report(
                "Remote audio analysis",
                remote_log.read_text(encoding="utf-8", errors="replace"),
            )
        return 0
    except (AssertionError, OSError, RuntimeError, subprocess.SubprocessError) as error:
        print(f"probe-two-host-audio: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
