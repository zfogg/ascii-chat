#!/usr/bin/env python3
"""Exercise interactive ascii-chat sessions under Memcheck on Linux.

Run from the repository root with the locked test environment, for example:
    uv run --frozen python scripts/valgrind-sessions.py --binary build/bin/ascii-chat --logs memory-logs
"""

import argparse
import base64
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import queue
import random
import re
import signal
import socket
import subprocess
import struct
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests" / "python"))

from ascii_chat_tests.terminal import Terminal  # noqa: E402
from ascii_chat_tests.jsonrpc import JsonRpcProcess  # noqa: E402


class Session:
    def __init__(
        self,
        binary: Path,
        logs: Path,
        name: str,
        args: list[str],
        environment=None,
        log_level="debug",
    ):
        self.name = name
        self.log = logs / f"{name}.app.log"
        self.valgrind = logs / f"{name}.valgrind.log"
        self.output = logs / f"{name}.terminal.log"
        self.log.write_text("")
        self.valgrind.write_text("")
        child_environment = {
            "HOME": str(logs),
            "XDG_CONFIG_HOME": str(logs),
            "TERM": "xterm-256color",
            "ASCII_CHAT_OTEL_ENABLED_TELEMETRY": "none",
            "ASCII_CHAT_DISABLE_FIRST_USE": "1",
            "ASCII_CHAT_INSECURE_NO_HOST_IDENTITY_CHECK": "1",
            "ASCII_CHAT_QUESTION_PROMPT_RESPONSE": "y;y;y;y;y",
            "ASCII_CHAT_TEST_UPDATE_LATEST_VERSION": "v99.0.0",
            "ASCII_CHAT_TEST_UPDATE_SLOW": "1",
            "ASCII_CHAT_UPDATE_CACHE_DIR": str(logs / "update-cache"),
        }
        child_environment.update(environment or {})
        command = [
            "valgrind",
            "--leak-check=full",
            "--show-leak-kinds=all",
            "--errors-for-leak-kinds=definite,possible",
            "--error-exitcode=97",
            *(
                ["--track-origins=yes"]
                if os.environ.get("VALGRIND_TRACK_ORIGINS")
                else []
            ),
            f"--log-file={self.valgrind}",
            str(binary),
            "--no-check-update",
            "--log-level",
            log_level,
            "--log-file",
            str(self.log),
            *args,
        ]
        self.terminal = Terminal(
            command, rows=55, cols=180, environment=child_environment
        )

    @staticmethod
    def transient_notice(text: str) -> bool:
        return (
            "Server Public Identity" in text
            or "Session Host Changed" in text
            or ("Error (" in text and "Details:" in text)
        )

    def wait_screen(
        self, predicate, description: str, timeout: float = 120, retry_key: str = ""
    ):
        deadline = time.monotonic() + timeout
        dismiss_after = 0.0
        retry_after = time.monotonic() + 15
        text = ""
        while time.monotonic() < deadline:
            text = self.terminal.pump(0.2)
            if self.transient_notice(text):
                if time.monotonic() >= dismiss_after:
                    self.terminal.write("\r")
                    dismiss_after = time.monotonic() + 2
            elif predicate(text):
                return text
            elif retry_key and time.monotonic() >= retry_after:
                self.terminal.write(retry_key)
                retry_after = time.monotonic() + 15
            if not self.terminal.process.isalive():
                break
        self.output.with_suffix(".screen.txt").write_text(text, encoding="utf-8")
        raise AssertionError(
            f"{self.name}: {description}\n{text}\n{self.read_log()[-4000:]}"
        )

    def read_log(self):
        return self.log.read_text(encoding="utf-8", errors="replace")

    def wait_log(self, message: str, timeout: float = 120, offset: int = 0):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            self.terminal.pump(0.1)
            if message in self.read_log()[offset:]:
                return
            if not self.terminal.process.isalive():
                break
        raise AssertionError(
            f"{self.name}: missing log message {message!r}\n{self.read_log()[-4000:]}"
        )

    def key_log(self, key: str, message: str | tuple[str, ...]):
        messages = (message,) if isinstance(message, str) else message
        offset = len(self.read_log())
        raw_offset = len(self.terminal.raw)
        self.terminal.write(key)
        deadline = time.monotonic() + 60
        retry_at = time.monotonic() + 15
        retried = False
        dismiss_after = 0.0
        while time.monotonic() < deadline:
            screen = self.terminal.pump(0.1)
            if any(expected in self.read_log()[offset:] for expected in messages):
                break
            if not self.terminal.process.isalive():
                break
            if time.monotonic() >= dismiss_after and self.transient_notice(screen):
                self.terminal.write("\r")
                dismiss_after = time.monotonic() + 2
                retry_at = time.monotonic() + 2
                retried = False
            if not retried and time.monotonic() >= retry_at:
                self.terminal.write(key)
                retried = True
        else:
            self.output.with_suffix(".screen.txt").write_text(
                "\n".join(self.terminal.screen.display), encoding="utf-8"
            )
            raise AssertionError(
                f"{self.name}: {key!r} did not produce {message!r}\n{self.read_log()[-4000:]}"
            )
        if not any(expected in self.read_log()[offset:] for expected in messages):
            raise AssertionError(f"{self.name}: exited before handling {key!r}")
        # The visualization branch publishes its own frames without the
        # normal LIVE_FRAME diagnostic. In every case require terminal output
        # after the input, not merely a successful option-set log message.
        self.wait_screen(
            lambda _: "\x1b[?2026l" in "".join(self.terminal.raw[raw_offset:]),
            f"no frame presented after {key!r}",
        )
        return next(
            expected for expected in messages if expected in self.read_log()[offset:]
        )

    def show(self, key: str, label: str | tuple[str, ...]):
        labels = (label,) if isinstance(label, str) else label
        raw_offset = len(self.terminal.raw)
        self.terminal.write(key)
        self.wait_screen(
            lambda text: any(
                title in text or title in "".join(self.terminal.raw[raw_offset:])
                for title in labels
            ),
            f"missing {label} after {key!r}",
            retry_key=key,
        )
        print(f"{self.name}: opened {label}", flush=True)

    def stop(self):
        error = None
        try:
            if self.terminal.process.isalive():
                self.terminal.write("q")
            # Slow CI runners can spend over a minute draining rendering and
            # capture threads under Memcheck before the final leak check.
            deadline = time.monotonic() + 240
            fallback = time.monotonic() + 150
            next_retry = time.monotonic() + 15
            signaled = False
            while self.terminal.process.isalive() and time.monotonic() < deadline:
                self.terminal.pump(0.1)
                now = time.monotonic()
                if not signaled and now >= next_retry and now < fallback:
                    self.terminal.write("q")
                    next_retry = now + 15
                if not signaled and now >= fallback:
                    os.kill(self.terminal.process.pid, signal.SIGTERM)
                    signaled = True
            if self.terminal.process.isalive():
                raise AssertionError(f"{self.name}: did not shut down cleanly")
            self.terminal.process.close()
            code = self.terminal.process.exitstatus
            report = self.valgrind.read_text(encoding="utf-8", errors="replace")
            if code != 0 or not re.search(r"ERROR SUMMARY: 0 errors from ", report):
                raise AssertionError(
                    f"{self.name}: exit={code}; Valgrind report:\n{report[-12000:]}"
                )
        except BaseException as exc:
            error = exc
        finally:
            self.terminal.pump(0.2)
            self.output.write_text("".join(self.terminal.raw), encoding="utf-8")
            self.terminal.close()
        if error:
            raise error


