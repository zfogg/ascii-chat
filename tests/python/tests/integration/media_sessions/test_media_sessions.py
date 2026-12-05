import pytest

"""Exercise file rendering and encrypted loopback sessions without capture hardware.

Run with --binary build/bin/ascii-chat. Uses only Python's standard library.
"""

from ascii_chat_tests.media import ppm_image
from ascii_chat_tests.cli import clean_environment
from ascii_chat_tests.cli import cli_command


import functools
import http.server
import json
import os
from pathlib import Path
import re
import signal
import socket
import subprocess
import sys
import threading
import time
import unittest


import tomllib


from ascii_chat_tests.process import free_port
from ascii_chat_tests.terminal import Terminal


pytestmark = [
    pytest.mark.integration,
    pytest.mark.network,
    pytest.mark.skipif(sys.platform != "linux", reason="Linux media session fixture"),
]


class MediaSessions(unittest.TestCase):
    @pytest.fixture(autouse=True)
    def setup_fixture(self, binary, tmp_path):
        self.binary = str(binary)
        self.root = tmp_path
        self.image = self.root / "pattern.ppm"
        self.image.write_bytes(
            ppm_image(
                96,
                48,
                bytes(
                    channel
                    for _y in range(48)
                    for x in range(96)
                    for channel in (
                        (0, 0, 0)
                        if x < 32
                        else (128, 128, 128)
                        if x < 64
                        else (255, 255, 255)
                    )
                ),
            )
        )
        self.env = clean_environment()
        self.env.update(
            HOME=str(self.root),
            XDG_CONFIG_HOME=str(self.root),
            TERM="xterm-256color",
            ASCII_CHAT_OTEL_ENABLED_TELEMETRY="none",
            ASCII_CHAT_DISABLE_FIRST_USE="1",
        )

    def command(self, *args):
        return cli_command(
            self.binary, "--log-file", str(self.root / "session.log"), *args
        )

    def coverage_profiles(self, pattern):
        coverage_root = os.environ.get("ASCIICHAT_COVERAGE_ROOT")
        if not coverage_root:
            raise AssertionError(
                "Coverage root was not supplied for an instrumented test"
            )
        return {
            path: path.stat().st_mtime_ns for path in Path(coverage_root).rglob(pattern)
        }

    def run_snapshot(self, *args, env=None, cwd=None):
        result = subprocess.run(
            self.command(*args),
            env=env or self.env,
            cwd=cwd,
            capture_output=True,
            timeout=25,
        )
        self.assertEqual(
            result.returncode, 0, result.stderr.decode(errors="replace")[-5000:]
        )
        self.assertGreater(
            len(result.stdout), 100, "Snapshot did not contain a rendered frame"
        )
        return result.stdout

    def test_generated_configuration_loads_in_every_mode(self):
        path = self.root / "generated-roundtrip.toml"
        created = subprocess.run(
            self.command("--config-create", str(path)),
            env=self.env,
            capture_output=True,
            timeout=20,
        )
        self.assertEqual(
            created.returncode, 0, created.stderr.decode(errors="replace")[-3000:]
        )
        for mode in ("mirror", "client", "server", "discovery-service", "mcp-server"):
            with self.subTest(mode=mode):
                result = subprocess.run(
                    self.command("--config", str(path), mode, "--show-capabilities"),
                    env=self.env,
                    capture_output=True,
                    timeout=20,
                )
                self.assertEqual(
                    result.returncode, 0, result.stderr.decode(errors="replace")[-3000:]
                )
        path.write_text("[display]\nzalgo = 0\n", encoding="utf-8")
        invalid = subprocess.run(
            self.command("--config", str(path), "mirror", "--show-capabilities"),
            env=self.env,
            capture_output=True,
            timeout=20,
        )
        self.assertNotEqual(
            invalid.returncode, 0, "strict config accepted an invalid value"
        )

    def test_generated_configuration_is_valid_and_controls_snapshot_dimensions(self):
        result = subprocess.run(
            self.command("--config-create", "-"),
            env=self.env,
            capture_output=True,
            timeout=20,
        )
        self.assertEqual(
            result.returncode, 0, result.stderr.decode(errors="replace")[-3000:]
        )
        template = result.stdout.decode()
        document = tomllib.loads(template)
        self.assertIn("terminal", document)
        self.assertIn("network", document)
        # The unified template includes other modes; select the terminal settings for mirror.
        terminal = re.search(r"(?ms)^\[terminal\]\n.*?(?=^\[|\Z)", template)
        assert terminal is not None
        configured = re.sub(
            r"^width = \d+$", "width = 37", terminal[0], flags=re.MULTILINE
        )
        configured = re.sub(
            r"^height = \d+$", "height = 18", configured, flags=re.MULTILINE
        )
        path = self.root / "generated.toml"
        path.write_text(configured)
        self.assertEqual(tomllib.loads(configured)["terminal"]["width"], 37)
        cases = [
            (["--config", str(path)], [], self.env, 37),
            (
                [f"--config={path}", "--log-level", "warn"],
                [],
                dict(self.env, ASCII_CHAT_WIDTH="31"),
                31,
            ),
            (
                ["--config", str(path)],
                ["--width", "29"],
                dict(self.env, ASCII_CHAT_WIDTH="31"),
                29,
            ),
        ]
        for config_args, cli_args, env, expected_width in cases:
            with self.subTest(width=expected_width):
                frame = self.run_snapshot(
                    *config_args,
                    "mirror",
                    "--file",
                    str(self.image),
                    "--snapshot",
                    "--snapshot-delay",
                    "0",
                    "--splash-screen=false",
                    "--color-mode",
                    "none",
                    "--palette",
                    "custom",
                    "--palette-chars",
                    " .#",
                    *cli_args,
                    env=env,
                )
                frame = re.sub(
                    rb"(.)\x1b\[(\d+)b",
                    lambda match: match[1] * (min(int(match[2]), 500) + 1),
                    frame,
                )
                frame = re.sub(rb"\x1b\[[0-?]*[ -/]*[@-~]", b"", frame)
                rows = [
                    line
                    for line in frame.splitlines()
                    if b"#" in line and set(line) <= set(b" .#")
                ]
                self.assertTrue(
                    rows, "The generated configuration did not produce a rendered frame"
                )
                self.assertTrue(all(len(line) == expected_width for line in rows), rows)

    def test_site_and_search_inputs_use_extractor_but_local_files_do_not(self):
        tools = self.root / "extractor-tools"
        tools.mkdir(exist_ok=True)
        trace = self.root / "extractor-inputs.jsonl"
        extractor = tools / "yt-dlp"
        extractor.write_text(
            f"#!{sys.executable}\n"
            "import json, os, sys\n"
            "if '--version' in sys.argv:\n"
            "    print('2026.01.01')\n"
            "else:\n"
            "    with open(os.environ['EXTRACTOR_TRACE'], 'a') as output:\n"
            "        output.write(json.dumps(sys.argv[-1]) + '\\n')\n"
            "    print(json.dumps({'base': {'url': os.environ['EXTRACTOR_MEDIA']}, 'formats': None}))\n"
        )
        extractor.chmod(0o755)
        handler = functools.partial(
            http.server.SimpleHTTPRequestHandler, directory=str(self.root)
        )
        with http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
            worker = threading.Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                env = dict(
                    self.env,
                    PATH=str(tools) + os.pathsep + self.env.get("PATH", ""),
                    EXTRACTOR_TRACE=str(trace),
                    EXTRACTOR_MEDIA=f"http://127.0.0.1:{server.server_port}/pattern.ppm",
                )
                inputs = [
                    "HtTpS://example.invalid/watch?id=fixture",
                    "ytsearch:ascii fixture",
                ]
                relative_image = self.root / "ytsearch-local.ppm"
                relative_image.write_bytes(self.image.read_bytes())
                for source in [str(self.image), relative_image.name, *inputs]:
                    with self.subTest(source=source):
                        self.run_snapshot(
                            "mirror",
                            "--file",
                            source,
                            "--snapshot",
                            "--snapshot-delay",
                            "0",
                            "--splash-screen=false",
                            "--audio=false",
                            "--width",
                            "40",
                            "--height",
                            "12",
                            env=env,
                            cwd=self.root,
                        )
                self.assertEqual(
                    [json.loads(line) for line in trace.read_text().splitlines()],
                    inputs,
                )
            finally:
                server.shutdown()
                worker.join(timeout=5)

    def test_explicit_configuration_errors_are_fatal(self):
        broken = self.root / "broken.toml"
        broken.write_text("[terminal\nwidth = 37\n")
        for args in (
            ["--config"],
            ["--config="],
            ["--config", str(self.root / "absent.toml")],
            [f"--config={broken}"],
        ):
            with self.subTest(args=args):
                result = subprocess.run(
                    self.command(*args), env=self.env, capture_output=True, timeout=15
                )
                self.assertNotEqual(result.returncode, 0)

    def test_generated_shell_completions_and_manual_preserve_public_options(self):
        markers = {
            "bash": b"complete -F",
            "fish": b"complete -c ascii-chat",
            "zsh": b"compdef",
            "powershell": b"Register-ArgumentCompleter",
        }
        for shell, marker in markers.items():
            with self.subTest(shell=shell):
                result = subprocess.run(
                    self.command("--completions", shell),
                    env=self.env,
                    capture_output=True,
                    timeout=20,
                )
                self.assertEqual(
                    result.returncode, 0, result.stderr.decode(errors="replace")[-3000:]
                )
                self.assertIn(marker, result.stdout)
                for option in (
                    b"color-mode",
                    b"password",
                    b"snapshot",
                    b"discovery-service",
                ):
                    self.assertIn(option, result.stdout)
                path = self.root / f"completion.{shell}"
                written = subprocess.run(
                    self.command("--completions", shell, str(path)),
                    env=self.env,
                    capture_output=True,
                    timeout=20,
                )
                self.assertEqual(
                    written.returncode,
                    0,
                    written.stderr.decode(errors="replace")[-3000:],
                )
                self.assertEqual(path.read_bytes(), result.stdout)
                if shell == "bash":
                    syntax = subprocess.run(
                        ["bash", "-n", str(path)], capture_output=True, timeout=10
                    )
                    self.assertEqual(
                        syntax.returncode, 0, syntax.stderr.decode(errors="replace")
                    )
        manual = self.root / "ascii-chat.1"
        result = subprocess.run(
            self.command("--man-page-create", str(manual)),
            env=self.env,
            capture_output=True,
            timeout=20,
        )
        self.assertEqual(
            result.returncode, 0, result.stderr.decode(errors="replace")[-3000:]
        )
        text = manual.read_text().replace(r"\-", "-")
        for required in (
            ".TH ascii-chat 1",
            ".SH SYNOPSIS",
            "--color-mode",
            "--password",
            "--snapshot",
        ):
            self.assertIn(required, text)

    def test_mirror_palette_and_color_encodings(self):
        for mode in ("none", "16", "256", "truecolor"):
            with self.subTest(mode=mode):
                frame = self.run_snapshot(
                    "mirror",
                    "--file",
                    str(self.image),
                    "--snapshot",
                    "--snapshot-delay",
                    "0",
                    "--splash-screen=false",
                    "--width",
                    "60",
                    "--height",
                    "24",
                    "--color-mode",
                    mode,
                    "--palette",
                    "custom",
                    "--palette-chars",
                    " .#",
                )
                self.assertIn(b"#", frame)
                if mode == "none":
                    self.assertNotIn(b"\x1b[38;", frame)
                elif mode == "256":
                    self.assertIn(b"38;5;", frame)
                elif mode == "truecolor":
                    self.assertIn(b"38;2;", frame)

    def test_missing_media_fails_without_rendering_a_frame(self):
        result = subprocess.run(
            self.command(
                "mirror",
                "--file",
                str(self.root / "missing.mkv"),
                "--snapshot",
                "--splash-screen=false",
            ),
            env=self.env,
            capture_output=True,
            timeout=15,
        )
        self.assertNotEqual(result.returncode, 0)

    def test_coverage_runtime_writes_the_cli_profile(self):
        if os.environ.get("ASCIICHAT_COVERAGE_BUILD") != "1":
            self.skipTest("Requires gcov instrumentation")
        before = self.coverage_profiles("ascii-chat.dir/main.c.gcda")
        result = subprocess.run(
            self.command(
                "mirror",
                "--file",
                str(self.image),
                "--snapshot",
                "--width",
                "40",
                "--height",
                "20",
                "--splash-screen=false",
            ),
            env=self.env,
            capture_output=True,
            timeout=20,
        )
        self.assertEqual(
            result.returncode, 0, result.stderr.decode(errors="replace")[-3000:]
        )
        self.assertNotIn(b"profiling:", result.stderr)
        profiles = self.coverage_profiles("ascii-chat.dir/main.c.gcda")
        self.assertTrue(
            profiles,
            "The CLI entry point did not write a gcov profile into the build tree",
        )
        self.assertTrue(
            any(
                path not in before or timestamp > before[path]
                for path, timestamp in profiles.items()
            ),
            "The CLI entry point did not update a gcov profile consumed by report generation",
        )
        self.assertTrue(all(path.stat().st_size > 20 for path in profiles), profiles)

    def test_interactive_mirror_recovers_after_overlays_and_resize(self):
        term = Terminal(
            self.command(
                "mirror",
                "--file",
                str(self.image),
                "--loop",
                "--audio=false",
                "--splash-screen=false",
                "--palette",
                "custom",
                "--palette-chars",
                "QQ",
                "--color-mode",
                "none",
            ),
            rows=45,
            cols=140,
            terminal_replies=True,
            environment=self.env,
        )

        def expect(marker, timeout=15):
            return term.expect(
                lambda text: marker in text, f"Missing {marker!r}", timeout=timeout
            )

        try:
            expect("QQQQQQQQ")
            term.write("?")
            expect("Keyboard Shortcuts")
            term.write("\x1b[B")
            expect("Volume")
            term.write("?")
            expect("QQQQQQQQ")
            term.resize(12, 19)
            expect("Terminal too small")
            term.resize(45, 140)
            expect("QQQQQQQQ")
            term.write("o")
            expect("Open media:")
            term.write("\x1b")
            expect("QQQQQQQQ")
            term.write("]")
            expect("Esc: close")
            term.write("]")
            expect("QQQQQQQQ")
            term.write("\x03")
            deadline = time.monotonic() + 30
            while term.process.isalive() and time.monotonic() < deadline:
                term.pump(0.1)
            self.assertFalse(term.process.isalive(), "Mirror did not shut down")
            self.assertEqual(
                term.process.exitstatus,
                0,
                (self.root / "session.log").read_text(errors="replace")[-8000:],
            )
        finally:
            term.close()

    def test_early_actions_write_coverage(self):
        if os.environ.get("ASCIICHAT_COVERAGE_BUILD") != "1":
            self.skipTest("Requires gcov instrumentation")
        for name, arguments, marker in (
            ("help", ["--help"], b"--color-mode"),
            ("version", ["--version"], b"ascii-chat"),
            ("completion", ["--completions", "bash"], b"complete -F"),
        ):
            with self.subTest(action=name):
                before = self.coverage_profiles("actions.c.gcda")
                result = subprocess.run(
                    self.command(*arguments),
                    env=self.env,
                    capture_output=True,
                    timeout=20,
                )
                self.assertEqual(
                    result.returncode, 0, result.stderr.decode(errors="replace")[-3000:]
                )
                self.assertIn(marker, result.stdout)
                self.assertNotIn(b"profiling:", result.stderr)
                profiles = self.coverage_profiles("actions.c.gcda")
                self.assertTrue(
                    profiles,
                    f"{name} exited without saving action coverage into the build tree",
                )
                self.assertTrue(
                    any(
                        path not in before or timestamp > before[path]
                        for path, timestamp in profiles.items()
                    ),
                    f"{name} exited without updating action coverage consumed by report generation",
                )
                self.assertTrue(
                    all(path.stat().st_size > 20 for path in profiles), profiles
                )

    def test_loopback_encrypted_password_and_plain_sessions(self):
        for authentication in (
            [],
            ["--password", "loopback-test-secret"],
            ["--encrypt", "false"],
        ):
            with self.subTest(authentication=authentication):
                port, websocket_port = free_port(), free_port()
                with open(self.root / "server.stderr", "wb") as errors:
                    server = subprocess.Popen(
                        self.command(
                            "server",
                            "127.0.0.1",
                            "--port",
                            str(port),
                            "--websocket-port",
                            str(websocket_port),
                            "--status-screen=false",
                            *authentication,
                        ),
                        env=self.env,
                        stdout=subprocess.DEVNULL,
                        stderr=errors,
                    )
                    try:
                        deadline = time.monotonic() + 15
                        while True:
                            self.assertIsNone(
                                server.poll(),
                                "Server exited before accepting clients: "
                                + (self.root / "server.stderr").read_text(
                                    errors="replace"
                                )[-4000:],
                            )
                            try:
                                with socket.create_connection(
                                    ("127.0.0.1", port), timeout=0.2
                                ):
                                    break
                            except OSError:
                                if time.monotonic() >= deadline:
                                    self.fail("Server did not start listening")
                                time.sleep(0.05)
                        self.run_snapshot(
                            "client",
                            "127.0.0.1",
                            "--port",
                            str(port),
                            "--file",
                            str(self.image),
                            "--snapshot",
                            "--snapshot-delay",
                            "1",
                            "--splash-screen=false",
                            "--audio=false",
                            "--width",
                            "60",
                            "--height",
                            "24",
                            "--color-mode",
                            "none",
                            *authentication,
                        )
                    finally:
                        if server.poll() is None:
                            server.send_signal(signal.SIGINT)
                        try:
                            server.wait(timeout=15)
                        except subprocess.TimeoutExpired:
                            server.kill()
                            server.wait()
                            self.fail(
                                "Server did not shut down after its client disconnected"
                            )
                    self.assertEqual(
                        server.returncode,
                        0,
                        (self.root / "server.stderr").read_text(errors="replace")[
                            -5000:
                        ],
                    )
