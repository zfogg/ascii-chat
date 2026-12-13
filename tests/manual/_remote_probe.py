"""SSH helpers for explicitly selected hosts in manual probes."""

from contextlib import contextmanager
import shlex
import subprocess
import time


def ssh_command(host, command):
    return [
        "ssh",
        "-o",
        "BatchMode=yes",
        "-o",
        "ConnectTimeout=5",
        "--",
        host,
        shlex.join(command),
    ]


@contextmanager
def remote_probe(host, binary, options, log, seconds):
    command = [
        "timeout",
        "--signal=INT",
        "--kill-after=5s",
        f"{seconds}s",
        "sh",
        "-c",
        'work=$(mktemp -d) || exit; cd "$work" || exit; '
        'printf "Remote artifacts: %s\n" "$work"; '
        'export TMPDIR="$work" TEMP="$work" TMP="$work"; exec "$@"',
        "ascii-chat-probe",
        binary,
        *options,
    ]
    with log.open("wb") as stream:
        process = subprocess.Popen(
            ssh_command(host, command), stdout=stream, stderr=subprocess.STDOUT
        )
        try:
            yield process
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


def wait_for_log(process, log, pattern, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        text = log.read_text(encoding="utf-8", errors="replace")
        match = pattern.search(text)
        if match:
            return match
        if process.poll() is not None:
            raise RuntimeError(f"SSH probe exited {process.returncode}; see {log}")
        time.sleep(0.1)
    raise RuntimeError(f"Timed out waiting for {pattern.pattern!r}; see {log}")
