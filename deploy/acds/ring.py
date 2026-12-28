"""Forward a newly created ACDS call to Pushover once per discovery session."""

from contextlib import closing
from datetime import datetime
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import os
from pathlib import Path
import re
import sqlite3
import time
from urllib.parse import urlencode
from urllib.request import Request, urlopen


CALL_ORIGIN = "https://web.ascii-chat.com"
PUBLIC_ACDS = "wss://discovery-service.ascii-chat.com/acds"
NATIVE_ACDS = "discovery-service.ascii-chat.com:27225"
CREATION_LOG = Path("/acds/acds-events.json")


def find_recent_creation(session_name, now):
    # Use ACDS's successful SESSION_CREATED event without opening its encrypted DB.
    with CREATION_LOG.open("rb") as log:
        stat = os.fstat(log.fileno())
        if stat.st_mtime < now - 120:
            return None
        log.seek(max(0, stat.st_size - 2 * 1024 * 1024))
        for line in reversed(log.read().splitlines()):
            try:
                record = json.loads(line)
                header = record["header"]
                if header.get("level") != "INFO":
                    continue
                timestamp = datetime.strptime(header["timestamp"], "%H:%M:%S.%f")
            except (ValueError, KeyError, TypeError, AttributeError):
                continue
            match = re.fullmatch(
                r"Session created: ([a-z0-9-]+) \(UUID: ([a-f0-9]+)\.\.\., .*\)",
                record.get("body", {}).get("message", ""),
            )
            if not match or match[1] != session_name:
                continue
            # Docker runs in UTC. Compare seconds since midnight across a rollover.
            seconds = timestamp.hour * 3600 + timestamp.minute * 60 + timestamp.second
            age = (now - seconds) % 86400
            if age <= 120:
                return f"{now - age} {match[1]} {match[2]}".encode("ascii")
    return None


def notify(session_name):
    now = int(time.time())
    session = find_recent_creation(session_name, now)
    if session is None:
        return 404

    with closing(sqlite3.connect("/acds/rings.db")) as rings, rings:
        rings.execute(
            "CREATE TABLE IF NOT EXISTS rings (id BLOB PRIMARY KEY, sent_at INTEGER NOT NULL)"
        )
        rings.execute("DELETE FROM rings WHERE sent_at < ?", (now - 86400,))
        if rings.execute("SELECT 1 FROM rings WHERE id = ?", (session,)).fetchone():
            return 204
        if rings.execute(
            "SELECT 1 FROM rings WHERE sent_at > ? LIMIT 1", (now - 30,)
        ).fetchone():
            return 429
        token = os.environ.get("PUSHOVER_APP_TOKEN")
        user = os.environ.get("PUSHOVER_USER_KEY")
        if not token or not user:
            return 503
        join = urlencode(
            {"session": session_name, "signalingUrl": PUBLIC_ACDS, "connect": "true"}
        )
        request = Request(
            "https://api.pushover.net/1/messages.json",
            data=urlencode(
                {
                    "token": token,
                    "user": user,
                    "title": "Video call from zfo.gg",
                    "message": f"Session: {session_name}\nascii-chat --discovery-service {NATIVE_ACDS} {session_name}",
                    "url": f"{CALL_ORIGIN}/discovery?{join}",
                    "url_title": "Answer in ascii-chat",
                }
            ).encode(),
        )
        with urlopen(request, timeout=8):
            rings.execute(
                "INSERT INTO rings (id, sent_at) VALUES (?, ?)", (session, now)
            )
    return 204


class RingHandler(BaseHTTPRequestHandler):
    timeout = 10

    def do_OPTIONS(self):
        origin = self.headers.get("Origin")
        if self.path != "/ring" or origin != CALL_ORIGIN:
            self.send_error(403)
            return
        self.send_response(204)
        self.send_header("Access-Control-Allow-Origin", origin)
        self.send_header("Access-Control-Allow-Methods", "POST, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")
        self.send_header("Access-Control-Max-Age", "600")
        self.send_header("Vary", "Origin")
        self.end_headers()

    def do_POST(self):
        origin = self.headers.get("Origin")
        if self.path != "/ring" or origin != CALL_ORIGIN:
            self.send_error(403)
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
            if not 1 <= length <= 47:
                raise ValueError
            name = self.rfile.read(length).decode("ascii")
            if not re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+){2}", name):
                raise ValueError
        except (ValueError, OSError):
            status = 400
        else:
            try:
                status = notify(name)
            except (OSError, sqlite3.Error) as error:
                self.log_error("Notification failed: %s", type(error).__name__)
                status = 502
        self.send_response(status)
        self.send_header("Access-Control-Allow-Origin", origin)
        self.send_header("Vary", "Origin")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()


if __name__ == "__main__":
    with HTTPServer(("0.0.0.0", 8080), RingHandler) as server:
        server.serve_forever()
