#!/usr/bin/env python3
"""Host a discovery session over SSH and verify the local client uses WebRTC."""

import argparse
from pathlib import Path
import re
import subprocess
import sys
from tempfile import mkdtemp

from _remote_probe import remote_probe, wait_for_log


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        epilog="The remote host needs GNU timeout and a built ascii-chat.",
    )
    parser.add_argument(
        "--host", required=True, help="SSH host behind the NAT being tested"
    )
    parser.add_argument(
        "--remote-binary",
        required=True,
        help="absolute ascii-chat path on the SSH host",
    )
    parser.add_argument(
        "--binary", required=True, type=Path, help="local ascii-chat binary"
    )
    parser.add_argument(
        "--discovery-service", required=True, help="shared discovery service URL"
    )
    parser.add_argument(
        "--discovery-service-key", help="trusted public key for the discovery service"
    )
    parser.add_argument(
        "--port", type=int, default=27224, help="listen port on the remote host"
    )
    parser.add_argument(
        "--timeout", type=int, default=30, help="seconds per readiness check"
    )
    args = parser.parse_args()
    if not 1 <= args.port <= 65535 or args.timeout < 1:
        parser.error("supply a valid port and positive timeout")
    if not args.remote_binary.startswith("/"):
        parser.error("--remote-binary must be an absolute remote path")

    from ascii_chat_tests.process import running

    logs = Path(mkdtemp(prefix="ascii-chat-nat-")).resolve()
    remote_log = logs / "ssh.log"
    print(f"Logs: {logs}", flush=True)
    shared = [
        "--test-pattern",
        "--audio=false",
        "--discovery-service",
        args.discovery_service,
    ]
    if args.discovery_service_key:
        shared += ["--discovery-service-key", args.discovery_service_key]
    try:
        with remote_probe(
            args.host,
            args.remote_binary,
            [
                "--log-level",
                "debug",
                *shared,
                "--port",
                str(args.port),
                "--discovery-expose-ip",
            ],
            remote_log,
            3 * args.timeout,
        ) as remote:
            name = wait_for_log(
                remote,
                remote_log,
                re.compile(r"Session created: ([a-z]+-[a-z]+-[a-z]+)"),
                args.timeout,
            )[1]
            with running(args.binary.resolve(), logs, "client", name, shared) as client:
                client.wait_for("WebRTC Media Channel ACTIVE", timeout=args.timeout)
                client.wait_for("Received first ASCII frame", timeout=args.timeout)
                print("Received an ASCII frame over the WebRTC session.")
        return 0
    except (AssertionError, OSError, RuntimeError, subprocess.SubprocessError) as error:
        print(f"probe-nat-traversal: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
