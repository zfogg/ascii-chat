"""Option parsing and validation contracts against a fresh native process."""

import json
import os
import subprocess
import tomllib

import pytest
from ascii_chat_tests.terminal import CaptureScreen, CaptureStream, Terminal

pytestmark = [pytest.mark.integration, pytest.mark.cli]


@pytest.mark.parametrize(
    ("format_name", "prefix"),
    [("toml", b"#"), ("json", b"{"), ("yaml", b"---"), ("yml", b"---")],
)
def test_config_create_format_and_output_path(
    binary, tmp_path, test_environment, format_name, prefix
):
    output = tmp_path / (
        "settings" if format_name == "toml" else f"settings.{format_name}"
    )
    command = [str(binary), "--config-create", format_name]

    def run(args):
        return subprocess.run(
            args, cwd=tmp_path, env=test_environment, capture_output=True, timeout=30
        )

    stdout = run(command)
    assert stdout.returncode == 0, stdout.stderr.decode(errors="replace")
    assert stdout.stdout.startswith(prefix)
    written = run([*command, str(output)])
    assert written.returncode == 0, written.stderr.decode(errors="replace")
    assert output.read_bytes().replace(b"\r\n", b"\n") == stdout.stdout.replace(
        b"\r\n", b"\n"
    )


@pytest.mark.parametrize("format_name", ["json", "yaml", "yml"])
def test_config_create_rejects_extensionless_non_toml(
    binary, tmp_path, test_environment, format_name
):
    output = tmp_path / "settings"
    result = subprocess.run(
        [str(binary), "--config-create", format_name, str(output)],
        env=dict(test_environment, ASCII_CHAT_QUESTION_PROMPT_RESPONSE="y"),
        capture_output=True,
        timeout=30,
    )
    assert result.returncode != 0
    assert not output.exists()


def test_config_create_filepath_confirms_overwrite(binary, tmp_path, test_environment):
    output = tmp_path / "settings.json"
    output.write_text('{"original": true}', encoding="utf-8")
    command = [str(binary), "--config-create", str(output)]
    env = dict(test_environment, CLAUDECODE="1")
    declined = subprocess.run(
        command,
        cwd=tmp_path,
        env=dict(env, ASCII_CHAT_QUESTION_PROMPT_RESPONSE="n"),
        capture_output=True,
        timeout=30,
    )
    assert declined.returncode != 0
    assert json.loads(output.read_text(encoding="utf-8")) == {"original": True}
    accepted = subprocess.run(
        command,
        cwd=tmp_path,
        env=dict(env, ASCII_CHAT_QUESTION_PROMPT_RESPONSE="y"),
        capture_output=True,
        timeout=30,
    )
    assert accepted.returncode == 0, accepted.stderr.decode(errors="replace")
    assert json.loads(output.read_text(encoding="utf-8")) == {}


@pytest.mark.parametrize("answer", [None, "n", "y"])
def test_config_create_confirms_format_mismatch(
    binary, tmp_path, test_environment, answer
):
    output = tmp_path / "settings.json"
    env = dict(test_environment, CLAUDECODE="1")
    if answer is not None:
        env["ASCII_CHAT_QUESTION_PROMPT_RESPONSE"] = answer
    result = subprocess.run(
        [str(binary), "--config-create", "yaml", str(output)],
        cwd=tmp_path,
        env=env,
        stdin=subprocess.DEVNULL,
        capture_output=True,
        timeout=30,
    )
    if answer == "y":
        assert result.returncode == 0, result.stderr.decode(errors="replace")
        assert output.read_bytes().startswith(b"---")
    else:
        assert result.returncode != 0
        assert not output.exists()


@pytest.mark.parametrize(
    ("extension", "siblings"),
    [("toml", ("json", "yaml", "yml")), ("yml", ("yaml",))],
)
@pytest.mark.parametrize("answer", ["n", "y"])
def test_config_create_confirms_neighboring_config(
    binary, tmp_path, test_environment, extension, siblings, answer
):
    output = tmp_path / f"config.{extension}"
    existing = [tmp_path / f"config.{suffix}" for suffix in siblings]
    for path in existing:
        path.write_bytes(b"original\n")
    result = subprocess.run(
        [str(binary), "--config-create", f"./{output.name}"],
        cwd=tmp_path,
        env=dict(
            test_environment, CLAUDECODE="1", ASCII_CHAT_QUESTION_PROMPT_RESPONSE=answer
        ),
        capture_output=True,
        timeout=30,
    )
    if answer == "y":
        assert result.returncode == 0, result.stderr.decode(errors="replace")
        assert output.read_bytes().startswith(b"#" if extension == "toml" else b"---")
    else:
        assert result.returncode != 0
        assert not output.exists()
    assert all(path.read_bytes() == b"original\n" for path in existing)