UPDATE_PANEL_TITLES = (
    "Check for updates",
    "Update available",
    "You're up to date",
    "Update check unavailable",
)


def exercise_update_panel(session: Session):
    session.show("\x1b[24~", UPDATE_PANEL_TITLES)
    session.terminal.write("\x1b")
    session.wait_screen(
        lambda text: all(title not in text for title in UPDATE_PANEL_TITLES),
        "update screen did not close",
    )


def exercise_screen(
    session: Session,
    *,
    stats_available: bool = False,
    frame_marker: str = "LIVE_FRAME:",
):
    session.wait_log(frame_marker)
    session.wait_screen(
        lambda text: sum(bool(line.strip()) for line in text.splitlines()) >= 10,
        "synthetic video did not render",
    )
    # Connection and device notices can cover the media screen even after its
    # first frame is published. Dismiss a notice before sending shortcuts.
    session.terminal.write("\r")
    session.terminal.pump(1)
    session.key_log("\x1b[A", "Volume UP:")
    session.key_log("\x1b[B", "Volume DOWN:")
    first_mute = session.key_log("m", ("Unmuted:", "Muted:"))
    second_mute = session.key_log("m", ("Unmuted:", "Muted:"))
    if first_mute == second_mute:
        raise AssertionError(f"{session.name}: mute did not toggle in both directions")
    for key, message, count in [
        ("c", "Color mode:", 4),
        ("f", "Color filter:", 13),
        ("r", "Render mode:", 3),
        ("R", "Text renderer:", 2),
        ("S", "Frame stabilization:", 2),
        ("x", "Horizontal flip:", 2),
        ("y", "Vertical flip:", 2),
        ("w", "Face follow:", 2),
        ("1", "Matrix rain effect:", 2),
        ("2", "Audio waveform:", 2),
        ("3", "Audio frequency display:", 2),
        ("z", "Zalgo intensity:", 2),
        ("-", "FPS counter:", 2),
    ]:
        for _ in range(count):
            session.key_log(key, message)
    session.show("?", "Keyboard Shortcuts")
    session.terminal.write("?")
    session.wait_screen(
        lambda text: "Keyboard Shortcuts" not in text, "help did not close"
    )
    if stats_available:
        session.show("=", "LIVE STATS")
        session.show("?", "Statistics Keyboard Shortcuts")
        session.show("?", "LIVE STATS")
        session.terminal.write("=")
        session.wait_screen(
            lambda text: "LIVE STATS" not in text, "stats did not close"
        )
    # Mirror intentionally does not start the statistics keyboard worker.
    session.show("0", "Sync primitives")
    session.show("?", "Sync Viewer Keyboard Shortcuts")
    session.show("?", "Sync primitives")
    session.terminal.write("0")
    session.wait_screen(
        lambda text: "Sync primitives" not in text, "sync did not close"
    )
    session.show("]", "search logs")
    session.show("?", "Log Viewer Keyboard Controls")
    session.show("?", "search logs")
    session.terminal.write("]")
    session.wait_screen(lambda text: "search logs" not in text, "logs did not close")
    session.show("`", "errno stacks")
    session.show("?", "Error Stacks Keyboard Shortcuts")
    session.show("?", "errno stacks")
    session.terminal.write("`")
    session.wait_screen(
        lambda text: "errno stacks" not in text, "errno stacks did not close"
    )
    session.show("o", "Open media:")
    session.show("?", "Media Input Keyboard Shortcuts")
    session.terminal.write("?")
    session.wait_screen(
        lambda text: "Open media:" in text, "media picker did not return"
    )
    session.terminal.write("\x1b")
    session.wait_screen(
        lambda text: "Open media:" not in text, "media picker did not close"
    )
    exercise_update_panel(session)


def free_port() -> int:
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


