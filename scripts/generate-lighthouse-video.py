#!/usr/bin/env python3
"""Generate the narrated lighthouse video used in the live-caption demo.

Run with uv run --frozen python scripts/generate-lighthouse-video.py.
Requires FFmpeg with libx264 and AAC. Narration uses Microsoft Zira Desktop
on Windows and say on macOS. On Unix, the script can also use espeak-ng,
espeak, or flite. If none are available, it can offer to install espeak-ng.
Pass --speech-wav to use recorded narration on any platform.
Byte-for-byte reproduction of the reference requires the original speech and
encoder builds. The reference used Pillow 12.3.0 and FFmpeg 9.1 (Gyan full build).
"""

import argparse
import filecmp
import hashlib
import math
import os
from pathlib import Path
import platform
import shlex
import shutil
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw

WIDTH, HEIGHT = 400, 224
FIXTURE_PATH = (
    Path(__file__).resolve().parents[1] / "tests/fixtures/video/lighthouse.mp4"
)
NARRATION = (
    "The little lighthouse guides the boats home. "
    "Each evening its beam sweeps across the water, and the harbor comes to life."
)
SPEAK = """
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Speech
$voice = [System.Speech.Synthesis.SpeechSynthesizer]::new()
try {
    $voice.SelectVoice($env:LIGHTHOUSE_VOICE)
    $voice.Rate = [int]$env:LIGHTHOUSE_VOICE_RATE
    $voice.SetOutputToWaveFile($env:LIGHTHOUSE_WAV)
    $voice.Speak($env:LIGHTHOUSE_NARRATION)
} finally {
    $voice.Dispose()
}
"""
UNIX_SPEECH_TOOLS = ("espeak-ng", "espeak", "flite")
INSTALL_ARGS = {
    "pacman": ["-S", "--needed", "--noconfirm", "espeak-ng"],
    "apt-get": ["install", "-y", "espeak-ng"],
    "apt": ["install", "-y", "espeak-ng"],
    "dnf": ["install", "-y", "espeak-ng"],
    "yum": ["install", "-y", "espeak-ng"],
    "brew": ["install", "espeak-ng"],
}
DISTRO_MANAGERS = {
    "arch": ("pacman",),
    "manjaro": ("pacman",),
    "debian": ("apt-get", "apt"),
    "ubuntu": ("apt-get", "apt"),
    "fedora": ("dnf", "yum"),
    "rhel": ("dnf", "yum"),
    "centos": ("dnf", "yum"),
}


