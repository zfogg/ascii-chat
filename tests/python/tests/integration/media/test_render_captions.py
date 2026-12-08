"""Check the native caption export destination before a recording starts."""

import subprocess

import pytest

pytestmark = [pytest.mark.integration, pytest.mark.media]


@pytest.mark.parametrize(
    ("video", "caption_args", "existing_sidecar", "error"),
    [
        (
            "recording.mp4",
            ["--render-captions"],
            "recording.srt",
            "Subtitle output already exists",
        ),
        (
            "recording.mp4",
            ["--render-captions", "my captions.srt"],
            "my captions.srt",
            "Subtitle output already exists",
        ),
        (
            "-",
            ["--render-captions=my captions.srt"],
            "my captions.srt",
            "Subtitle output already exists",
        ),
        ("-", ["--render-captions"], None, "requires a subtitle path"),
        ("pipe:", ["--render-captions"], None, "requires a subtitle path"),
    ],
)
def test_render_captions_preflights_destination(
    binary, tmp_path, test_environment, video, caption_args, existing_sidecar, error
):
    if existing_sidecar:
        (tmp_path / existing_sidecar).write_text("existing captions", encoding="utf-8")

    result = subprocess.run(
        [
            str(binary),
            "--no-check-update",
            "mirror",
            "--test-pattern=0",
            "--audio=false",
            "--snapshot",
            f"--render-file={video}",
            *caption_args,
        ],
        capture_output=True,
        timeout=20,
        env=test_environment,
        cwd=tmp_path,
    )

    assert result.returncode != 0
    assert error.encode() in result.stdout + result.stderr
    assert not (tmp_path / "recording.mp4").exists()
    if existing_sidecar:
        assert (tmp_path / existing_sidecar).read_text(
            encoding="utf-8"
        ) == "existing captions"
