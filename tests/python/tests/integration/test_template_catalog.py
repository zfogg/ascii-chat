"""Check the CLI help against the shared service catalog."""

import subprocess

import pytest

from ascii_chat_tests.service import ACDS_PORT, ACIP_PORT, API_PORT, MCP_PORT


@pytest.mark.parametrize(
    ("mode", "port", "description"),
    [
        ("server", ACIP_PORT, "server/client"),
        ("discovery-service", ACDS_PORT, "discovery-service"),
        ("mcp-server", MCP_PORT, "MCP HTTP"),
        ("api-server", API_PORT, "the HTTP API"),
    ],
)
def test_port_help_uses_service_catalog(
    binary, test_environment, mode, port, description
):
    result = subprocess.run(
        [str(binary), mode, "--help"],
        check=True,
        capture_output=True,
        text=True,
        encoding="utf-8",
        env=test_environment,
        timeout=20,
    )
    assert f"{port} for {description}" in " ".join(result.stdout.split())