def draw_frame(seconds: float) -> Image.Image:
    frame = Image.new("RGB", (WIDTH, HEIGHT))
    paint = ImageDraw.Draw(frame)
    horizon = 141
    for y in range(horizon):
        paint.line(
            (0, y, WIDTH, y),
            fill=(18 + int(y * 0.24), 28 + int(y * 0.18), 63 + int(y * 0.25)),
        )
    paint.ellipse((292, 22, 330, 60), fill="#ffe3ad")
    for x, y in [
        (24, 25),
        (66, 53),
        (119, 29),
        (182, 33),
        (214, 57),
        (370, 18),
        (350, 81),
    ]:
        paint.ellipse((x, y, x + 2, y + 2), fill="#e0efff")
    paint.polygon(
        [(0, 145), (48, 122), (92, 105), (145, 130), (182, 145), (0, 145)],
        fill="#283d59",
    )
    paint.rectangle((0, horizon, WIDTH, HEIGHT), fill="#1c536d")
    for wave in range(21):
        y = horizon + 3 + wave * 4
        x = int((wave * 53 + seconds * (13 + wave % 7)) % (WIDTH + 48)) - 24
        paint.line(
            (x, y, x + 21 + 2 * wave, y),
            fill="#4c8ba3" if wave % 3 else "#81b4bb",
            width=2,
        )
        moon = int(311 + 10 * math.sin(seconds * 2 + wave))
        paint.line((moon - wave // 2, y, moon + wave // 2, y), fill="#c7ab88")
    paint.polygon(
        [
            (0, 186),
            (48, 160),
            (75, 148),
            (119, 145),
            (167, 175),
            (142, 197),
            (0, HEIGHT),
        ],
        fill="#454959",
    )
    paint.polygon(
        [(0, 191), (67, 165), (117, 161), (167, 175), (128, 206), (0, HEIGHT)],
        fill="#2b353e",
    )

    glow = Image.new("RGBA", frame.size)
    angle = 0.25 * math.sin(seconds * 1.8)
    far_x = 98 + 320 * math.cos(angle)
    far_y = 73 + 320 * math.sin(angle)
    ImageDraw.Draw(glow).polygon(
        [(98, 73), (far_x, far_y - 27), (far_x, far_y + 27)],
        fill=(255, 223, 144, 122),
    )
    frame = Image.alpha_composite(frame.convert("RGBA"), glow).convert("RGB")

    paint = ImageDraw.Draw(frame)
    paint.polygon([(72, 163), (83, 81), (107, 81), (120, 163)], fill="#eee7d9")
    paint.polygon([(79, 113), (112, 113), (115, 131), (77, 131)], fill="#d05e48")
    paint.polygon([(68, 68), (95, 46), (122, 68)], fill="#d05e48")
    paint.rectangle((77, 68, 114, 81), fill="#f6d083")
    paint.rectangle((86, 66, 89, 82), fill="#435264")
    paint.rectangle((105, 66, 108, 82), fill="#435264")
    paint.rectangle((92, 144, 101, 164), fill="#37465b")
    boat_x = int(179 + seconds * 9)
    paint.polygon(
        [(boat_x - 17, 185), (boat_x + 14, 185), (boat_x + 8, 193), (boat_x - 12, 193)],
        fill="#a56359",
    )
    paint.polygon([(boat_x, 162), (boat_x, 183), (boat_x - 12, 183)], fill="#f6d591")
    paint.polygon(
        [(boat_x + 2, 166), (boat_x + 12, 183), (boat_x + 2, 183)], fill="#ffffff"
    )
    return frame


def find_speech_tool() -> tuple[str, str] | None:
    names = (
        ("say", *UNIX_SPEECH_TOOLS) if sys.platform == "darwin" else UNIX_SPEECH_TOOLS
    )
    for name in names:
        if executable := shutil.which(name):
            return name, executable
    return None


def speech_install_command() -> list[str] | None:
    if sys.platform == "darwin":
        managers = ("brew",)
    elif sys.platform.startswith("linux"):
        try:
            distro = platform.freedesktop_os_release()
        except OSError:
            distro = {}
        families = [distro.get("ID", ""), *distro.get("ID_LIKE", "").split()]
        preferred = (
            manager
            for family in families
            for manager in DISTRO_MANAGERS.get(family, ())
        )
        managers = tuple(dict.fromkeys((*preferred, *INSTALL_ARGS)))
    else:
        return None
    for manager in managers:
        if executable := shutil.which(manager):
            command = [executable, *INSTALL_ARGS[manager]]
            if manager != "brew" and hasattr(os, "geteuid") and os.geteuid() != 0:
                command.insert(0, "sudo")
            return command
    return None


def require_speech_tool(install: bool | None) -> tuple[str, str]:
    if tool := find_speech_tool():
        return tool

    command = speech_install_command()
    missing = "No speech tool found (espeak-ng, espeak, or flite)."
    if command is None:
        raise RuntimeError(f"{missing} Install a speech tool or supply --speech-wav.")
    hint = f"Run {shlex.join(command)} or supply --speech-wav."
    if install is None and sys.stdin.isatty():
        print(missing)
        try:
            response = input(f"Run {shlex.join(command)} now? [y/N] ")
        except EOFError:
            response = ""
        install = response.strip().casefold() in ("y", "yes")
    if not install:
        raise RuntimeError(f"{missing} {hint}")

    # Leave the terminal attached so sudo can read a password if required.
    subprocess.run(command, check=True)
    if tool := find_speech_tool():
        return tool
    raise RuntimeError(
        "Installation finished but no speech tool is on PATH. Supply --speech-wav or fix PATH."
    )


def synthesize(
    directory: Path, narration: str, voice: str | None, rate: int, install: bool | None
) -> Path:
    if os.name == "nt":
        path = directory / "speech.wav"
        subprocess.run(
            ["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", SPEAK],
            env={
                **os.environ,
                "LIGHTHOUSE_WAV": str(path),
                "LIGHTHOUSE_NARRATION": narration,
                "LIGHTHOUSE_VOICE": voice or "Microsoft Zira Desktop",
                "LIGHTHOUSE_VOICE_RATE": str(rate),
            },
            check=True,
        )
        return path

    engine, executable = require_speech_tool(install)
    words_per_minute = 175 + 10 * rate
    if engine == "say":
        path = directory / "speech.aiff"
        command = [executable, "-r", str(words_per_minute), "-o", str(path), "-f", "-"]
        if voice:
            command.extend(["-v", voice])
    elif engine == "flite":
        path = directory / "speech.wav"
        text = directory / "narration.txt"
        text.write_text(narration, encoding="utf-8")
        command = [
            executable,
            "--setf",
            f"duration_stretch={175 / words_per_minute:.6f}",
        ]
        if voice:
            command.extend(["-voice", voice])
        command.extend(["-f", str(text), "-o", str(path)])
        subprocess.run(command, check=True)
        return path
    else:
        path = directory / "speech.wav"
        command = [
            executable,
            "-s",
            str(words_per_minute),
            "-v",
            voice or "en-us",
            "-w",
            str(path),
            "-b",
            "1",
            "--stdin",
        ]
    subprocess.run(command, input=narration, encoding="utf-8", check=True)
    return path


def encode(ffmpeg: str, output: Path, speech: Path, fps: int, duration: int) -> None:
    command = [
        ffmpeg,
        "-hide_banner",
        "-loglevel",
        "error",
        "-f",
        "rawvideo",
        "-pix_fmt",
        "rgb24",
        "-s",
        f"{WIDTH}x{HEIGHT}",
        "-r",
        str(fps),
        "-i",
        "pipe:0",
        "-i",
        str(speech),
        "-af",
        f"adelay=300,apad=pad_dur={duration}",
        "-t",
        str(duration),
        "-c:v",
        "libx264",
        "-pix_fmt",
        "yuv420p",
        "-c:a",
        "aac",
        "-movflags",
        "+faststart",
        str(output),
    ]
    with subprocess.Popen(command, stdin=subprocess.PIPE) as encoder:
        assert encoder.stdin is not None
        try:
            with encoder.stdin as pipe:
                for index in range(fps * duration):
                    pipe.write(draw_frame(index / fps).tobytes())
        except BrokenPipeError as error:
            raise RuntimeError(
                "FFmpeg closed the frame input before encoding finished"
            ) from error
        if encoder.wait() != 0:
            raise subprocess.CalledProcessError(encoder.returncode, command)


def main() -> None:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "--output-file",
        "--output",
        type=Path,
        help="output MP4 (default: regenerate tests/fixtures/video/lighthouse.mp4)",
    )
    parser.add_argument(
        "--overwrite", action="store_true", help="replace an existing output"
    )
    parser.add_argument("--ffmpeg", default="ffmpeg", help="FFmpeg executable")
    parser.add_argument(
        "--duration", type=int, default=15, help="duration in seconds (default: 15)"
    )
    parser.add_argument(
        "--fps", type=int, default=24, help="frames per second (default: 24)"
    )
    audio = parser.add_mutually_exclusive_group()
    audio.add_argument(
        "--speech-wav",
        type=Path,
        help="use a WAV file instead of synthesizing narration",
    )
    audio.add_argument(
        "--narration",
        default=NARRATION,
        help="speak this text instead of the original narration",
    )
    parser.add_argument(
        "--voice",
        help="voice name for the platform's speech synthesizer",
    )
    parser.add_argument(
        "--rate",
        type=int,
        default=-1,
        help="voice speed adjustment from -10 to 10 (default: -1)",
    )
    parser.add_argument(
        "--verify-against",
        type=Path,
        help="require a byte-for-byte match with this MP4",
    )
    parser.add_argument(
        "--install-speech",
        action=argparse.BooleanOptionalAction,
        help="approve or skip the speech package install without the script's prompt (default: ask in a terminal)",
    )
    args = parser.parse_args()

    if args.fps <= 0 or args.duration <= 0:
        parser.error("--fps and --duration must be positive")
    if not -10 <= args.rate <= 10:
        parser.error("--rate must be between -10 and 10")
    for source in (args.speech_wav, args.verify_against):
        if source is not None and not source.is_file():
            parser.error(f"File not found: {source}")
    if shutil.which(args.ffmpeg) is None:
        parser.error(f"FFmpeg executable not found: {args.ffmpeg}")

    output = (args.output_file or FIXTURE_PATH).absolute()
    overwrite = args.overwrite or args.output_file is None
    if output.exists() and not overwrite:
        parser.error(f"{output} already exists. Use --overwrite to replace it.")
    try:
        output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(
            prefix="lighthouse-", dir=output.parent
        ) as directory:
            work = Path(directory)
            speech = args.speech_wav
            if speech is None:
                speech = synthesize(
                    work, args.narration, args.voice, args.rate, args.install_speech
                )
            video = work / "lighthouse.mp4"
            encode(args.ffmpeg, video, speech, args.fps, args.duration)
            if args.verify_against and not filecmp.cmp(
                video, args.verify_against, shallow=False
            ):
                raise RuntimeError(f"Generated MP4 differs from {args.verify_against}")
            if overwrite:
                video.replace(output)
            else:
                output.hardlink_to(video)
        if args.verify_against:
            with output.open("rb") as generated:
                digest = hashlib.file_digest(generated, "sha256").hexdigest()
            print(f"Byte-for-byte match (SHA-256 {digest})")
        print(output)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
