"""Forward a newly created ACDS call to Pushover once per discovery session."""

from contextlib import closing
from http.server import BaseHTTPRequestHandler, HTTPServer
import os
import re
import sqlite3
import time
from urllib.parse import urlencode
from urllib.request import Request, urlopen


CALL_ORIGIN = "https://web.ascii-chat.com"
TAILNET_ACDS = "wss://3pee.egret-sunfish.ts.net/acds"
NATIVE_ACDS = "3pee.egret-sunfish.ts.net:27225"


def notify(session_name):
    now = int(time.time())
    now_ms = time.time_ns() // 1_000_000
    with closing(sqlite3.connect("file:/acds/acds.db?mode=ro", uri=True)) as discovery:
        session = discovery.execute(
            """SELECT session_id FROM sessions
               WHERE session_string = ? AND created_at BETWEEN ? AND ? AND expires_at > ?
               AND EXISTS (SELECT 1 FROM participants
                           WHERE participants.session_string = sessions.session_string)""",
            (session_name, now_ms - 120_000, now_ms, now_ms),
        ).fetchone()
    if session is None:
        return 404

    with closing(sqlite3.connect("/acds/rings.db")) as rings, rings:
        rings.execute(
            "CREATE TABLE IF NOT EXISTS rings (id BLOB PRIMARY KEY, sent_at INTEGER NOT NULL)"
        )
        rings.execute("DELETE FROM rings WHERE sent_at < ?", (now - 86400,))
        if rings.execute("SELECT 1 FROM rings WHERE id = ?", session).fetchone():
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
            {"session": session_name, "signalingUrl": TAILNET_ACDS, "connect": "true"}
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
                "INSERT INTO rings (id, sent_at) VALUES (?, ?)", (*session, now)
            )
    return 204


class RingHandler(BaseHTTPRequestHandler):
    timeout = 10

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