def exercise_server_tui(session: Session):
    session.wait_screen(
        lambda text: "ascii-chat" in text and "search logs" in text,
        "server status screen did not appear",
    )
    session.show("?", "Keyboard Shortcuts")
    session.show("=", "LIVE STATS")
    session.show("?", "Statistics Keyboard Shortcuts")
    session.show("?", "LIVE STATS")
    session.show("0", "Sync primitives")
    session.show("?", "Sync Viewer Keyboard Shortcuts")
    session.show("=", "LIVE STATS")
    session.terminal.write("]")
    session.wait_screen(
        lambda text: "LIVE STATS" not in text and "search logs" in text,
        "log viewer did not replace stats",
    )
    session.show("?", "Log Viewer Keyboard Controls")
    session.show("=", "LIVE STATS")
    session.terminal.write("=")
    session.wait_screen(lambda text: "LIVE STATS" not in text, "stats did not close")
    exercise_update_panel(session)
    session.show("`", "errno stacks")
    session.show("?", "Error Stacks Keyboard Shortcuts")
    session.show("=", "LIVE STATS")
    session.terminal.write("=")
    session.wait_screen(lambda text: "LIVE STATS" not in text, "stats did not close")


def make_video_fixture(logs: Path) -> Path:
    video = logs / "moving.mp4"
    subprocess.run(
        [
            "ffmpeg",
            "-hide_banner",
            "-loglevel",
            "error",
            "-y",
            "-f",
            "lavfi",
            "-i",
            "testsrc=size=96x64:rate=10",
            "-f",
            "lavfi",
            "-i",
            "sine=frequency=440:sample_rate=48000",
            "-t",
            "4",
            "-c:v",
            "mpeg4",
            "-c:a",
            "aac",
            str(video),
        ],
        check=True,
        timeout=60,
    )
    return video


def media_sessions(binary: Path, logs: Path):
    # Generate a deterministic asymmetric still and a short moving clip with
    # audio; keep them with the logs for reproducing failures.
    image = logs / "gradient.ppm"
    width, height = 96, 64
    pixels = bytes(
        component
        for y in range(height)
        for x in range(width)
        for component in (
            x * 255 // (width - 1),
            y * 255 // (height - 1),
            255 if x < 24 else 0,
        )
    )
    image.write_bytes(f"P6\n{width} {height}\n255\n".encode() + pixels)
    video = make_video_fixture(logs)
    served = threading.Event()

    class Handler(SimpleHTTPRequestHandler):
        def do_GET(self):
            if self.path == "/moving.mp4":
                served.set()
            super().do_GET()

        def log_message(self, format, *args):
            pass

    http = ThreadingHTTPServer(("127.0.0.1", 0), partial(Handler, directory=str(logs)))
    thread = threading.Thread(target=http.serve_forever, daemon=True)
    thread.start()
    try:
        sources = [
            ("file", ["--file", str(video)]),
            ("http", ["--url", f"http://127.0.0.1:{http.server_port}/moving.mp4"]),
        ]
        for name, source in sources:
            session = Session(
                binary,
                logs,
                f"mirror-{name}",
                [
                    "mirror",
                    *source,
                    *(["--loop"] if name == "file" else []),
                    "--audio=true",
                    "--audio-capture-source",
                    "media",
                    "--no-audio-playback",
                    "--fps",
                    "5",
                    "--color-mode",
                    "none",
                    "--splash-screen=false",
                ],
            )
            try:
                session.wait_log("LIVE_FRAME:")
                session.wait_log("Audio: read")
                session.wait_screen(
                    lambda text: (
                        sum(bool(line.strip()) for line in text.splitlines()) >= 10
                    ),
                    f"{name} video did not render",
                )
                if name == "http" and not served.wait(10):
                    raise AssertionError("HTTP fixture was not requested")
                if name == "file":
                    before = len(session.read_log())
                    session.terminal.write(" ")
                    session.wait_log("Paused", offset=before)
                    before = len(session.read_log())
                    session.terminal.write(" ")
                    session.wait_log("Playing", offset=before)
                    session.wait_log("LIVE_FRAME:", offset=before)
                session.show("o", "Open media:")
                session.terminal.write(str(image))
                session.wait_screen(
                    lambda text: image.name in text, "media path was not entered"
                )
                before = len(session.read_log())
                session.terminal.write("\r")
                session.wait_log(f"Opened media: {image}", offset=before)
                session.wait_log("LIVE_FRAME:", offset=before)
            finally:
                session.stop()
    finally:
        http.shutdown()
        http.server_close()
        thread.join(timeout=10)

    recording = logs / "rendered-ascii.gif"
    session = Session(
        binary,
        logs,
        "mirror-recording",
        [
            "mirror",
            "--file",
            str(video),
            "--loop",
            "--audio=false",
            "--render-file",
            str(recording),
            "--width",
            "40",
            "--height",
            "20",
            "--fps",
            "5",
            "--color-mode",
            "none",
            "--splash-screen=false",
        ],
    )
    try:
        session.wait_log("LIVE_FRAME:")
        session.terminal.pump(3)
    finally:
        session.stop()
    probe = subprocess.run(
        [
            "ffprobe",
            "-v",
            "error",
            "-count_frames",
            "-select_streams",
            "v:0",
            "-show_entries",
            "stream=codec_name,width,height,nb_read_frames",
            "-of",
            "json",
            str(recording),
        ],
        check=True,
        capture_output=True,
        text=True,
        timeout=30,
    )
    streams = json.loads(probe.stdout).get("streams", [])
    if not streams or int(streams[0].get("nb_read_frames", 0)) < 1:
        raise AssertionError("ASCII recording did not produce a video stream")


