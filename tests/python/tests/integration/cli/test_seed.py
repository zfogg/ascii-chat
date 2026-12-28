import subprocess

import pytest

pytestmark = [pytest.mark.integration, pytest.mark.cli]


@pytest.mark.parametrize("effect", ["--zalgo=8", "--matrix"])
def test_seed_controls_snapshot(binary, tmp_path, test_environment, effect):
    command = [
        "--quiet",
        "--log-file",
        str(tmp_path / "seed.log"),
        "mirror",
        "--test-pattern",
        "--snapshot",
        "--snapshot-delay=0",
        "--splash-screen=false",
        "--width=80",
        "--height=24",
        "--color-mode=truecolor",
        "--render-mode=foreground",
        "--strip-ansi",
        effect,
    ]

    def snapshot(*args):
        result = subprocess.run(
            [str(binary), *args, *command],
            env=test_environment,
            capture_output=True,
            timeout=30,
        )
        assert result.returncode == 0, result.stderr
        assert len(result.stdout) > 100
        return result.stdout

    assert snapshot("--seed", "星🌈") == snapshot("--seed=星🌈")
    assert snapshot("--seed", "星🌈") != snapshot("--seed", "星🌊")
    assert snapshot("--seed", "--help") == snapshot("--seed=--help")
    assert snapshot("--seed", "--grep") == snapshot("--seed=--grep")
    assert snapshot("--seed", "server") == snapshot("--seed=server")
    assert snapshot("--seed", "") == snapshot("--seed=")
    assert snapshot("--seed", "--") == snapshot("--seed=--")


@pytest.mark.parametrize(
    "mode",
    [
        "server",
        "client",
        "mirror",
        "discovery-service",
        "mcp-server",
        "api-server",
    ],
)
def test_seed_is_binary_only(binary, test_environment, mode):
    root_help = subprocess.run(
        [str(binary), "--seed", "界", "--help"],
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert root_help.returncode == 0
    assert b"--seed" in root_help.stdout
    correct = subprocess.run(
        [str(binary), "--seed", "界", mode, "--help"],
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert correct.returncode == 0
    assert b"--seed" not in correct.stdout
    misplaced = subprocess.run(
        [str(binary), mode, "--seed=example", "--help"],
        env=test_environment,
        capture_output=True,
        timeout=30,
    )
    assert misplaced.returncode != 0
