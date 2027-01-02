import os
import re
import subprocess

import pytest

from ascii_chat_tests.cli import cli_command
from ascii_chat_tests.defaults import ADDRESS
from ascii_chat_tests.service import (
    ACDS_PORT,
    ACDS_WEBSOCKET_PORT,
    ACIP_PORT,
    APEX_SITE,
    API_PORT,
    MCP_PORT,
    WEBTRANSPORT_PATH,
)


pytestmark = pytest.mark.integration


@pytest.mark.parametrize("color", [False, True])
@pytest.mark.parametrize("utf8", [False, True])
def test_help_respects_output_preferences(binary, test_environment, color, utf8):
    result = subprocess.run(
        cli_command(
            str(binary),
            f"--color={str(color).lower()}",
            "--help",
            f"--utf8={str(utf8).lower()}",
        ),
        env=test_environment | {"COLUMNS": "80"},
        capture_output=True,
        check=True,
        timeout=30,
    )
    text = result.stdout.decode("utf-8")
    assert ("\x1b[" in text) == color
    assert ("💻📸" in text) == utf8
    assert ("🔗" in text) == utf8
    if not utf8:
        assert text.isascii()
    lines = re.sub(r"\x1b\[[0-9;]*m", "", text).splitlines()
    assert lines[0].startswith("  __ _ ___")
    assert APEX_SITE in text
    assert {"USAGE", "MODES", "EXAMPLES", "GENERAL", "ENVIRONMENT"} <= set(lines)


@pytest.mark.parametrize(
    ("columns", "usage_row"),
    [
        (
            "50",
            "  ascii-chat client [address] [options...]\n"
            "    Connect to server (defaults to\n"
            f"    {ADDRESS}:{ACIP_PORT})",
        ),
        (
            "140",
            "  ascii-chat client [address] [options...]"
            + (" " * (6 if os.name == "nt" else 2))
            + f"Connect to server (defaults to {ADDRESS}:{ACIP_PORT})",
        ),
    ],
)
def test_mode_help_with_separate_presentation_values(
    binary, test_environment, columns, usage_row
):
    result = subprocess.run(
        cli_command(
            str(binary), "--utf8", "false", "client", "--color", "false", "--help"
        ),
        env=test_environment | {"COLUMNS": columns},
        capture_output=True,
        check=True,
        timeout=30,
    )
    text = result.stdout.decode("utf-8")
    lines = text.splitlines()
    assert "ascii-chat client - connect to an ascii-chat server" in lines
    assert usage_row in "\n".join(lines)
    assert "MODES" not in lines
    assert "POSITIONAL ARGUMENTS" in lines
    assert "EXAMPLES" in lines
    assert re.search(r"ascii-chat(?:\.exe)? client example\.com:8080", text)
    assert "\x1b[" not in text
    assert not re.search(r"^\s+\(env: ", text, re.MULTILINE)


@pytest.mark.parametrize(
    ("background", "heading", "option"),
    [
        ("light", "65;111;146", "156;132;94"),
        ("dark", "101;172;225", "240;204;145"),
    ],
)
def test_help_uses_the_historical_pastel_palette(
    binary, test_environment, background, heading, option
):
    result = subprocess.run(
        cli_command(
            str(binary),
            "--color=true",
            "--color-mode=truecolor",
            "--color-scheme",
            "pastel",
            "client",
            "--help",
        ),
        env=test_environment | {"TERM_BACKGROUND": background, "COLUMNS": "80"},
        capture_output=True,
        check=True,
        timeout=30,
    )
    assert f"\x1b[38;2;{heading}mUSAGE\x1b[0m".encode() in result.stdout
    assert f"\x1b[38;2;{option}m--help\x1b[0m".encode() in result.stdout


@pytest.mark.parametrize("switch", ["--color", "--utf8"])
def test_bare_presentation_switch_preserves_command(binary, test_environment, switch):
    result = subprocess.run(
        cli_command(str(binary), switch, "server", "--help"),
        env=test_environment | {"COLUMNS": "50"},
        capture_output=True,
        check=True,
        timeout=30,
    )
    text = result.stdout.decode("utf-8")
    if switch == "--color":
        assert "\x1b[" in text
    else:
        assert "🔗" in text
    plain = re.sub(r"\x1b\[[0-9;]*m", "", text)
    assert plain.startswith("ascii-chat server ")


@pytest.mark.parametrize(
    ("scheme", "dark", "light"),
    [
        ("pastel", "240;150;100", "156;97;65"),
        ("nord", "191;144;97", "148;85;46"),
        ("solarized", "203;75;22", "161;105;70"),
        ("dracula", "255;121;84", "169;75;25"),
        ("gruvbox", "254;128;25", "175;58;3"),
        ("monokai", "253;151;31", "158;82;9"),
        ("base16-default", "220;150;86", "148;87;34"),
    ],
)
@pytest.mark.parametrize("background", ["dark", "light"])
def test_help_default_uses_theme_orange(
    binary, test_environment, scheme, dark, light, background
):
    result = subprocess.run(
        cli_command(
            binary,
            "--color=true",
            "--color-mode=truecolor",
            "--color-scheme",
            scheme,
            "server",
            "--help",
        ),
        env=test_environment | {"TERM_BACKGROUND": background, "COLUMNS": "120"},
        capture_output=True,
        check=True,
        timeout=30,
    )
    orange = light if background == "light" else dark
    text = result.stdout.decode("utf-8")
    assert re.search(
        rf"\(\x1b\[38;2;[0-9;]+mdefault\x1b\[0m: \x1b\[38;2;{orange}mfalse\x1b\[0m\)",
        text,
    )
    assert f"\x1b[38;2;{orange}m{WEBTRANSPORT_PATH}\x1b[0m)." in text


@pytest.mark.parametrize(
    ("mode", "default_port"),
    [
        (None, ACIP_PORT),
        ("server", ACIP_PORT),
        ("client", ACIP_PORT),
        ("discovery-service", ACDS_PORT),
        ("api-server", API_PORT),
        ("mcp-server", MCP_PORT),
    ],
)
def test_help_port_default(binary, test_environment, mode, default_port):
    args = (mode,) if mode else ()
    result = subprocess.run(
        cli_command(binary, "--color=false", *args, "--help"),
        env=test_environment | {"COLUMNS": "120", "PORT": "31987"},
        capture_output=True,
        check=True,
        timeout=30,
        encoding="utf-8",
    )
    port_row = re.search(r"(?m)^  -p, --port PORT\b.*(?:\n {4,}\S.*)*", result.stdout)
    assert port_row is not None
    description = " ".join(port_row[0].split())
    assert "Uses PORT when ASCII_CHAT_PORT is unset." in description
    assert "api-server" in description and "mcp-server" in description
    assert description.endswith(f"(default: {default_port})")
    if mode is None:
        assert f"ws://host:{ACDS_WEBSOCKET_PORT}" in result.stdout
