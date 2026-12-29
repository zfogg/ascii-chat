"""A stopped terminal reader must not make interactive shutdown hang."""

import os
import signal
import subprocess
import sys
import time

import pytest

pytestmark = [pytest.mark.integration, pytest.mark.terminal]


@pytest.mark.skipif(sys.platform == "win32", reason="POSIX PTY regression")
def test_shutdown_with_blocked_terminal(binary, test_environment, tmp_path):
    import fcntl
    import struct
    import termios

    master, slave = os.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 55, 180, 0, 0))
    log = tmp_path / "blocked-terminal.log"
    command = [
        str(binary),
        "--no-check-update",
        "--quiet",
        "--log-level",
        "debug",
        "--log-file",
        str(log),
        "mirror",
        "--test-pattern",
        "--audio=false",
        "--color-mode",
        "truecolor",
        "--splash-screen=false",
    ]
    env = {**test_environment, "ASCII_CHAT_DISABLE_FIRST_USE": "1"}
    process = subprocess.Popen(
        command, stdin=slave, stdout=slave, stderr=slave, env=env
    )
    os.close(slave)
    try:
        # The PTY stays open but unread, so repeated full-color frames fill
        # the terminal buffer and eventually block the output worker.
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            if log.exists() and "LIVE_FRAME:" in log.read_text(errors="replace"):
                break
            assert process.poll() is None, "mirror exited before rendering"
            time.sleep(0.05)
        else:
            pytest.fail("mirror did not publish a frame")
        time.sleep(1)
        process.send_signal(signal.SIGTERM)
        try:
            code = process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            pytest.fail("mirror did not shut down with a blocked terminal reader")
        assert code == 0
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        os.close(master)