@pytest.mark.parametrize(
    ("format_name", "extension"), [("yaml", "yml"), ("yml", "yaml")]
)
def test_config_create_yaml_aliases_match_either_extension(
    binary, tmp_path, test_environment, format_name, extension
):
    output = tmp_path / f"settings.{extension}"
    existing = tmp_path / f"config.{extension}"
    existing.write_bytes(b"original\n")
    result = subprocess.run(
        [str(binary), "--config-create", format_name, str(output)],
        cwd=tmp_path,
        env=dict(
            test_environment, CLAUDECODE="1", ASCII_CHAT_QUESTION_PROMPT_RESPONSE="n"
        ),
        capture_output=True,
        timeout=30,
    )
    assert result.returncode == 0, result.stderr.decode(errors="replace")
    assert output.read_bytes().startswith(b"---")
    assert existing.read_bytes() == b"original\n"


@pytest.mark.parametrize(("first", "second"), [("toml", "json"), ("yaml", "yml")])
def test_config_discovery_rejects_distinct_extensions(
    binary, tmp_path, test_environment, first, second
):
    for directory in (tmp_path / "ascii-chat", tmp_path / "application"):
        directory.mkdir(exist_ok=True)
        for extension in (first, second):
            (directory / f"config.{extension}").write_text("", encoding="utf-8")
    result = subprocess.run(
        [
            str(binary),
            "mirror",
            "--test-pattern",
            "--audio=false",
            "--snapshot",
            "--snapshot-delay",
            "0",
            "--renderer",
            "luminance",
        ],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert result.returncode != 0
    assert b"different extensions" in result.stderr + result.stdout


@pytest.mark.parametrize(
    ("extension", "config"),
    [
        ("toml", "[mirror.display]\nfps = 'invalid'\n"),
        ("json", '{"mirror": {"display": {"fps": false}}}'),
        ("yaml", "mirror: {display: {fps: 999}}\n"),
        ("toml", "[mirror.display\n"),
    ],
)
@pytest.mark.parametrize("explicit", [False, True])
def test_invalid_config_stops_startup_with_one_error_notice(
    binary, tmp_path, test_environment, extension, config, explicit
):
    log_path = tmp_path / "startup.log"
    command = [str(binary), "--log-level", "debug", "--log-file", str(log_path)]
    if explicit:
        path = tmp_path / f"config.{extension}"
        path.write_text(config, encoding="utf-8")
        command.extend(("--config", str(path)))
    else:
        for directory in (tmp_path / "ascii-chat", tmp_path / "application"):
            directory.mkdir()
            (directory / f"config.{extension}").write_text(config, encoding="utf-8")

    result = subprocess.run(
        [*command, "mirror", "--test-pattern", "--audio=false", "-S", "-D", "0"],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert result.returncode != 0
    assert not result.stdout
    assert result.stderr.count(b"Invalid Configuration") == 1
    assert result.stderr.count(b"configuration file") == 1
    assert b"ERROR" in result.stderr
    assert b"WARNING" not in result.stderr
    assert log_path.read_bytes().count(b"configuration file") == 1


def test_invalid_option_uses_error_notice(binary, tmp_path, test_environment):
    result = subprocess.run(
        [str(binary), "mirror", "--renderer=invalid"],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert result.returncode != 0
    assert result.stderr.count(b"Invalid Options") == 1
    assert b"ERROR" in result.stderr
    assert b"WARNING" not in result.stderr


@pytest.mark.terminal
@pytest.mark.parametrize("config_error", [False, True])
def test_startup_error_notice_has_red_utf8_border(
    binary, tmp_path, test_environment, config_error
):
    command = [str(binary), "--color=true", "--color-mode=16", "--utf8=true"]
    if config_error:
        path = tmp_path / "invalid.toml"
        path.write_text("display.fps = 'invalid'\n", encoding="utf-8")
        command.extend(("--config", str(path), "mirror"))
        title = "Invalid Configuration"
    else:
        command.extend(("mirror", "--renderer=invalid"))
        title = "Invalid Options"

    term = Terminal(
        command,
        rows=30,
        cols=100,
        cwd=tmp_path,
        environment=dict(test_environment, TERM="xterm-256color", LANG="C.UTF-8"),
    )
    try:
        term.expect(lambda text: title in text, "Startup error notice did not render")
        row = next(
            index for index, text in enumerate(term.screen.display) if "║ ERROR" in text
        )
        foreground = term.screen.buffer[row][0].fg
        if len(foreground) == 6:
            red, green, blue = bytes.fromhex(foreground)
            assert red > max(green, blue)
        else:
            assert foreground in {"red", "brightred"}
        term.reader.join(timeout=5)
        term.pump()
        assert not term.process.isalive()
        assert "".join(term.raw).count(title) == 1
    finally:
        term.close()


@pytest.mark.parametrize(
    ("extension", "config"),
    [
        ("json", '{"terminal":{"width":34,"height":10}}'),
        ("yml", "terminal:\n  width: 34\n  height: 10\n"),
    ],
)
@pytest.mark.parametrize("location", ["explicit", "discovered"])
def test_config_load_selects_format(
    binary, tmp_path, test_environment, extension, config, location
):
    command = [str(binary)]
    if location == "explicit":
        path = tmp_path / f"settings.{extension}"
        path.write_text(config, encoding="utf-8")
        command.extend(["--config", str(path)])
    else:
        for directory in (tmp_path / "ascii-chat", tmp_path / "application"):
            directory.mkdir(exist_ok=True)
            (directory / f"config.{extension}").write_text(config, encoding="utf-8")
    result = subprocess.run(
        [
            *command,
            "mirror",
            "--test-pattern",
            "--audio=false",
            "--snapshot",
            "--snapshot-delay",
            "0",
        ],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert result.returncode == 0, result.stderr.decode(errors="replace")
    screen = CaptureScreen(100, 30)
    frame = "\r\n".join(result.stdout.decode("utf-8").splitlines())
    CaptureStream(screen).feed(frame)
    assert max(len(line.rstrip()) for line in screen.display) == 34


@pytest.mark.parametrize(
    ("extension", "config"),
    [
        ("toml", "[terminal]\nwidth = 80\n[mirror.terminal]\nwidth = 34\n"),
        ("json", '{"terminal":{"width":80},"mirror":{"terminal":{"width":34}}}'),
        ("yaml", "terminal: {width: 80}\nmirror: {terminal: {width: 34}}\n"),
    ],
)
def test_config_mode_override_reaches_snapshot(
    binary, tmp_path, test_environment, extension, config
):
    path = tmp_path / f"settings.{extension}"
    path.write_text(config, encoding="utf-8")
    result = subprocess.run(
        [
            str(binary),
            "--config",
            str(path),
            "mirror",
            "--test-pattern",
            "--audio=false",
            "-S",
            "-D",
            "0",
        ],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert result.returncode == 0, result.stderr.decode(errors="replace")
    screen = CaptureScreen(100, 30)
    frame = "\r\n".join(result.stdout.decode("utf-8").splitlines())
    CaptureStream(screen).feed(frame)
    assert max(len(line.rstrip()) for line in screen.display) == 34


@pytest.mark.parametrize(
    ("format_name", "destination"),
    [
        ("toml", "file"),
        ("toml", "stdout"),
        ("toml", "default"),
        ("json", "file"),
        ("yaml", "file"),
    ],
)
def test_fresh_config_preserves_first_snapshot_frame(
    binary, tmp_path, test_environment, format_name, destination
):
    config_path = tmp_path / f"generated.{format_name}"

    def run(*args):
        result = subprocess.run(
            [str(binary), *args],
            cwd=tmp_path,
            env=test_environment,
            stdin=subprocess.DEVNULL,
            capture_output=True,
            timeout=30,
        )
        assert result.returncode == 0, result.stderr.decode(errors="replace")
        return result.stdout

    snapshot_args = ("mirror", "--test-pattern", "--audio=false", "-S", "-D", "0")
    baseline = run(*snapshot_args)
    assert len(baseline.strip()) > 100

    if destination == "default":
        created = run("--config-create")
    elif destination == "stdout":
        created = run("--config-create", format_name, "-")
    else:
        created = run("--config-create", format_name, str(config_path))
    if destination != "file":
        config_path.write_bytes(created)

    if format_name == "toml":
        document = tomllib.loads(config_path.read_text(encoding="utf-8"))
        assert {"display", "logging", "network", "terminal"} <= document.keys()
        assert all(table == {} for table in document.values())
    assert run("--config", str(config_path), *snapshot_args) == baseline


def cases():
    yield ["--help"], True, "POSITIONAL ARGUMENTS", {}
    yield ["mirror", "--help"], True, "ascii-chat mirror", {}
    yield ["--version"], True, "ascii-chat v", {}
    for mode in ("client", "server"):
        for address in ("127.0.0.1", "::1", ""):
            yield (
                ["--webrtc-bind-address", address, "--show-capabilities", mode],
                True,
                "Terminal Capabilities:",
                {},
            )
        yield (
            ["--show-capabilities", mode],
            True,
            "Terminal Capabilities:",
            {"ASCII_CHAT_WEBRTC_BIND_ADDRESS": "::1"},
        )
        for address in ("localhost", "[::1]", "127.0.0.1:5000", "256.0.0.1"):
            yield (
                ["--webrtc-bind-address", address, "--show-capabilities", mode],
                False,
                "webrtc-bind-address",
                {},
            )
    for address in ("localhost", "[::1]", "127.0.0.1:5000", "256.0.0.1"):
        yield (
            ["--webrtc-bind-address", address, "--test-pattern", "--audio=false"],
            False,
            "webrtc-bind-address",
            {},
        )
    yield (
        ["--test-pattern", "--audio=false"],
        False,
        "webrtc-bind-address",
        {"ASCII_CHAT_WEBRTC_BIND_ADDRESS": "localhost"},
    )
    for arguments, message in [
        (["--log-level"], "--log-level requires a value"),
        (["--log-level", "bad"], "Invalid log level 'bad'"),
        (["--log-file"], "requires a file path"),
        (["--completions"], "--completions requires shell name"),
        (["mirror", "--quiet"], "must appear before the mode"),
        (["mirror", "--not-an-option"], "Unknown option: --not-an-option"),
        (["mirror", "--not-an-option=value"], "Unknown option: --not-an-option"),
        (["mirror", "--color-mode", "foo"], "Invalid color mode 'foo'"),
        (["mirror", "--width", "bad"], "Invalid value for option --width"),
        (["mirror", "--seek", "3"], "--seek requires --file or --url"),
        (["mirror", "--pause"], "--pause requires --file or --url"),
        (["mirror", "--file", "-", "--seek", "3"], "--seek cannot be used with stdin"),
        (["mirror", "--url", "bad url"], "--url must be a valid HTTP(S) URL"),
        (
            ["client", "--key", "./missing-key"],
            "Cannot open identity key file for reading",
        ),
        (
            ["--color=false", "mirror", "--color-filter", "rainbow"],
            "--color-filter cannot be used with --color=false",
        ),
    ]:
        yield arguments, False, message, {}
    for mode in (["mirror"], ["client"], []):
        for sources in (
            ["--test-pattern", "--file", "video.mp4"],
            ["--file", "video.mp4", "--test-pattern"],
            ["--test-pattern=0", "--file", "video.mp4"],
            ["--test-pattern=1", "-f", "-"],
        ):
            yield (
                [*mode, *sources],
                False,
                "--test-pattern and --file are mutually exclusive",
                {},
            )
        for sources in (
            ["--test-pattern", "--url", "https://example.com/video.mp4"],
            ["--url", "https://example.com/video.mp4", "--test-pattern"],
        ):
            yield (
                [*mode, *sources],
                False,
                "--test-pattern and --url are mutually exclusive",
                {},
            )
        for visual in ("--waveform", "--fft"):
            yield (
                [*mode, "--test-pattern", visual],
                False,
                "--test-pattern cannot be used with --waveform or --fft",
                {},
            )
    yield ["--show-capabilities"], True, "Terminal Capabilities:", {}
    for mode in ("mirror", "client"):
        yield (
            ["--width", "100", "--height", "30", "--show-capabilities", mode],
            True,
            "Terminal Size: 100x30",
            {},
        )
    for mode in ("server", "discovery-service"):
        yield ["--show-capabilities", mode], True, "Terminal Capabilities:", {}
    for prefix in (
        ["--no-check-update"],
        ["--quiet", "--verbose", "2"],
        ["--color=false"],
        ["--log-level", "error"],
    ):
        yield (
            [
                *prefix,
                "mirror",
                "--width",
                "100",
                "--height",
                "30",
                "--show-capabilities",
            ],
            True,
            "Terminal Size: 100x30",
            {},
        )
    yield (
        ["mirror", "--width", "100", "--height", "30", "--show-capabilities"],
        True,
        "Terminal Size: 100x30",
        {"ASCII_CHAT_WIDTH": "80", "ASCII_CHAT_HEIGHT": "24"},
    )
    yield (
        ["mirror", "--palette-chars", "abc", "--show-capabilities"],
        True,
        "Terminal Capabilities:",
        {},
    )
    if os.name != "nt":
        yield (
            ["mirror", "--palette-chars", "░▒▓", "--utf8=false", "--show-capabilities"],
            False,
            "non-ASCII characters but --utf8=false",
            {},
        )


@pytest.mark.parametrize("arguments,success,expected,extra_env", list(cases()))
def test_options(
    binary, tmp_path, test_environment, arguments, success, expected, extra_env
):
    env = {**test_environment, "CLAUDECODE": "1", **extra_env}
    result = subprocess.run(
        [str(binary), *arguments],
        cwd=tmp_path,
        env=env,
        capture_output=True,
        encoding="utf-8",
        errors="replace",
        timeout=30,
    )
    output = result.stdout + result.stderr
    assert (result.returncode == 0) == success, (arguments, result.returncode, output)
    assert expected in output, (arguments, expected, output)


@pytest.mark.parametrize(
    "flags,expect_color",
    [
        (["--color"], True),
        (["--color=auto"], False),
        (["--color", "false"], False),
        (["--color=off"], False),
        (["--color=false", "--color=true"], True),
        (["--color=true", "--color=false"], False),
        (["--color=true", "--color-mode=none"], False),
        (["--color=true", "--strip-ansi"], False),
    ],
)
def test_color_options_with_piped_output(
    binary, tmp_path, test_environment, flags, expect_color
):
    result = subprocess.run(
        [str(binary), *flags, "mirror", "--show-capabilities"],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert result.returncode == 0, result.stderr
    assert b"Terminal Capabilities:" in result.stdout
    assert (b"\x1b[" in result.stdout) == expect_color


@pytest.mark.parametrize(
    "render_args",
    [
        ["--render-mode", "foreground"],
        ["--render-mode=foreground"],
        ["-M", "foreground"],
    ],
)
def test_snapshot_renders_a_frame(binary, tmp_path, test_environment, render_args):
    result = subprocess.run(
        [
            str(binary),
            "mirror",
            *render_args,
            "--renderer",
            "glyph",
            "-c",
            "1",
            "--fps-counter",
            "--test-pattern",
            "--audio=false",
            "--snapshot",
            "--snapshot-delay",
            "0",
            "--width",
            "40",
            "--height",
            "12",
            "--color-mode",
            "none",
            "--splash-screen=false",
        ],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert result.returncode == 0, result.stderr.decode(errors="replace")
    assert result.stdout.strip(), "Snapshot should contain a rendered frame"


@pytest.mark.parametrize(
    "mode_args",
    [
        ["mirror"],
        ["mirror", "--file", "-"],
        ["-f", "-"],
        ["client", "127.0.0.1"],
        [],
    ],
)
def test_render_mode_client_like(binary, tmp_path, test_environment, mode_args):
    result = subprocess.run(
        [str(binary), *mode_args, "--render-mode", "foreground", "--show-capabilities"],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert result.returncode == 0, result.stderr.decode(errors="replace")
    assert b"Terminal Capabilities:" in result.stdout


@pytest.mark.parametrize(
    "args",
    [["discovery"], ["discovery", "--help"], ["--log-level", "warn", "discovery"]],
)
def test_explicit_discovery_command_rejected(binary, tmp_path, test_environment, args):
    result = subprocess.run(
        [str(binary), *args],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=10,
    )
    assert result.returncode == 2
    assert b"Run 'ascii-chat' without a subcommand" in result.stdout + result.stderr


def test_render_mode_fft_snapshot(binary, tmp_path, test_environment):
    result = subprocess.run(
        [
            str(binary),
            "mirror",
            "--render-mode",
            "foreground",
            "--renderer",
            "glyph",
            "-c",
            "1",
            "--fft",
            "--fps-counter",
            "--test-audio",
            "--no-audio-playback",
            "--snapshot",
            "--snapshot-delay",
            "0",
            "--width",
            "40",
            "--height",
            "12",
            "--strip-ansi",
        ],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert result.returncode == 0, result.stderr.decode(errors="replace")
    rows = result.stdout.decode("utf-8").splitlines()
    assert len(rows) == 12
    assert all(len(row) == 40 for row in rows)


@pytest.mark.parametrize("mode", ["server", "mcp-server", "discovery-service"])
def test_render_mode_rejected_in_server_modes(binary, tmp_path, test_environment, mode):
    result = subprocess.run(
        [str(binary), mode, "--render-mode", "foreground"],
        cwd=tmp_path,
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    output = (result.stdout + result.stderr).decode(errors="replace")
    assert result.returncode == 2, output
    assert "Unknown option: --render-mode" in output
