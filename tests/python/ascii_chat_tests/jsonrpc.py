"""Bounded JSON-RPC/TOON subprocess transport for MCP integration tests."""

import json
import queue
import subprocess
import threading
import time
from typing import IO, cast

from .toon import decode_toon


class JsonRpcProcess:
    """Exchange JSON requests and JSON/TOON responses with a child process."""

    def __init__(
        self, command, stderr_path, *, cwd=None, env=None, count_notifications=True
    ):
        self.binary = command[0] if command else None
        self.stderr = open(stderr_path, "wb")
        try:
            self.process = subprocess.Popen(
                command,
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=self.stderr,
                cwd=cwd,
                env=env,
            )
        except BaseException:
            self.stderr.close()
            raise
        self.stdin = cast(IO[bytes], self.process.stdin)
        self.stdout = cast(IO[bytes], self.process.stdout)
        assert self.stdin is not None and self.stdout is not None
        self.lines = queue.Queue()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()
        self.sequence = 0
        self.count_notifications = count_notifications

    def _read(self):
        try:
            for line in self.stdout:
                self.lines.put(line)
        finally:
            self.lines.put(None)

    def send_message(self, message):
        self.stdin.write((json.dumps(message) + "\n").encode("utf-8"))
        self.stdin.flush()

    def receive(self, timeout=90):
        deadline = time.monotonic() + timeout
        chunks: list[bytes] = []
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("Timed out waiting for JSON-RPC response")
            try:
                line = self.lines.get(timeout=remaining)
            except queue.Empty as exc:
                raise TimeoutError("Timed out waiting for JSON-RPC response") from exc
            if line is None:
                if chunks:
                    self.lines.put(None)
                    break
                raise EOFError(
                    f"JSON-RPC process exited (status {self.process.poll()})"
                )
            if not chunks:
                stripped = line.strip()
                if not stripped:
                    continue
                if stripped.startswith(b"{"):
                    try:
                        return json.loads(stripped)
                    except (ValueError, UnicodeDecodeError) as exc:
                        raise ValueError(f"Non-JSON stdout: {line!r}") from exc
                chunks.append(line)
                continue
            if line in (b"\n", b"\r\n"):
                break
            chunks.append(line)
        payload = b"".join(chunks)
        try:
            decoded = decode_toon(payload, binary=self.binary)
        except (ValueError, UnicodeDecodeError) as exc:
            raise ValueError(f"Non-JSON stdout: {payload[:200]!r}") from exc
        if not isinstance(decoded, dict):
            raise ValueError(f"Non-JSON stdout: {payload[:200]!r}")
        return decoded

    def request(
        self, method, params=None, *, notification=False, timeout=90, on_message=None
    ):
        if not notification or self.count_notifications:
            self.sequence += 1
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        if not notification:
            message["id"] = self.sequence
        if on_message:
            on_message("request", message)
        self.send_message(message)
        if notification:
            return None
        deadline = time.monotonic() + timeout
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"Timed out waiting for {method}")
            response = self.receive(remaining)
            if on_message:
                on_message("response", response)
            if response.get("id") == message["id"]:
                return response

    def close(self):
        try:
            try:
                self.stdin.close()
            except (BrokenPipeError, OSError):
                pass
            try:
                self.process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait(timeout=10)
        finally:
            self.reader.join(timeout=2)
            self.stdout.close()
            self.stderr.close()