def playback_session(binary: Path, logs: Path):
    video = logs / "moving.mp4"
    if not video.exists():
        video = make_video_fixture(logs)
    cleanup = logs / "alsa-cleanup.so"
    subprocess.run(
        [
            "cc",
            "-shared",
            "-fPIC",
            str(ROOT / "scripts/valgrind-alsa-cleanup.c"),
            "-lasound",
            "-o",
            str(cleanup),
        ],
        check=True,
        timeout=60,
    )
    with tempfile.TemporaryDirectory(prefix="ascii-vg-pulse-") as directory:
        pulse = Path(directory)
        runtime = pulse / "runtime"
        runtime.mkdir()
        socket_path = pulse / "native"
        config = pulse / "server.pa"
        config.write_text(
            f"load-module module-native-protocol-unix socket={socket_path} auth-anonymous=1\n"
            "load-module module-null-sink sink_name=valgrind_null\n"
            "set-default-sink valgrind_null\n",
            encoding="utf-8",
        )
        alsa = logs / "alsa-pulse.conf"
        alsa.write_text("pcm.!default { type pulse }\nctl.!default { type pulse }\n")
        pulse_env = os.environ.copy()
        pulse_env.update(HOME=str(pulse), PULSE_RUNTIME_PATH=str(runtime))
        pulse_library_path = os.environ.get("ASCIICHAT_VALGRIND_PULSE_LD_LIBRARY_PATH")
        if pulse_library_path:
            pulse_env["LD_LIBRARY_PATH"] = pulse_library_path
        command = [
            os.environ.get("ASCIICHAT_VALGRIND_PULSEAUDIO", "pulseaudio"),
            "-n",
            "--daemonize=no",
            "--use-pid-file=no",
            "--exit-idle-time=-1",
            "--log-target=stderr",
            f"--file={config}",
        ]
        modules = os.environ.get("ASCIICHAT_VALGRIND_PULSE_MODULE_DIR")
        if modules:
            command.append(f"--dl-search-path={modules}")
        with (logs / "pulseaudio.log").open("w") as output:
            server = subprocess.Popen(
                command, env=pulse_env, stdout=output, stderr=output
            )
            try:
                deadline = time.monotonic() + 30
                while not socket_path.exists() and time.monotonic() < deadline:
                    if server.poll() is not None:
                        break
                    time.sleep(0.1)
                if not socket_path.exists():
                    raise AssertionError(
                        "private PulseAudio server did not open its socket"
                    )
                preload = str(cleanup)
                if os.environ.get("LD_PRELOAD"):
                    preload += ":" + os.environ["LD_PRELOAD"]
                session = Session(
                    binary,
                    logs,
                    "mirror-playback",
                    [
                        "mirror",
                        "--file",
                        str(video),
                        "--loop",
                        "--audio=true",
                        "--audio-capture-source",
                        "media",
                        "--fps",
                        "2",
                        "--splash-screen=false",
                    ],
                    environment={
                        "PULSE_SERVER": f"unix:{socket_path}",
                        "ALSA_CONFIG_PATH": str(alsa),
                        "LD_PRELOAD": preload,
                    },
                )
                try:
                    session.wait_log("Output stream opened")
                    session.wait_log("Audio: read")
                    session.wait_log("LIVE_FRAME:")
                    session.terminal.pump(3)
                finally:
                    session.stop()
            finally:
                server.terminate()
                try:
                    server.wait(timeout=15)
                except subprocess.TimeoutExpired:
                    server.kill()
                    server.wait()


