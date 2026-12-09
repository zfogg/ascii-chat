"""Capture native adapter telemetry and verify it offline."""

from contextlib import contextmanager
from pathlib import Path
import shutil
import socketserver
import subprocess
import threading

from h2.config import H2Configuration
from h2.connection import H2Connection
from h2.events import DataReceived, RequestReceived, StreamEnded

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


METRICS_EXPORT = "/opentelemetry.proto.collector.metrics.v1.MetricsService/Export"


@contextmanager
def grpc_metrics_collector():
    requests = []

    class Handler(socketserver.BaseRequestHandler):
        def handle(self):
            connection = H2Connection(config=H2Configuration(client_side=False))
            connection.initiate_connection()
            self.request.sendall(connection.data_to_send())
            self.request.settimeout(5)
            streams = {}
            while chunk := self.request.recv(65536):
                for event in connection.receive_data(chunk):
                    if isinstance(event, RequestReceived):
                        streams[event.stream_id] = (
                            dict(event.headers)[b":path"].decode("ascii"),
                            bytearray(),
                        )
                    elif isinstance(event, DataReceived):
                        streams[event.stream_id][1].extend(event.data)
                        connection.acknowledge_received_data(
                            event.flow_controlled_length, event.stream_id
                        )
                    elif isinstance(event, StreamEnded):
                        path, body = streams.pop(event.stream_id)
                        assert body[:1] == b"\0"
                        assert int.from_bytes(body[1:5], "big") == len(body) - 5
                        requests.append((path, bytes(body[5:])))
                        connection.send_headers(
                            event.stream_id,
                            [(":status", "200"), ("content-type", "application/grpc")],
                        )
                        connection.send_data(event.stream_id, b"\0" * 5)
                        connection.send_headers(
                            event.stream_id, [("grpc-status", "0")], end_stream=True
                        )
                self.request.sendall(connection.data_to_send())

    with socketserver.ThreadingTCPServer(("127.0.0.1", 0), Handler) as server:
        server.daemon_threads = True
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            yield f"http://127.0.0.1:{server.server_address[1]}", requests
        finally:
            server.shutdown()
            worker.join()


def test_sqlite_wire_metrics_match_with_encryption(otel_contract_probe, monkeypatch):
    root = Path(__file__).resolve().parents[5]
    monkeypatch.syspath_prepend(
        str(root / "deps/ascii-chat-deps/gotel/c/testing/python")
    )
    from gotel_testing import protobuf, records

    named_queries = []
    for flags in ([], ["--encrypted"]):
        with grpc_metrics_collector() as (endpoint, requests):
            subprocess.run(
                [str(otel_contract_probe), "--metrics", endpoint, *flags],
                check=True,
                timeout=60,
            )
        assert requests
        assert {path for path, _ in requests} == {METRICS_EXPORT}
        for _, data in requests:
            assert b"TraceFixture!29ChaCha" not in data
            assert b"PRAGMA key" not in data and b"PRAGMA rekey" not in data

        queries = set()
        prepare_error = False
        for metric in records(requests, METRICS_EXPORT):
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
