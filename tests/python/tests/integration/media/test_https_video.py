"""Exercise FFmpeg demux and decode after an HTTPS byte-range seek."""

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import re
import shutil
import ssl
import struct
import subprocess
from threading import Thread

import pytest

pytestmark = [pytest.mark.integration, pytest.mark.media]


def test_mirror_decodes_seekable_https_mp4(binary, tmp_path, test_environment):
    openssl = shutil.which("openssl")
    if openssl is None and os.name == "nt":
        git_openssl = Path(os.environ.get("ProgramFiles", "C:/Program Files")) / (
            "Git/usr/bin/openssl.exe"
        )
        if git_openssl.is_file():
            openssl = str(git_openssl)
    if openssl is None:
        pytest.skip("openssl is required to generate the loopback TLS certificate")

    # The MP4 metadata is at the end of the file, beyond the demuxer's read buffer.
    # Insert a 512 KB free box between mdat and moov so mdat chunk offsets stay
    # intact while placing moov past FFmpeg 9's short-seek read-ahead threshold.
    clip = Path(__file__).resolve().parents[5] / "web/web/tests/fixtures/media/tone.mp4"
    raw_media = clip.read_bytes()
    moov_offset = raw_media.index(b"moov") - 4
    pad_size = 512 * 1024
    padding = struct.pack(">I4s", pad_size, b"free") + b"\x00" * (pad_size - 8)
    media = raw_media[:moov_offset] + padding + raw_media[moov_offset:]
    cert = tmp_path / "cert.pem"
    key = tmp_path / "key.pem"
    subprocess.run(
        [
            openssl,
            "req",
            "-x509",
            "-newkey",
            "rsa:2048",
            "-nodes",
            "-keyout",
            str(key),
            "-out",
            str(cert),
            "-days",
            "1",
            "-subj",
            "/CN=localhost",
            "-addext",
            "subjectAltName=IP:127.0.0.1,DNS:localhost",
        ],
        check=True,
        capture_output=True,
        timeout=20,
    )
    ranges = []

    class MediaHandler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path != "/tone.mp4":
                self.send_error(404)
                return
            range_header = self.headers.get("Range")
            start, end = 0, len(media) - 1
            if range_header:
                match = re.fullmatch(r"bytes=(\d+)-(\d*)", range_header)
                if match is None:
                    self.send_error(400)
                    return
                start = int(match[1])
                end = min(end, int(match[2])) if match[2] else end
                if start > end:
                    self.send_response(416)
                    self.send_header("Content-Range", f"bytes */{len(media)}")
                    self.end_headers()
                    return
                ranges.append(start)
            self.send_response(206 if range_header else 200)
            self.send_header("Content-Type", "video/mp4")
            self.send_header("Content-Length", str(end - start + 1))
            self.send_header("Accept-Ranges", "bytes")
            if range_header:
                self.send_header("Content-Range", f"bytes {start}-{end}/{len(media)}")
            self.end_headers()
            try:
                self.wfile.write(media[start : end + 1])
            except (ConnectionError, ssl.SSLError):
                # FFmpeg may close a response early when it seeks.
                pass

        def log_message(self, format, *args):
            pass

    def render(source):
        result = subprocess.run(
            [
                str(binary),
                "--no-check-update",
                "mirror",
                "--file",
                str(source),
                "--snapshot",
                "--snapshot-delay=0",
                "--audio=false",
                "--width=40",
                "--height=16",
            ],
            capture_output=True,
            timeout=20,
            env={**test_environment, "SSL_CERT_FILE": str(cert)},
            cwd=tmp_path,
        )
        assert result.returncode == 0, result.stderr.decode(errors="replace")
        assert result.stdout.strip()
        return result.stdout

    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(cert, key)
    expected = render(clip)
    with ThreadingHTTPServer(("127.0.0.1", 0), MediaHandler) as server:
        server.socket = tls.wrap_socket(server.socket, server_side=True)
        thread = Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            assert (
                render(f"https://127.0.0.1:{server.server_port}/tone.mp4") == expected
            )
        finally:
            server.shutdown()
            thread.join(timeout=5)
    assert any(start > 0 for start in ranges), ranges