def server_session(
    binary: Path,
    logs: Path,
    transport: str,
    encrypted: bool,
    tls=None,
    *,
    tui_only=False,
):
    tcp, websocket = free_port(), free_port()
    while websocket == tcp:
        websocket = free_port()
    name = (
        "server-ui"
        if tui_only
        else f"{transport}-{'encrypted' if encrypted else 'plain'}"
    )
    security = (
        ["--password", "memory-ci-loopback", "--encrypt"]
        if encrypted
        else ["--no-encrypt", "--no-auth"]
    )
    quic = free_port()
    server_extra = (
        ["--quic-bind-address", "127.0.0.1", "--quic-port", str(quic)] if tls else []
    )
    server_environment = (
        {"ASCII_CHAT_TLS_CERT": str(tls[0]), "ASCII_CHAT_TLS_KEY": str(tls[1])}
        if tls
        else {}
    )
    server = Session(
        binary,
        logs,
        f"{name}-server",
        [
            "server",
            "127.0.0.1",
            "--port",
            str(tcp),
            "--websocket-port",
            str(websocket),
            "--status-screen=true" if tui_only else "--status-screen=false",
            *security,
            *server_extra,
        ],
        environment=server_environment,
        log_level=os.environ.get("VALGRIND_SERVER_LOG_LEVEL", "info"),
    )
    clients: list[Session] = []
    errors: list[BaseException] = []
    stopping: list[threading.Thread] = []
    serial = 0
    destination = {
        "tcp": f"127.0.0.1:{tcp}",
        "websocket": f"ws://127.0.0.1:{websocket}",
        "quic": f"quic://127.0.0.1:{quic}",
    }[transport]

    def start_client(*, audio_test=False):
        nonlocal serial
        if serial == 0:
            audio = [
                "--audio=true",
                "--audio-capture-source",
                "remote",
                "--no-audio-playback",
            ]
        elif audio_test:
            audio = ["--test-audio", "--no-audio-playback"]
        else:
            audio = ["--audio=false"]
        dimensions = ["--width", "80", "--height", "30"]
        client = Session(
            binary,
            logs,
            f"{name}-client-{serial}",
            [
                "client",
                destination,
                "--test-pattern",
                *audio,
                *dimensions,
                "--video-codec",
                "raw",
                "--fps",
                "2",
                "--color-mode",
                "none",
                "--splash-screen=false",
                "--reconnect-attempts",
                "0",
                *security,
                *(["--tls-ca-cert", str(tls[0])] if tls else []),
            ],
        )
        serial += 1
        clients.append(client)
        return client

    def stop_client(client):
        try:
            client.stop()
        except BaseException as exc:
            errors.append(exc)

    try:
        server.wait_log("Server accepting connections", timeout=600)
        if tui_only:
            exercise_server_tui(server)
            return
        first = start_client()
        first.wait_log("CLIENT_CONNECTION_RUNNING")
        first.wait_log("DISPLAY_RENDER_RETURNED: frame was rendered")
        exercise_screen(
            first,
            stats_available=True,
            frame_marker="DISPLAY_RENDER_RETURNED: frame was rendered",
        )
        audio_offset = len(first.read_log())
        audio_client = start_client(audio_test=True)
        audio_client.wait_log("CLIENT_CONNECTION_RUNNING")
        audio_client.wait_log("Queued Opus batch")
        first.wait_log("CLIENT AUDIO RECV", offset=audio_offset)
        # Exercise audio with the two baseline peers, then stop its 50 Hz
        # stream before stressing connection churn under Memcheck.
        clients.remove(audio_client)
        audio_client.stop()
        # The interactive client receives a 50 Hz audio stream as well. Stop
        # it after exercising audio and controls, then use video-only baseline
        # peers for churn so Memcheck can keep up with their reliable traffic.
        clients.remove(first)
        first.stop()
        first = start_client()
        first.wait_log("CLIENT_CONNECTION_RUNNING")
        first.wait_log("DISPLAY_RENDER_RETURNED: frame was rendered")
        second = start_client()
        second.wait_log("CLIENT_CONNECTION_RUNNING")
        departing = start_client()
        departing.wait_log("CLIENT_CONNECTION_RUNNING")
        # Memcheck startup can exceed the entire churn interval. Start one
        # process through early initialization and measure its actual join
        # inside the interval, rather than counting process creation as a join.
        joining = start_client()
        joining.wait_log("[CLIENT_LIKE_LOOP] Starting connection loop")
        os.kill(joining.terminal.process.pid, signal.SIGSTOP)
        connection_marker = {
            "tcp": "PCONN: Successfully connected",
            "websocket": "WebSocket CLIENT_ESTABLISHED",
            "quic": "using native QUIC",
        }[transport]
        try:
            if any(
                marker in joining.read_log()
                for marker in ("CLIENT_CONNECTION_RUNNING", connection_marker)
            ):
                raise AssertionError(
                    f"{name}: prestarted client connected before churn"
                )
            # Keep two peers connected while a seeded random schedule changes
            # the population. Report the seed so failures can be reproduced.
            rng = random.Random(0xA5C11)
            print(f"{name}: client churn seed 0xA5C11", flush=True)
            started = time.monotonic()
        finally:
            os.kill(joining.terminal.process.pid, signal.SIGCONT)
        disconnected = 0
        started_during_churn: list[Session] = [joining]
        connected_during_churn: set[str] = set()

        clients.remove(departing)
        disconnected += 1
        worker = threading.Thread(target=stop_client, args=(departing,))
        stopping.append(worker)
        worker.start()
        while time.monotonic() - started < 10:
            stopping[:] = [worker for worker in stopping if worker.is_alive()]
            for client in started_during_churn:
                if connection_marker in client.read_log():
                    connected_during_churn.add(client.name)
            active = len(clients)
            if active + len(stopping) < 4 and (
                active == 2 or rng.choice((True, False))
            ):
                started_during_churn.append(start_client())
            elif active > 2:
                connected = [
                    client
                    for client in clients[2:]
                    if "CLIENT_CONNECTION_RUNNING" in client.read_log()
                ]
                if not connected:
                    time.sleep(0.2)
                    continue
                client = rng.choice(connected)
                clients.remove(client)
                disconnected += 1
                worker = threading.Thread(target=stop_client, args=(client,))
                stopping.append(worker)
                worker.start()
            time.sleep(rng.uniform(0.3, 1.0))
        for worker in stopping:
            worker.join()
        if not disconnected:
            raise AssertionError(
                f"{name}: no additional client connected and disconnected during churn"
            )
        if not connected_during_churn:
            raise AssertionError(f"{name}: no new client connected during churn")
        if (
            not first.terminal.process.isalive()
            or not second.terminal.process.isalive()
        ):
            raise AssertionError(f"{name}: a baseline client disconnected during churn")
        for client in clients[2:]:
            client.wait_log("CLIENT_CONNECTION_RUNNING")
            if client.name.endswith("-client-2"):
                client.wait_log("Queued Opus batch")
        first.wait_log("DISPLAY_RENDER_RETURNED: frame was rendered")
    finally:
        for worker in stopping:
            worker.join()
        # Shut down peers together so slow Memcheck teardown of one client
        # does not leave the others idle long enough to hit transport deadlines.
        remaining = [
            threading.Thread(target=stop_client, args=(client,)) for client in clients
        ]
        for worker in remaining:
            worker.start()
        for worker in remaining:
            worker.join()
        try:
            server.stop()
        except BaseException as exc:
            errors.append(exc)
        if errors:
            raise ExceptionGroup(f"{name} shutdown failures", errors)


