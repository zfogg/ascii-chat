"""Render the complete help page from a native PTY (ConPTY on Windows)."""

import os
import re
import subprocess

import pytest

from ascii_chat_tests.cli import cli_command
from ascii_chat_tests.terminal import capture


pytestmark = [pytest.mark.integration, pytest.mark.terminal]


def pytest_generate_tests(metafunc):
    modes = metafunc.config.getoption("--help-screenshot-mode") or ["global"]
    metafunc.parametrize("mode", list(dict.fromkeys(modes)))


def test_help_screenshot(
    mode, binary, test_environment, terminal_factory, request, tmp_path, monkeypatch
):
    if os.name == "nt":
        from winpty import Backend  # ty: ignore[import-not-found]

        monkeypatch.setenv("PYWINPTY_BACKEND", str(Backend.ConPTY))

    args = [] if mode == "global" else [mode]
    command = cli_command(
        binary,
        "--color=true",
        "--color-mode=truecolor",
        "--color-scheme",
        "pastel",
        *args,
        "--help",
    )
    columns = 120
    environment = test_environment | {
        "TERM": "xterm-256color",
        "TERM_BACKGROUND": "dark",
        "COLUMNS": str(columns),
    }
    terminal = terminal_factory(
        command, rows=512, cols=columns, environment=environment
    )
    terminal.reader.join(timeout=30)
    assert not terminal.reader.is_alive(), "Timed out draining --help"
    terminal.pump()
    assert not terminal.process.isalive()
    assert terminal.process.exitstatus == 0

    lines = terminal.screen.display
    assert lines[0].startswith("  __ _ ___"), "The start of --help was lost"
    # Check for output lost at pseudoconsole shutdown, independent of the
    # size of the terminal grid and of any generated example session names.
    expected = subprocess.run(
        command, env=environment, capture_output=True, check=True, timeout=30
    ).stdout.decode("utf-8")
    expected = re.sub(r"\x1b\[[0-9;]*m", "", expected).split()
    rendered = "\n".join(lines).split()
    assert len(rendered) == len(expected), "The PTY lost part of --help"
    assert rendered[-24:] == expected[-24:], "The end of --help was lost"
    if mode != "global":
        assert any(line.startswith(f"ascii-chat {mode} ") for line in lines)
    else:
        assert any(line.rstrip() == "MODES" for line in lines)

    annotation = "(default: false)"
    row = next(row for row, line in enumerate(lines) if annotation in line)
    start = lines[row].index(annotation)
    cells = terminal.screen.buffer[row]
    assert [cells[start + col].fg for col in range(len(annotation))] == (
        ["default"] + ["c8a0d8"] * 7 + ["default"] * 2 + ["f09664"] * 5 + ["default"]
    )

    directory = request.config.getoption("--help-screenshot-dir") or tmp_path
    name = "ascii-chat-help" if mode == "global" else f"ascii-chat-{mode}-help"
    capture(terminal, directory, name, trim_blank_rows=True)
    assert (directory / f"{name}.png").stat().st_size > 0
