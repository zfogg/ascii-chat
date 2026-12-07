#!/usr/bin/env python3
"""Capture LLDB backtraces for a running process or a program under LLDB."""

import argparse
import re
import subprocess
import sys


def positive_int(value):
    number = int(value)
    if number < 1:
        raise argparse.ArgumentTypeError("expected a positive integer")
    return number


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
    run = commands.add_parser(
        "run", help="launch a program and show threads on a crash"
    )
    run.add_argument("command", nargs=argparse.REMAINDER)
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
        trace = "thread backtrace all"
        if args.frames:
            trace = f"thread backtrace -c {args.frames} all"
        result = subprocess.run(
            [
                args.lldb,
                "--batch",
                "--attach-pid",
                str(args.pid),
                "-o",
                trace,
                "-o",
                "process detach",
            ],
            capture_output=True,
            text=True,
            timeout=args.timeout,
        )
        if result.stdout:
            print(result.stdout, end="")
        if result.stderr:
            print(result.stderr, end="", file=sys.stderr)
        if result.returncode or not re.search(r"thread #\d+", result.stdout):
            print(f"Could not read threads for PID {args.pid}", file=sys.stderr)
            return result.returncode or 1
        return 0
    except (OSError, subprocess.TimeoutExpired) as error:
        print(f"backtrace: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
