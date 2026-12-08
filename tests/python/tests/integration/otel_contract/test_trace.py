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


def test_sqlite_wire_metrics_match_with_encryption(otel_contract_probe, monkeypatch):
    root = Path(__file__).resolve().parents[5]
    monkeypatch.syspath_prepend(
        str(root / "deps/ascii-chat-deps/gotel/c/testing/python")
    )
    from gotel_testing import Collector, protobuf, records

    named_queries = []
    for flags in ([], ["--encrypted"]):
        with Collector() as receiver:
            subprocess.run(
                [
                    str(otel_contract_probe),
                    "--metrics",
                    receiver.endpoint("metrics"),
                    *flags,
                ],
                check=True,
                timeout=60,
            )
            requests = receiver.records
        assert any(path == "/v1/metrics" for path, _ in requests), [path for path, _ in requests]
        for _, data in requests:
            assert b"TraceFixture!29ChaCha" not in data
            assert b"PRAGMA key" not in data and b"PRAGMA rekey" not in data

        queries = set()
        prepare_error = False
        for metric in records(requests, "/v1/metrics"):
            if metric.get(1) != [b"db.client.operation.duration"]:
                continue
            for point in protobuf(metric[9][0]).get(1, []):
                attributes = {}
                for attr in protobuf(point).get(9, []):
                    pair = protobuf(attr)
                    attributes[pair[1][0]] = protobuf(pair[2][0]).get(1, [None])[0]
                assert attributes[b"db.system.name"] == b"sqlite"
                name = attributes.get(b"gotel.db.query.name")
                if name:
                    queries.add(name)
                prepare_error |= (
                    attributes.get(b"db.operation.name") == b"PREPARE"
                    and attributes.get(b"operation.outcome") == b"error"
                )
        assert {
            b"ascii-chat.storage.LookupSessionString",
            b"ascii-chat.storage.CountRateEvents",
            b"ascii-chat.storage.InsertRateEvent",
        } <= queries
        assert prepare_error
        named_queries.append(queries)
    assert named_queries[0] == named_queries[1]