def discovery_session(binary: Path, logs: Path):
    identity = logs / "discovery-identity"
    identity.write_bytes(
        bytes.fromhex(
            "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60"
            "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"
        )
    )
    identity.chmod(0o600)
    public_key = bytes.fromhex(
        "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"
    )
    key_type = b"ssh-ed25519"
    ssh_blob = (
        struct.pack(">I", len(key_type))
        + key_type
        + struct.pack(">I", len(public_key))
        + public_key
    )
    known_key = logs / "discovery-identity.pub"
    known_key.write_text("ssh-ed25519 " + base64.b64encode(ssh_blob).decode() + "\n")
    ports = set()
    while len(ports) < 3:
        ports.add(free_port())
    acds_port, ws_port, host_port = ports
    services: list[Session] = []
    errors: list[BaseException] = []
    try:
        acds = Session(
            binary,
            logs,
            "discovery-service",
            [
                "discovery-service",
                "127.0.0.1",
                "--key",
                str(identity),
                "--port",
                str(acds_port),
                "--websocket-port",
                str(ws_port),
                "--database",
                ":memory:",
                "--status-screen=true",
            ],
            log_level="info",
        )
        services.append(acds)
        acds.wait_log("Server accepting connections", timeout=600)
        exercise_server_tui(acds)
        common = [
            "--discovery-service",
            "127.0.0.1",
            "--discovery-service-port",
            str(acds_port),
            "--discovery-service-key",
            str(known_key),
            "--test-pattern",
            "--no-audio-playback",
            "--video-codec",
            "raw",
            "--fps",
            "2",
            "--width",
            "80",
            "--height",
            "30",
            "--color-mode",
            "none",
            "--splash-screen=false",
            "--webrtc-skip-stun",
            "--webrtc-disable-turn",
            "--webrtc-bind-address",
            "127.0.0.1",
            "--webrtc-ice-timeout",
            "60000",
        ]
        host = Session(
            binary,
            logs,
            "discovery-host",
            [
                *common,
                "--audio=true",
                "--audio-capture-source",
                "remote",
                "--port",
                str(host_port),
            ],
        )
        services.append(host)
        host.wait_log("Session created:")
        match = re.search(r"Session created: ([a-z]+-[a-z]+-[a-z]+)", host.read_log())
        if not match:
            raise AssertionError("discovery host did not publish its session name")
        exercise_screen(host, stats_available=True, frame_marker="MEDIA_PRESENT_CALL:")
        client = Session(
            binary,
            logs,
            "discovery-client",
            [
                match.group(1),
                *common,
                "--audio=true",
                "--audio-capture-source",
                "remote",
            ],
        )
        services.append(client)
        client.wait_log("WebRTC Media Channel ACTIVE", timeout=180)
        deadline = time.monotonic() + 180
        while time.monotonic() < deadline:
            host.terminal.pump(0.1)
            client.terminal.pump(0.1)
            if any(
                "Frame received from client" in peer.read_log()
                for peer in (host, client)
            ):
                break
            if (
                not host.terminal.process.isalive()
                or not client.terminal.process.isalive()
            ):
                raise AssertionError(
                    "a discovery participant exited before exchanging video"
                )
        else:
            raise AssertionError("discovery participants did not exchange video")

        def join(name: str, *options: str) -> Session:
            peer = Session(binary, logs, name, [match.group(1), *common, *options])
            services.append(peer)
            return peer

        audio = join("discovery-audio", "--test-audio")
        audio.wait_log("WebRTC Media Channel ACTIVE", timeout=180)
        audio_deadline = time.monotonic() + 180
        while time.monotonic() < audio_deadline:
            audio.terminal.pump(0.1)
            if any(
                marker in audio.read_log()
                for marker in (
                    "Discovery sent Opus audio",
                    "Discovery captured host audio",
                )
            ):
                break
            if not audio.terminal.process.isalive():
                break
        else:
            raise AssertionError(
                "discovery audio participant did not send or capture audio"
            )
        if not any(
            marker in audio.read_log()
            for marker in ("Discovery sent Opus audio", "Discovery captured host audio")
        ):
            raise AssertionError(
                "discovery audio participant exited before sending audio"
            )
        audio.stop()
        services.remove(audio)

        departing = join("discovery-departing", "--audio=false")
        departing.wait_log("WebRTC Media Channel ACTIVE", timeout=180)
        joining = join("discovery-joining", "--audio=false")
        joining.wait_log("Discovery state: JOINING_SESSION", timeout=180)
        os.kill(joining.terminal.process.pid, signal.SIGSTOP)
        marker = "WebRTC session detected"
        try:
            if marker in joining.read_log():
                raise AssertionError("discovery peer joined before churn")
            rng = random.Random(0xA5C11)
            join_at = rng.uniform(0.2, 1.0)
            leave_at = rng.uniform(1.0, 2.0)
            print("discovery: client churn seed 0xA5C11", flush=True)
            started = time.monotonic()
            time.sleep(join_at)
        finally:
            os.kill(joining.terminal.process.pid, signal.SIGCONT)
        time.sleep(max(0, started + leave_at - time.monotonic()))
        stop_errors: list[BaseException] = []

        def stop_departing():
            try:
                departing.stop()
            except BaseException as exc:
                stop_errors.append(exc)

        worker = threading.Thread(target=stop_departing)
        worker.start()
        joined = False
        try:
            while time.monotonic() - started < 10:
                joined |= marker in joining.read_log()
                if (
                    not host.terminal.process.isalive()
                    or not client.terminal.process.isalive()
                ):
                    raise AssertionError(
                        "a baseline discovery participant disconnected during churn"
                    )
                time.sleep(0.1)
        finally:
            worker.join()
            services.remove(departing)
        if stop_errors:
            raise ExceptionGroup("discovery departing participant", stop_errors)
        if not joined:
            raise AssertionError("no discovery participant joined during churn")
        joining.wait_log("WebRTC Media Channel ACTIVE", timeout=180)
    finally:

        def stop_service(service):
            try:
                service.stop()
            except BaseException as exc:
                errors.append(exc)

        # Stop all participants together, then stop signaling after they have
        # left. This avoids repeatedly migrating the host during final teardown.
        participants = [
            threading.Thread(target=stop_service, args=(service,))
            for service in services[1:]
        ]
        for worker in participants:
            worker.start()
        for worker in participants:
            worker.join()
        if services:
            stop_service(services[0])
        if errors:
            raise ExceptionGroup("discovery shutdown failures", errors)


