#!/usr/bin/env python3
"""Capture LLDB backtraces for a running process or a program under LLDB."""

import argparse
from pathlib import Path
import re
import signal
import subprocess
import sys
from tempfile import mkdtemp
import time

ROOT = Path(__file__).resolve().parents[1]


def positive_int(value):
    number = int(value)
    if number < 1:
        raise argparse.ArgumentTypeError("expected a positive integer")
    return number


def attach_threads(lldb, pid, timeout, frames=None, summary=False):
    trace = f"thread backtrace -c {frames} all" if frames else "thread backtrace all"
    result = subprocess.run(
        [
            lldb,
            "--batch",
            "--attach-pid",
            str(pid),
            "-o",
            trace,
            "-o",
            "process detach",
        ],
        capture_output=True,
        text=True,
        timeout=timeout,
    )
    if summary:
        threads = re.split(r"(?m)^\s*\*?\s*(thread #\d+[^\n]*)", result.stdout)
        for name, thread in zip(threads[1::2], threads[2::2]):
            frames = [line.strip() for line in thread.splitlines() if "frame #" in line]
            if frames:
                print(f"{name.strip()} ({len(frames)} frames)\n  {frames[0]}")
    elif result.stdout:
        print(result.stdout, end="")
    if result.stderr:
        print(result.stderr, end="", file=sys.stderr)
    if result.returncode or not re.search(r"thread #\d+", result.stdout):
        print(f"Could not read threads for PID {pid}", file=sys.stderr)
        return result.returncode or 1
    return 0


def debug_session(args):
    from ascii_chat_tests.process import free_port, running, server_options

    logs = Path(mkdtemp(prefix="ascii-chat-backtrace-")).resolve()
    binary = args.binary.resolve()
    port, ws_port = free_port(), free_port()
    print(f"Logs: {logs}", flush=True)
    with running(
        binary, logs, "server", "server", server_options(port, ws_port)
    ) as server:
        server.wait_for("Server accepting connections", timeout=args.timeout)
        websocket = f"ws://127.0.0.1:{ws_port}"
        if args.mode == "browser":
            print(f"Connect the browser to {websocket}", flush=True)
            server.wait_for("Client count updated", timeout=args.timeout)
            return attach_threads(args.lldb, server.process.pid, args.timeout)

        destination = websocket if args.transport == "ws" else f"127.0.0.1:{port}"
        with running(
            binary,
            logs,
            "client",
            "client",
            [destination, "--test-pattern", "--audio=false"],
        ) as client:
            client.wait_for("CLIENT_CONNECTION_RUNNING", timeout=args.timeout)
            time.sleep(args.after)
            status = 0
            for child in (server, client):
                if args.sync and hasattr(signal, "SIGUSR1"):
                    child.process.send_signal(signal.SIGUSR1)
                status |= attach_threads(args.lldb, child.process.pid, args.timeout)
            return status


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--lldb", default="lldb", help="LLDB executable (default: lldb)"
    )
    commands = parser.add_subparsers(dest="mode", required=True)
    attach = commands.add_parser("attach", help="capture threads from an explicit PID")
    attach.add_argument("--pid", required=True, type=positive_int)
    attach.add_argument("--timeout", type=positive_int, default=30)
    attach.add_argument("--frames", type=positive_int, help="limit frames per thread")
    attach.add_argument(
        "--summary", action="store_true", help="show the top frame of each thread"
    )
    run = commands.add_parser(
        "run", help="launch a program and show threads on a crash"
    )
    run.add_argument("command", nargs=argparse.REMAINDER)
    session = commands.add_parser(
        "session", help="capture both processes of a loopback session"
    )
    browser = commands.add_parser(
        "browser", help="capture the server after a browser connects"
    )
    name = "ascii-chat.exe" if sys.platform == "win32" else "ascii-chat"
    for mode in (session, browser):
        mode.add_argument("--binary", type=Path, default=ROOT / "build" / "bin" / name)
        mode.add_argument(
            "--timeout",
            type=positive_int,
            default=30,
            help="seconds to wait for each step",
        )
    session.add_argument("--transport", choices=("tcp", "ws"), default="ws")
    session.add_argument(
        "--after",
        type=positive_int,
        default=1,
        help="seconds to wait after the client connects",
    )
    session.add_argument(
        "--sync",
        action="store_true",
        help="request SIGUSR1 synchronization logs on Unix",
    )
    args = parser.parse_args()

    try:
        if args.mode == "run":
            command = args.command
            if command and command[0] == "--":
                command = command[1:]
            if not command:
                run.error("supply a command after --")
            return subprocess.call(
                [
                    args.lldb,
                    "--batch",
                    "-o",
                    "run",
                    "-k",
                    "thread backtrace all",
                    "--",
                    *command,
                ],
            )
        if args.mode == "attach":
            return attach_threads(
                args.lldb, args.pid, args.timeout, args.frames, args.summary
            )
        return debug_session(args)
    except (AssertionError, OSError, subprocess.TimeoutExpired) as error:
        print(f"backtrace: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
