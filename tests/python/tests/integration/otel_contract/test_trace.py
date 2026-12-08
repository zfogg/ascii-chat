"""Capture native adapter telemetry and verify it offline."""

from pathlib import Path
import shutil
import subprocess

import pytest

pytestmark = pytest.mark.integration


@pytest.mark.parametrize("encrypted", [False, True])
def test_trace_contract(otel_contract_probe, tmp_path, request, encrypted):
    verifier = request.config.getoption("--spaniel-assert") or shutil.which(
        "spaniel-assert"
    )
    if not verifier:
        pytest.skip("Install the pinned spaniel-assert CLI to verify offline traces")
    capture = tmp_path / "contract.pb"
    spec = Path(__file__).resolve().parents[4] / "integration/otel_contract.json"
    command = [str(otel_contract_probe), str(capture)]
    if encrypted:
        command.append("--encrypted")
    subprocess.run(command, check=True, timeout=60)
    data = capture.read_bytes()
    assert b"TraceFixture!29ChaCha" not in data
    assert b"PRAGMA key" not in data
    assert b"PRAGMA rekey" not in data
    subprocess.run(
        [
            verifier,
            "--format",
            "otlp-proto",
            "--input",
            str(capture),
            "--spec",
            str(spec),
        ],
        check=True,
        timeout=30,
    )