def service_sessions(binary: Path, logs: Path):
    def chunk(kind, payload):
        return (
            struct.pack(">I", len(payload))
            + kind
            + payload
            + struct.pack(">I", zlib.crc32(kind + payload))
        )

    width, height = 96, 48
    pixels = bytes(
        value
        for y in range(height)
        for x in range(width)
        for value in (
            x * 255 // (width - 1),
            y * 255 // (height - 1),
            255 if x < 24 else 0,
        )
    )
    scanlines = b"".join(
        b"\0" + pixels[y * width * 3 : (y + 1) * width * 3] for y in range(height)
    )
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(scanlines))
        + chunk(b"IEND", b"")
    )
    image = logs / "mcp-input.png"
    image.write_bytes(png)
    mcp_report = logs / "mcp.valgrind.log"
    mcp_report.write_text("")
    environment = {
        key: value
        for key, value in os.environ.items()
        if not key.startswith("ASCII_CHAT_")
    }
    environment.update(
        HOME=str(logs),
        XDG_CONFIG_HOME=str(logs),
        ASCII_CHAT_OTEL_ENABLED_TELEMETRY="none",
    )
    command = [
        "valgrind",
        "--leak-check=full",
        "--show-leak-kinds=all",
        "--errors-for-leak-kinds=definite,possible",
        "--error-exitcode=97",
        f"--log-file={mcp_report}",
        str(binary),
        "--no-check-update",
        "mcp-server",
    ]
    rpc = JsonRpcProcess(
        command,
        logs / "mcp.stderr.log",
        cwd=logs,
        env=environment,
        count_notifications=False,
    )

    def request(method, params, ident, expected):
        rpc.send_message(
            {"jsonrpc": "2.0", "id": ident, "method": method, "params": params}
        )
        deadline = time.monotonic() + 180
        lines = []
        while time.monotonic() < deadline:
            try:
                line = rpc.lines.get(
                    timeout=min(2, max(0.01, deadline - time.monotonic()))
                )
            except queue.Empty:
                response = "".join(lines)
                if re.search(rf"(?m)^id: {ident}$", response):
                    if (
                        re.search(r"(?m)^error:", response)
                        or "isError: true" in response
                    ):
                        raise AssertionError(f"MCP {method} failed: {response}")
                    if expected in response:
                        return response
                    raise AssertionError(
                        f"MCP {method} response lacks {expected!r}: {response}"
                    )
                continue
            if line is None:
                raise EOFError(f"MCP exited while handling {method}")
            with (logs / "mcp-output.toon").open("ab") as transcript:
                transcript.write(line)
            lines.append(line.decode("utf-8", errors="replace"))
        raise TimeoutError(f"MCP did not answer {method}")

    try:
        init = request(
            "initialize",
            {
                "protocolVersion": "2024-11-05",
                "capabilities": {},
                "clientInfo": {"name": "valgrind-local", "version": "1"},
            },
            1,
            "serverInfo:",
        )
        if "serverInfo:" not in init:
            raise AssertionError(f"MCP initialization failed: {init}")
        rpc.send_message(
            {"jsonrpc": "2.0", "method": "notifications/initialized", "params": {}}
        )
        listing = request("tools/list", {}, 2, "render_file")
        if "render_file" not in listing:
            raise AssertionError(f"MCP render tool missing: {listing}")
        result = request(
            "tools/call",
            {
                "name": "render_file",
                "arguments": {
                    "path": str(image),
                    "options": {
                        "width": 40,
                        "height": 16,
                        "color-mode": "none",
                        "audio": False,
                        "snapshot": True,
                        "snapshot-delay": 0,
                        "strip-ansi": True,
                    },
                },
            },
            3,
            "ascii:",
        )
        match = re.search(r'(?m)^    ascii: (".*")$', result)
        rendered = (
            re.sub(r"\x1b\[[0-?]*[ -/]*[@-~]", "", json.loads(match.group(1)))
            if match
            else ""
        )
        if len(set(rendered) - {" ", "\n", "\r"}) < 2:
            raise AssertionError(f"MCP did not render the fixture: {result}")
    finally:
        rpc.stdin.close()
        try:
            code = rpc.process.wait(timeout=120)
        except subprocess.TimeoutExpired:
            rpc.process.kill()
            rpc.process.wait()
            raise AssertionError("MCP process did not exit after stdin closed")
        finally:
            rpc.reader.join(timeout=5)
            rpc.stdout.close()
            rpc.stderr.close()
        report = mcp_report.read_text(encoding="utf-8", errors="replace")
        if code != 0 or not re.search(r"ERROR SUMMARY: 0 errors from ", report):
            raise AssertionError(
                f"MCP exit={code}; Valgrind report:\n{report[-12000:]}"
            )

    port = free_port()
    api = Session(
        binary,
        logs,
        "api-server",
        [
            "api-server",
            "--address",
            "127.0.0.1",
            "--port",
            str(port),
            "--max-clients",
            "6",
        ],
        log_level="debug",
    )
    try:
        base = f"http://127.0.0.1:{port}"
        deadline = time.monotonic() + 180
        while True:
            try:
                with urllib.request.urlopen(base + "/health", timeout=2) as response:
                    health = json.load(response)
                break
            except OSError, urllib.error.URLError:
                if time.monotonic() >= deadline or not api.terminal.process.isalive():
                    raise AssertionError(
                        f"API server did not become healthy: {api.read_log()[-4000:]}"
                    )
                time.sleep(0.1)
        if health.get("status") != "ok" or health.get("service") != "ascii-chat-api":
            raise AssertionError(f"Unexpected API health response: {health}")
        request = urllib.request.Request(
            base + "/convert?width=40&height=20&format=text&output=text",
            data=png,
            headers={"Content-Type": "image/png"},
            method="POST",
        )
        try:
            with urllib.request.urlopen(request, timeout=120) as response:
                if response.status != 200 or not response.read().strip():
                    raise AssertionError("API did not render the fixture")
        except urllib.error.HTTPError as error:
            raise AssertionError(
                f"API conversion returned {error.code}: {error.read()!r}"
            ) from error
    finally:
        api.stop()


def palette_sessions(binary: Path, logs: Path):
    for palette in (
        "standard",
        "blocks",
        "digital",
        "minimal",
        "cool",
        "braille",
        "custom",
    ):
        custom = ["--palette-chars", "@%#*+=-:. "] if palette == "custom" else []
        session = Session(
            binary,
            logs,
            f"mirror-palette-{palette}",
            [
                "mirror",
                "--test-pattern",
                "--audio=false",
                "--fps",
                "5",
                "--palette",
                palette,
                "--renderer",
                "luminance",
                *custom,
                "--splash-screen=false",
            ],
        )
        try:
            session.wait_log("LIVE_FRAME:")
            session.wait_screen(
                lambda text: (
                    sum(bool(line.strip()) for line in text.splitlines()) >= 10
                ),
                f"{palette} palette did not render",
            )
            session.terminal.pump(2)
        finally:
            session.stop()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--logs", type=Path, required=True)
    parser.add_argument(
        "--scenario",
        choices=(
            "smoke",
            "mirror",
            "palette",
            "server-ui",
            "media",
            "playback",
            "network",
            "discovery",
            "services",
            "all",
        ),
        default="all",
    )
    parser.add_argument("--transport", choices=("tcp", "websocket", "quic"))
    parser.add_argument("--encryption", choices=("on", "off"))
    args = parser.parse_args()
    if (args.transport or args.encryption) and args.scenario not in ("network", "all"):
        parser.error("--transport and --encryption require the network scenario")
    if args.transport == "quic" and args.encryption == "off":
        parser.error(
            "QUIC requires ACIP encryption; use TCP or WebSocket for crypto-off coverage"
        )
    binary = args.binary.resolve(strict=True)
    logs = args.logs.resolve()
    logs.mkdir(parents=True, exist_ok=True)
    alsa_config = logs / "alsa-null.conf"
    alsa_config.write_text("pcm.!default { type null }\n", encoding="utf-8")
    os.environ["ALSA_CONFIG_PATH"] = str(alsa_config)
    if args.scenario in ("smoke", "mirror", "all"):
        print("Valgrind scenario: mirror", flush=True)
        session = Session(
            binary,
            logs,
            "mirror",
            [
                "mirror",
                "--test-pattern",
                "--test-audio",
                "--no-audio-playback",
                "--fps",
                "5",
                "--color-mode",
                "none",
                "--splash-screen=false",
            ],
        )
        try:
            if args.scenario == "smoke":
                session.wait_log("LIVE_FRAME:")
                session.wait_screen(
                    lambda text: (
                        sum(bool(line.strip()) for line in text.splitlines()) >= 10
                    ),
                    "synthetic video did not render",
                )
            else:
                exercise_screen(session)
        finally:
            session.stop()
    if args.scenario in ("palette", "all"):
        print("Valgrind scenario: palettes", flush=True)
        palette_sessions(binary, logs)
    if args.scenario in ("server-ui", "all"):
        print("Valgrind scenario: server UI", flush=True)
        server_session(binary, logs, "tcp", False, tui_only=True)
    if args.scenario in ("network", "all"):
        cert, key = logs / "localhost-cert.pem", logs / "localhost-key.pem"
        subprocess.run(
            [
                "openssl",
                "req",
                "-x509",
                "-newkey",
                "rsa:2048",
                "-nodes",
                "-days",
                "1",
                "-subj",
                "/CN=127.0.0.1",
                "-addext",
                "subjectAltName=IP:127.0.0.1",
                "-out",
                str(cert),
                "-keyout",
                str(key),
            ],
            check=True,
            capture_output=True,
            timeout=30,
        )
        transports = (
            (args.transport,) if args.transport else ("tcp", "websocket", "quic")
        )
        encryptions = (args.encryption == "on",) if args.encryption else (False, True)
        for transport in transports:
            for encrypted in encryptions:
                if transport == "quic" and not encrypted:
                    print(
                        "QUIC requires ACIP encryption; skipping crypto-off combination",
                        flush=True,
                    )
                    continue
                print(
                    f"Valgrind scenario: {transport} crypto={'on' if encrypted else 'off'}",
                    flush=True,
                )
                server_session(
                    binary,
                    logs,
                    transport,
                    encrypted,
                    (cert, key) if transport == "quic" else None,
                )
    if args.scenario in ("media", "all"):
        print("Valgrind scenario: file and HTTP media", flush=True)
        media_sessions(binary, logs)
    if args.scenario in ("playback", "all"):
        print("Valgrind scenario: audio playback", flush=True)
        playback_session(binary, logs)
    if args.scenario in ("discovery", "all"):
        print("Valgrind scenario: discovery and WebRTC", flush=True)
        discovery_session(binary, logs)
    if args.scenario in ("services", "all"):
        print("Valgrind scenario: MCP and HTTP API", flush=True)
        service_sessions(binary, logs)


if __name__ == "__main__":
    main()
