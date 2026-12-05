#!/usr/bin/env python3
"""Record a real, keyboard-driven ascii-chat session and export a README MP4.

Dependencies: Python 3.10+, Pillow, pyte, FFmpeg/ffprobe, and pywinpty on Windows
or pexpect on Unix. Install Python packages with:
    uv sync --frozen
    uv sync --frozen

The terminal recording is retained alongside logs, sampled screen text, chapter
images, commands, and timings in --work-dir. No desktop/camera recording or
GitHub upload occurs. The source media is rendered by the actual native binary;
Pillow only rasterizes its terminal output. Requires a debug build for 0/= TUIs
and the z shortcut (Zalgo) for uninterrupted effect changes.
"""

from __future__ import annotations

import argparse
import codecs
import functools
from fractions import Fraction
import gzip
import hashlib
import importlib.metadata
import json
import math
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import threading
import time
import urllib.request
import unicodedata
from dataclasses import asdict, dataclass

ROOT = Path(__file__).resolve().parents[1]
FPS = 33
CELL_W, CELL_H = 8, 16
PTY_READ_CHUNK_CHARS = 64 * 1024
CALL_SOURCES = (
    "https://media.xiph.org/video/derf/webm/Johnny_1280x720_60.webm",
    "https://media.xiph.org/video/derf/webm/vidyo4_720p_60fps.webm",
    "https://media.xiph.org/video/derf/webm/KristenAndSara_1280x720_60.webm",
    "https://media.xiph.org/video/derf/y4m/foreman_qcif.y4m",
)
# Frame a single head and shoulders in each source before the native client
# renders it. The captured ASCII terminal grid is always retained in full.
CALL_CROPS = (
    "crop=550:424:310:20",
    "crop=650:500:180:180",
    "crop=550:424:730:120",
    None,
)
OVERLAY_BOTTOM_MARGIN = 100


def boolean(value):
    if isinstance(value, bool):
        return value
    if value.lower() in ("true", "yes", "1", "on"):
        return True
    if value.lower() in ("false", "no", "0", "off"):
        return False
    raise argparse.ArgumentTypeError("expected true or false")


def positive(value):
    number = float(value)
    if not math.isfinite(number) or number <= 0:
        raise argparse.ArgumentTypeError("must be a finite number greater than zero")
    return number


def timestamp(value):
    try:
        fields = value.split(":")
        if len(fields) > 3 or any(not x for x in fields):
            raise ValueError
        parts = [float(x) for x in fields]
        if any(not math.isfinite(x) or x < 0 for x in parts):
            raise ValueError
        if len(parts) > 1 and any(x >= 60 for x in parts[1:]):
            raise ValueError
        return sum(x * 60**i for i, x in enumerate(reversed(parts)))
    except ValueError:
        raise argparse.ArgumentTypeError(
            "use seconds, M:SS, or H:MM:SS (nonnegative)"
        ) from None


def parser():
    class HelpFormatter(
        argparse.ArgumentDefaultsHelpFormatter, argparse.RawDescriptionHelpFormatter
    ):
        pass

    p = argparse.ArgumentParser(
        description="Film ascii-chat's live keyboard controls and TUIs, with synchronized music, at 33 fps.",
        formatter_class=HelpFormatter,
        epilog="""Examples:
  uv run --frozen python scripts/generate-readme-demo-video.py --opt-text-overlay
  uv run --frozen python scripts/generate-readme-demo-video.py --media-file-start 0:28 --speed 1.1
  uv run --frozen python scripts/generate-readme-demo-video.py --width 1600 --height 900 --optimize=false
  uv run --frozen python scripts/generate-readme-demo-video.py --dry-run

The opening plays normally for 7 seconds, starting at --media-file-start.
--segment-duration-scale lengthens feature chapters without changing the music's
speed. Try 1.8 and 2.2 for approximately 2:04 and 2:27 feature tours.
--speed retimes the completed movie (including music and every chapter).
Dimensions are output pixels. Art uses 8x16 character cells by default:
104x40 cells at 838x640, fitting GitHub's 838px desktop README width. TUIs use
at least 110 columns, with their complete grid scaled to fit without cropping.
--optimize (on by default) automatically uses two-pass H.264, a 9.5 MB ceiling,
and 96k stereo AAC. --optimize=false disables the size ceiling and uses CRF 16.
--target-size-mb overrides the ceiling only when --optimize is enabled.
--output-fps 16.5 discards alternate captured frames without speeding up music.
Before the TUIs, four real clients join a local encrypted call for 14 seconds.
That section is silent; its four talking-head samples are cached from Xiph.org,
framed to show faces clearly, and rendered with the client's default settings.
Repeat --call-media-file four times to use your own clips instead.
MP4/H.264 + AAC + faststart is intended for GitHub video attachments. Upload
the reviewed result to GitHub and place its attachment URL in the README.
This script never edits README.md, commits media, or uploads anything.

Run without --reuse-capture to generate everything from scratch. Defaults match
the published edit: 838x640, 33 fps, 1.8x chapter dwell, captions, a muted
14-second call, and the 9.5 MB size budget. A built debug binary, FFmpeg/ffprobe,
and the Python dependencies listed at the top of this file are prerequisites.
No helper scripts or pre-existing terminal recordings are required.

Edit chapters(), tui_chapters(), and call_chapters() to change the timeline;
CALL_SOURCES/CALL_CROPS choose and frame the default participants. The call uses
default ASCII rendering. Both test patterns finish the video after the TUIs.
--speed retimes the complete edit after recording.

Each run verifies the encoded video and silent call, saves encoded screenshots
and a contact sheet in work-dir/review/, and writes verification.json plus a
manifest with tool versions, input/font hashes, and the exact command line.
Run work-dir/reproduce.py for a fresh recording in a separate output directory.
Live terminal timing and different tool/font versions can change individual
frames; reproduction preserves the recipe, not a byte-identical MP4.
""",
    )
    p.add_argument(
        "--binary",
        type=Path,
        default=ROOT
        / "build/bin"
        / ("ascii-chat.exe" if os.name == "nt" else "ascii-chat"),
        help="native debug binary",
    )
    p.add_argument(
        "--media-file",
        type=Path,
        default=ROOT / "web/www/public/assets/demo-video-white-knuckles.webm",
        help="OK Go video with an audio track",
    )
    p.add_argument(
        "--face-file", type=Path, help=argparse.SUPPRESS
    )  # Legacy capture compatibility.
    p.add_argument(
        "--call-media-file",
        type=Path,
        action="append",
        metavar="FILE",
        help="one participant's video; provide exactly four, or download Xiph talking-head samples",
    )
    p.add_argument(
        "--media-file-start",
        type=timestamp,
        default="0:00",
        metavar="M:SS",
        help="starting position in the original music video",
    )
    p.add_argument(
        "--width",
        type=int,
        default=838,
        help="output width in pixels; also determines CLI columns",
    )
    p.add_argument(
        "--height",
        type=int,
        default=640,
        help="output height in pixels; also determines CLI rows",
    )
    p.add_argument(
        "--art-cell-scale",
        type=int,
        choices=(1, 2, 3, 4),
        default=1,
        help="art character size multiplier; 1 matches TUI text (default); 4 uses 75%% fewer columns/rows",
    )
    p.add_argument(
        "--output-fps",
        type=positive,
        default=33.0,
        help="export frame rate, at most 33; capture stays at 33 fps",
    )
    p.add_argument(
        "--target-size-mb",
        type=positive,
        default=9.5,
        help="decimal MB ceiling for --optimize; ignored with --optimize=false",
    )
    p.add_argument(
        "--speed",
        type=positive,
        default=1.0,
        help="whole-movie playback rate; 1.1 is 10%% faster",
    )
    p.add_argument(
        "--segment-duration-scale",
        type=positive,
        default=1.8,
        help="feature/TUI dwell-time multiplier; opening stays 7 seconds",
    )
    p.add_argument(
        "--opt-text-overlay",
        type=boolean,
        nargs="?",
        const=True,
        default=True,
        metavar="BOOL",
        help="label featured flags/keys at bottom center",
    )
    p.add_argument(
        "--optimize",
        type=boolean,
        nargs="?",
        const=True,
        default=True,
        metavar="BOOL",
        help="automatically fit below 10 MB with two-pass H.264 / 96k AAC; false uses uncapped CRF 16 / 192k AAC",
    )
    p.add_argument(
        "--output",
        type=Path,
        default=ROOT / "readme-demo.mp4",
        help="review movie (not committed)",
    )
    p.add_argument(
        "--work-dir",
        type=Path,
        default=ROOT / ".tmp/readme-demo-video",
        help="retained captures, sources, chapters, and evidence",
    )
    p.add_argument(
        "--font",
        type=Path,
        help="monospaced TrueType/OpenType font; otherwise find JetBrains Mono, Consolas, or DejaVu Sans Mono",
    )
    p.add_argument("--ffmpeg", default="ffmpeg", help="FFmpeg executable")
    p.add_argument("--ffprobe", default="ffprobe", help="ffprobe executable")
    p.add_argument(
        "--dry-run",
        action="store_true",
        help="print chapter plan and dimensions without recording/downloading",
    )
    p.add_argument(
        "--reuse-capture",
        action="store_true",
        help="re-render matching saved terminal captures; reject incompatible recording settings",
    )
    return p


@dataclass
class Chapter:
    name: str
    seconds: float
    label: str
    keys: str = ""
    resize: tuple[int, int] | None = None


def chapters(scale=1.0):
    result = [
        Chapter("intro", 7, ""),
        Chapter("flip-x", 0.75, "--flip-x", "x"),
        Chapter("flip-xy", 0.75, "--flip-x --flip-y", "y"),
        Chapter("flip-y", 0.75, "--flip-y", "x"),
    ]
    filters = (
        "green",
        "magenta",
        "fuchsia",
        "orange",
        "teal",
        "cyan",
        "pink",
        "red",
        "yellow",
    )
    for color in filters:
        result.append(
            Chapter(
                "filter-" + color,
                1,
                "--color-filter " + color,
                "yfff" if color == "green" else "f",
            )
        )
    result += [
        Chapter("waveform", 2, "--waveform --audio-source media", "ff2"),
        Chapter("fft", 2, "--fft --audio-source media", "23"),
        Chapter("foreground", 1, "--render-mode foreground", "3"),
        Chapter("background", 1, "--render-mode background", "r"),
        Chapter("half-block", 1, "--render-mode half-block", "r"),
        Chapter("matrix", 2, "--matrix", "r1"),
        Chapter("zalgo", 2, "--zalgo 8", "1z"),
    ]
    for chapter in result:
        if chapter.name != "intro":
            chapter.seconds *= scale
    return result


def tui_chapters(scale=1.0):
    result = [
        Chapter("open-media", 3, '"o" / Drop, paste, or open media', "o"),
        Chapter("logs", 3, '"]" / Session logs', "\x1b]"),
        Chapter("statistics", 3, '"=" / Live statistics', "]="),
        Chapter("sync", 3, '"0" / C sync primitives and deadlocks', "=0"),
        Chapter("help", 3, '"?" / Keyboard help', "0?"),
        Chapter("too-small", 3, "Responsive TUI / resize to continue", resize=(58, 12)),
        Chapter("outro", 2, "ascii-chat / video calls in your terminal", resize=None),
    ]
    for chapter in result:
        if chapter.label.startswith('"'):
            chapter.label = "Keyboard shortcut: " + chapter.label
        chapter.seconds *= scale
    return result


def chapter_order(main, call, ui, patterns):
    """Keep the group call before the TUIs and both test patterns at the end."""
    return [name for name in main if name != "outro"] + call + ui + ["outro"] + patterns


COMMANDS = []


def run(command, **kwargs):
    command = [str(x) for x in command]
    COMMANDS.append(command)
    subprocess.run(command, check=True, **kwargs)


def probe(path, args):
    return json.loads(
        subprocess.check_output(
            [
                args.ffprobe,
                "-v",
                "error",
                "-show_format",
                "-show_streams",
                "-of",
                "json",
                str(path),
            ]
        )
    )


def atempo(speed):
    filters = []
    while speed > 2:
        filters.append("atempo=2")
        speed /= 2
    while speed < 0.5:
        filters.append("atempo=0.5")
        speed *= 2
    return ",".join(filters + [f"atempo={speed:.10g}"])


def media_fit_filter(cols, rows):
    # Match the terminal's physical aspect ratio before native cover rendering.
    # Padding preserves the complete source instead of cropping its edges.
    width, height = cols * CELL_W, rows * CELL_H
    return (
        f"scale={width}:{height}:force_original_aspect_ratio=decrease:force_divisible_by=2,"
        f"pad={width}:{height}:(ow-iw)/2:(oh-ih)/2,setsar=1"
    )


def prepare(args, main):
    work = args.work_dir
    info = probe(args.media_file, args)
    if not any(s["codec_type"] == "audio" for s in info["streams"]):
        raise ValueError(
            "--media-file must include music/audio for the waveform and FFT chapters"
        )
    length = sum(c.seconds for c in main)
    # Preserve extra music for the inserted patterns and final TUIs.
    music_length = (
        length
        + 12 * args.segment_duration_scale
        + sum(c.seconds for c in tui_chapters(args.segment_duration_scale))
    )
    required = args.media_file_start + music_length
    if float(info["format"]["duration"]) < required:
        raise ValueError(
            f"Media is too short after --media-file-start; need through {required:.2f} seconds"
        )
    # All dog-video effects share one uninterrupted native capture.
    graph = (
        f"[0:v]trim=duration={music_length},setpts=PTS-STARTPTS,fps=33,{media_fit_filter(args.cols, args.rows)}[v];"
        # Stereo-to-mono analysis can add 3 dB on correlated channels. Keep
        # headroom through time stretching, downmixing, and final AAC encoding.
        f"[0:a]atrim=duration={music_length},asetpts=PTS-STARTPTS,volume=0.5[a]"
    )
    run(
        [
            args.ffmpeg,
            "-hide_banner",
            "-loglevel",
            "error",
            "-y",
            "-filter_complex_threads",
            "2",
            "-ss",
            args.media_file_start,
            "-i",
            args.media_file,
            "-filter_complex",
            graph,
            "-map",
            "[v]",
            "-map",
            "[a]",
            "-c:v",
            "libx264",
            "-preset",
            "fast",
            "-threads",
            "4",
            "-crf",
            "16",
            "-pix_fmt",
            "yuv420p",
            "-c:a",
            "pcm_f32le",
            work / "performance.mkv",
        ]
    )


class WindowsTerminal:
    """Read ConPTY bytes with one UTF-8 decoder across every pipe boundary.

    pywinpty's underlying reader converts each pipe buffer separately, replacing
    split combining marks with two spacing replacement characters. Those extra
    cells wrap Zalgo rows. Keep the original bytes until a code point is complete.
    """

    def __init__(self, command, cols, rows, env):
        import ctypes as c
        from ctypes import wintypes as w

        class Coord(c.Structure):
            _fields_ = [("X", c.c_short), ("Y", c.c_short)]

        class Startup(c.Structure):
            _fields_ = [
                ("cb", w.DWORD),
                ("reserved", w.LPWSTR),
                ("desktop", w.LPWSTR),
                ("title", w.LPWSTR),
                ("x", w.DWORD),
                ("y", w.DWORD),
                ("xsize", w.DWORD),
                ("ysize", w.DWORD),
                ("xchars", w.DWORD),
                ("ychars", w.DWORD),
                ("fill", w.DWORD),
                ("flags", w.DWORD),
                ("show", w.WORD),
                ("reserved_size", w.WORD),
                ("reserved_bytes", c.c_void_p),
                ("stdin", w.HANDLE),
                ("stdout", w.HANDLE),
                ("stderr", w.HANDLE),
            ]

        class StartupEx(c.Structure):
            _fields_ = [("startup", Startup), ("attributes", c.c_void_p)]

        class Process(c.Structure):
            _fields_ = [
                ("process", w.HANDLE),
                ("thread", w.HANDLE),
                ("pid", w.DWORD),
                ("tid", w.DWORD),
            ]

        k = self.k = c.WinDLL("kernel32", use_last_error=True)
        # Use the same modern console host distributed with pywinpty, but read
        # its pipes as bytes ourselves. Older OS console hosts also mismeasure
        # stacked combining marks before their output reaches our decoder.
        import winpty

        console_dll = Path(winpty.__file__).parent / "conpty.dll"
        if not console_dll.is_file():
            raise ValueError(
                "Install pywinpty>=3.0.5 for its bundled conpty.dll and OpenConsole.exe"
            )
        self.console_library = c.WinDLL(str(console_dll), use_last_error=True)
        for name in (
            "CreatePseudoConsole",
            "ResizePseudoConsole",
            "ClosePseudoConsole",
        ):
            setattr(k, name, getattr(self.console_library, "Conpty" + name))
        signatures = {
            "CreatePipe": (
                [c.POINTER(w.HANDLE), c.POINTER(w.HANDLE), c.c_void_p, w.DWORD],
                w.BOOL,
            ),
            "CloseHandle": ([w.HANDLE], w.BOOL),
            "CreatePseudoConsole": (
                [Coord, w.HANDLE, w.HANDLE, w.DWORD, c.POINTER(w.HANDLE)],
                c.c_long,
            ),
            "ResizePseudoConsole": ([w.HANDLE, Coord], c.c_long),
            "ClosePseudoConsole": ([w.HANDLE], None),
            "InitializeProcThreadAttributeList": (
                [c.c_void_p, w.DWORD, w.DWORD, c.POINTER(c.c_size_t)],
                w.BOOL,
            ),
            "UpdateProcThreadAttribute": (
                [
                    c.c_void_p,
                    w.DWORD,
                    c.c_size_t,
                    c.c_void_p,
                    c.c_size_t,
                    c.c_void_p,
                    c.c_void_p,
                ],
                w.BOOL,
            ),
            "DeleteProcThreadAttributeList": ([c.c_void_p], None),
            "CreateProcessW": (
                [
                    w.LPCWSTR,
                    w.LPWSTR,
                    c.c_void_p,
                    c.c_void_p,
                    w.BOOL,
                    w.DWORD,
                    c.c_void_p,
                    w.LPCWSTR,
                    c.POINTER(StartupEx),
                    c.POINTER(Process),
                ],
                w.BOOL,
            ),
            "ReadFile": (
                [w.HANDLE, c.c_void_p, w.DWORD, c.POINTER(w.DWORD), c.c_void_p],
                w.BOOL,
            ),
            "WriteFile": (
                [w.HANDLE, c.c_void_p, w.DWORD, c.POINTER(w.DWORD), c.c_void_p],
                w.BOOL,
            ),
            "GetExitCodeProcess": ([w.HANDLE, c.POINTER(w.DWORD)], w.BOOL),
            "TerminateProcess": ([w.HANDLE, w.UINT], w.BOOL),
        }
        for name, (types, result) in signatures.items():
            getattr(k, name).argtypes, getattr(k, name).restype = types, result
        self.coord, self.decoder = (
            Coord,
            codecs.getincrementaldecoder("utf-8")("strict"),
        )
        self.input, self.output, self.console, self.process = None, None, None, None
        self.closed = False
        handles = []
        attributes = None
        try:
            input_read, input_write, output_read, output_write = (
                w.HANDLE() for _ in range(4)
            )
            for reader, writer in (
                (input_read, input_write),
                (output_read, output_write),
            ):
                if not k.CreatePipe(c.byref(reader), c.byref(writer), None, 0):
                    raise c.WinError(c.get_last_error())
                handles.extend((reader.value, writer.value))
            self.input, self.output = input_write.value, output_read.value
            console = w.HANDLE()
            if (
                k.CreatePseudoConsole(
                    Coord(cols, rows), input_read, output_write, 0, c.byref(console)
                )
                < 0
            ):
                raise RuntimeError("CreatePseudoConsole failed")
            self.console = console.value
            size = c.c_size_t()
            k.InitializeProcThreadAttributeList(None, 1, 0, c.byref(size))
            attributes = c.create_string_buffer(size.value)
            if not k.InitializeProcThreadAttributeList(attributes, 1, 0, c.byref(size)):
                raise c.WinError(c.get_last_error())
            if not k.UpdateProcThreadAttribute(
                attributes, 0, 0x20016, self.console, c.sizeof(w.HANDLE), None, None
            ):
                raise c.WinError(c.get_last_error())
            startup = StartupEx()
            startup.startup.cb, startup.attributes = (
                c.sizeof(StartupEx),
                c.addressof(attributes),
            )
            # Null standard handles let ConPTY supply console handles even
            # when this recorder's own stdout is redirected to a log file.
            startup.startup.flags = 0x100  # STARTF_USESTDHANDLES
            process = Process()
            environment = c.create_unicode_buffer(
                "\0".join(
                    f"{key}={value}"
                    for key, value in sorted(
                        env.items(), key=lambda item: item[0].upper()
                    )
                )
                + "\0\0"
            )
            if not k.CreateProcessW(
                None,
                c.create_unicode_buffer(subprocess.list2cmdline(command)),
                None,
                None,
                False,
                0x80000 | 0x400,
                environment,
                str(ROOT),
                c.byref(startup),
                c.byref(process),
            ):
                raise c.WinError(c.get_last_error())
            self.process, self.pid = process.process, process.pid
            k.CloseHandle(process.thread)
        except BaseException:
            for handle in handles:
                k.CloseHandle(handle)
            if self.console:
                k.ClosePseudoConsole(self.console)
            raise
        finally:
            if attributes:
                k.DeleteProcThreadAttributeList(attributes)
        k.CloseHandle(input_read)
        k.CloseHandle(output_write)

    def read(self, size=65536):
        import ctypes as c
        from ctypes import wintypes as w

        buffer, count = c.create_string_buffer(size), w.DWORD()
        while True:
            if (
                not self.k.ReadFile(self.output, buffer, size, c.byref(count), None)
                or count.value == 0
            ):
                tail = self.decoder.decode(b"", final=True)
                if tail:
                    return tail
                raise EOFError()
            text = self.decoder.decode(buffer.raw[: count.value])
            if text:
                return text

    def write(self, text):
        import ctypes as c
        from ctypes import wintypes as w

        data, count = text.encode("utf-8"), w.DWORD()
        while data:
            if not self.k.WriteFile(self.input, data, len(data), c.byref(count), None):
                raise c.WinError(c.get_last_error())
            data = data[count.value :]

    def isalive(self):
        import ctypes as c
        from ctypes import wintypes as w

        code = w.DWORD()
        return bool(
            self.process
            and self.k.GetExitCodeProcess(self.process, c.byref(code))
            and code.value == 259
        )

    def setwinsize(self, rows, cols):
        if self.k.ResizePseudoConsole(self.console, self.coord(cols, rows)) < 0:
            raise RuntimeError("ResizePseudoConsole failed")

    def terminate(self, force=True):
        if self.isalive():
            self.k.TerminateProcess(self.process, 1)

    def close(self, force=True):
        if self.console:
            self.k.ClosePseudoConsole(self.console)
            self.console = None
        for name in ("input", "output", "process"):
            handle = getattr(self, name)
            if handle:
                self.k.CloseHandle(handle)
                setattr(self, name, None)
        self.closed = True


def recording_environment(capture, overrides=None):
    # Native user settings must not silently change the scripted rendering,
    # gain, shortcuts, identity keys, or capture device on a later run.
    home = capture.parent / "runtime-home"
    home.mkdir(exist_ok=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith("ASCII_CHAT_")}
    env.update(
        TERM="xterm-256color",
        COLORTERM="truecolor",
        LANG="C.UTF-8",
        LOG_LEVEL="INFO",
        HOME=str(home),
        USERPROFILE=str(home),
        APPDATA=str(home),
        XDG_CONFIG_HOME=str(home),
    )
    env.update(overrides or {})
    return env


class Terminal:
    """A separate real PTY, never the user's active console or webcam session."""

    def __init__(self, command, cols, rows, capture, env_overrides=None):
        env = recording_environment(capture, env_overrides)
        COMMANDS.append(command)
        if os.name == "nt":
            self.child = WindowsTerminal(command, cols, rows, env)
        else:
            from pexpect import spawn

            self.child = spawn(
                command[0],
                command[1:],
                cwd=str(ROOT),
                env=env,
                dimensions=(rows, cols),
                encoding="utf-8",
                codec_errors="strict",
                timeout=None,
            )
        self.start = time.monotonic()
        self.capture = capture
        self.problem = None
        self.thread = threading.Thread(target=self.read, daemon=True)
        self.thread.start()

    def read(self):
        try:
            with gzip.open(self.capture, "wt", encoding="utf-8") as out:
                while True:
                    text = (
                        self.child.read(PTY_READ_CHUNK_CHARS)
                        if os.name == "nt"
                        else self.child.read_nonblocking(
                            PTY_READ_CHUNK_CHARS, timeout=None
                        )
                    )
                    if not text:
                        break
                    if "\ufffd" in text:
                        raise RuntimeError(
                            "Terminal capture contains replacement characters; refusing to render corrupted UTF-8"
                        )
                    event = [time.monotonic() - self.start, "out", text]
                    out.write(json.dumps(event, ensure_ascii=True) + "\n")
                    # ConPTY asks terminal capabilities; answer as a dark VT terminal.
                    if "\x1b[c" in text:
                        self.send("\x1b[?1;2c")
                    if "\x1b[6n" in text:
                        self.send("\x1b[1;1R")
                    if "\x1b]11;?" in text:
                        self.send("\x1b]11;rgb:0000/0000/0000\x1b\\")
        except (EOFError, OSError):
            pass
        except Exception as error:
            # pexpect's EOF exception is separate from the built-in EOFError.
            if type(error).__name__ != "EOF":
                self.problem = repr(error)

    def send(self, keys):
        if os.name == "nt":
            self.child.write(keys)
        else:
            self.child.send(keys)

    def resize(self, cols, rows):
        self.child.setwinsize(rows, cols)

    def wait(self, seconds):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if self.problem:
                raise RuntimeError(self.problem)
            if not self.child.isalive():
                raise RuntimeError(
                    f"ascii-chat exited early; inspect {self.capture} and its .log file"
                )
            time.sleep(min(0.02, max(0, deadline - time.monotonic())))

    def alive(self):
        return self.child.isalive()

    def wait_log(self, path, marker, timeout=30):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if path.is_file() and marker in path.read_text(
                encoding="utf-8", errors="replace"
            ):
                return time.monotonic() - self.start
            self.wait(0.05)
        raise RuntimeError(f"Timed out waiting for {marker!r}; inspect {path}")

    def close(self):
        try:
            if self.alive():
                try:
                    self.send("\x03")
                except (EOFError, OSError):
                    pass
            # Keep the reader draining while native cleanup finishes.
            deadline = time.monotonic() + 10
            while self.alive() and time.monotonic() < deadline:
                self.thread.join(0.1)
            if self.alive():
                self.child.terminate(force=True)
        finally:
            self.child.close(force=True)
            self.thread.join(3)
        if self.thread.is_alive():
            raise RuntimeError("Terminal reader did not finish draining its recording")
        if self.problem:
            raise RuntimeError(self.problem)


def native_command(args, name, source, splash, cols=None, rows=None):
    # The binary appends logs. A fresh file makes readiness markers unambiguous
    # when re-recording in the same work directory.
    (args.work_dir / (name + ".log")).write_text("", encoding="utf-8")
    return [
        str(args.binary),
        "--no-check-update",
        "--log-file",
        str(args.work_dir / (name + ".log")),
        "--log-level",
        "info",
        "mirror",
        *source,
        "--width",
        str(cols or args.cols),
        "--height",
        str(rows or args.rows),
        "--fps",
        str(FPS),
        "--utf8",
        "true",
        "--color-mode",
        "truecolor",
        "--splash-screen=" + str(splash).lower(),
        # Analysis uses decoded media before speaker gain. Silence the live
        # monitor while recording; mux the clean source soundtrack later.
        "--audio=true" if "--file" in source else "--audio=false",
        "--audio-source",
        "media",
        "--volume",
        "0",
    ]


def call_chapters():
    return [
        Chapter(
            f"call-{i}",
            9.5 if i == 4 else 1.5,
            "4-person call (muted)" if i == 4 else f"Group call: {i}/4",
        )
        for i in range(1, 5)
    ]


def unused_port():
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


def prepare_call(args):
    directory = args.work_dir / "call-sources"
    directory.mkdir(exist_ok=True)
    sources = args.call_media_file
    if sources is None:
        sources = []
        for url in CALL_SOURCES:
            path = directory / url.rsplit("/", 1)[-1]
            if not path.exists():
                temporary = path.with_suffix(".download")
                print(f"Downloading call sample: {url}", flush=True)
                urllib.request.urlretrieve(url, temporary)
                temporary.replace(path)
            sources.append(path)
    identity = {
        "recipe": 5,
        "runtime_profile": "isolated-defaults-v1",
        "chapter_seconds": [c.seconds for c in call_chapters()],
        "binary": hashlib.sha256(args.binary.read_bytes()).hexdigest(),
        "dll": hashlib.sha256(
            args.binary.with_name("asciichat.dll").read_bytes()
        ).hexdigest()
        if os.name == "nt"
        else None,
        "cols": args.cols,
        "rows": args.rows,
        "sources": [
            {
                "path": str(p.resolve()),
                "sha256": hashlib.sha256(p.read_bytes()).hexdigest(),
            }
            for p in sources
        ],
    }
    cache = args.work_dir / "call.recording.json"
    if args.reuse_capture and cache.exists():
        saved = json.loads(cache.read_text(encoding="utf-8"))
        if saved["fingerprint"] == identity:
            for recorded, chapter in zip(
                saved["evidence"]["chapters"], call_chapters()
            ):
                recorded["label"] = chapter.label
            return saved["evidence"]
    files = []
    for index, source in enumerate(sources, 1):
        target = directory / f"participant-{index}.mp4"
        crop = CALL_CROPS[index - 1] if args.call_media_file is None else None
        framing = (crop + "," if crop else "") + "eq=contrast=1.15:brightness=0.04,"
        # Keep Foreman facing the lens before his camera pans away. Other
        # clips play their full ten-second conversation before looping.
        run(
            [
                args.ffmpeg,
                "-v",
                "error",
                "-y",
                "-i",
                source,
                "-t",
                "6" if index == 4 and args.call_media_file is None else "10",
                "-an",
                "-vf",
                f"{framing}{media_fit_filter(args.cols, args.rows)},fps={FPS}",
                "-c:v",
                "libx264",
                "-preset",
                "fast",
                "-crf",
                "18",
                "-pix_fmt",
                "yuv420p",
                target,
            ]
        )
        if any(s["codec_type"] == "audio" for s in probe(target, args)["streams"]):
            raise RuntimeError("Call input unexpectedly contains audio")
        files.append(target)
    evidence = record_call(args, files)
    evidence["sources"] = identity["sources"]
    evidence["source_collection"] = (
        "https://media.xiph.org/video/derf/" if args.call_media_file is None else None
    )
    cache.write_text(
        json.dumps({"fingerprint": identity, "evidence": evidence}, indent=2),
        encoding="utf-8",
    )
    return evidence


def record_call(args, files):
    tcp, websocket = unused_port(), unused_port()
    while websocket == tcp:
        websocket = unused_port()
    terminals, commands, selected = [], [], []
    server_log = args.work_dir / "call-server.log"
    server_log.write_text("", encoding="utf-8")
    base = [str(args.binary), "--no-check-update"]
    server_command = base + [
        "--log-file",
        str(server_log),
        "--log-level",
        "debug",
        "server",
        "127.0.0.1",
        "--port",
        str(tcp),
        "--websocket-port",
        str(websocket),
        "--status-screen=false",
        "--password",
        "readme-demo-local-call",
    ]
    try:
        # Debug-build automation avoids interactive TOFU prompts and modifying
        # the user's known_hosts. The loopback call remains encrypted.
        automated = {"CLAUDECODE": "1"}
        server = Terminal(
            server_command,
            args.cols,
            args.rows,
            args.work_dir / "call-server.cast.jsonl.gz",
            automated,
        )
        terminals.append(server)
        commands.append(server_command)
        server.wait_log(server_log, "Server accepting connections")
        observer = None
        for index, (file, chapter) in enumerate(zip(files, call_chapters()), 1):
            log = args.work_dir / f"call-client-{index}.log"
            log.write_text("", encoding="utf-8")
            command = base + [
                "--log-file",
                str(log),
                "--log-level",
                "info",
                "client",
                f"127.0.0.1:{tcp}",
                "--password",
                "readme-demo-local-call",
                "--file",
                str(file),
                "--loop",
                "--audio=false",
                "--audio-source",
                "media",
                "--volume",
                "0",
                "--microphone-volume",
                "0",
                "--video-codec",
                "raw",
                "--width",
                str(args.cols),
                "--height",
                str(args.rows),
                "--fps",
                str(FPS),
                "--splash-screen=false",
            ]
            client = Terminal(
                command,
                args.cols,
                args.rows,
                args.work_dir
                / (
                    "call.cast.jsonl.gz"
                    if index == 1
                    else f"call-client-{index}.cast.jsonl.gz"
                ),
                automated,
            )
            terminals.append(client)
            commands.append(command)
            observer = observer or client
            client.wait_log(log, "Connected")
            server.wait_log(server_log, f"now {index} clients")
            # Keep earlier participants connected and rendering throughout.
            # Trim only startup latency, holding each settled native layout.
            observer.wait(1)
            start = time.monotonic() - observer.start
            selected.append(
                {
                    **asdict(chapter),
                    "start": start,
                    "end": start + chapter.seconds,
                    "cols": args.cols,
                    "rows": args.rows,
                    "cell_scale": args.art_cell_scale,
                }
            )
            print(f"  Call: {index} connected participant(s)", flush=True)
            observer.wait(chapter.seconds)
            if any(not terminal.alive() for terminal in terminals):
                raise RuntimeError("A call participant exited during the scene")
        return {
            "chapters": selected,
            "commands": commands,
            "muted": True,
            "participants": 4,
        }
    finally:
        cleanup_errors = []
        for terminal in reversed(terminals):
            try:
                terminal.close()
            except Exception as error:
                cleanup_errors.append(error)
        if cleanup_errors and sys.exc_info()[0] is None:
            raise RuntimeError(f"Call cleanup failed: {cleanup_errors}")


def record(args, main):
    path = args.work_dir / "main.cast.jsonl.gz"
    p = Terminal(
        native_command(
            args,
            "main",
            ["--file", str(args.work_dir / "performance.mkv"), "--pause"],
            True,
        ),
        args.ui_cols,
        args.ui_rows,
        path,
    )
    evidence = {"main": [], "ui": [], "patterns": []}
    try:
        # Let initialization finish, recording all real splash frames. The edit
        # selects its cleanest animation and stretches it to the splash dwell.
        p.wait_log(args.work_dir / "main.log", "Paused (--pause flag)")
        p.wait(0.15)
        evidence["splash_end"] = time.monotonic() - p.start
        p.resize(args.cols, args.rows)
        p.wait(0.3)
        p.send(" ")
        evidence["play"] = p.wait_log(
            args.work_dir / "main.log", "@handle_keyboard_input(): Playing"
        )
        scheduled = evidence["play"]
        for c in main:
            now = scheduled
            p.wait(max(0, now - (time.monotonic() - p.start)))
            print(f"  {now:5.1f}s  {c.name}", flush=True)
            skip_filters = c.keys.count("f") > 1
            if skip_filters:
                # Cut these paused transitions out, so skipped filters never
                # flash in the export and the soundtrack remains continuous.
                p.send(" ")
                p.wait(0.06)
            for key in c.keys:
                p.send(key)
                # Distinct events allow a frame to observe adjacent toggles.
                if len(c.keys) > 1:
                    p.wait(0.025)
            if skip_filters:
                p.wait(0.06)
                p.send(" ")
                p.wait(0.08)
                now = scheduled = time.monotonic() - p.start
            evidence["main"].append(
                {
                    **asdict(c),
                    "start": now,
                    "end": now + c.seconds,
                    "cols": args.cols,
                    "rows": args.rows,
                    "cell_scale": args.art_cell_scale,
                }
            )
            p.wait(max(0, c.seconds - (time.monotonic() - p.start - now)))
            scheduled += c.seconds
        p.send("z")
        p.wait(0.15)
        outro = tui_chapters(args.segment_duration_scale)[-1]
        start = time.monotonic() - p.start
        evidence["main"].append(
            {
                **asdict(outro),
                "start": start,
                "end": start + outro.seconds,
                "cols": args.cols,
                "rows": args.rows,
                "cell_scale": args.art_cell_scale,
            }
        )
        p.wait(outro.seconds)
    finally:
        p.close()
    # The sync inspector needs 110 columns. Fit its complete grid to the canvas.
    p = Terminal(
        native_command(
            args,
            "ui",
            ["--file", str(args.work_dir / "performance.mkv"), "--pause"],
            False,
            args.ui_cols,
            args.ui_rows,
        ),
        args.ui_cols,
        args.ui_rows,
        args.work_dir / "ui.cast.jsonl.gz",
    )
    try:
        p.wait_log(args.work_dir / "ui.log", "Paused (--pause flag)")
        p.send(" ")
        p.wait_log(args.work_dir / "ui.log", "@handle_keyboard_input(): Playing")
        for c in tui_chapters(args.segment_duration_scale)[:-1]:
            if c.resize:
                p.resize(*c.resize)
            for key in c.keys:
                p.send(key)
                p.wait(0.08)
            # Cut input/resize propagation out of the final montage.
            p.wait(0.3)
            start = time.monotonic() - p.start
            evidence["ui"].append(
                {
                    **asdict(c),
                    "start": start,
                    "end": start + c.seconds,
                    "cols": c.resize[0] if c.resize else args.ui_cols,
                    "rows": c.resize[1] if c.resize else args.ui_rows,
                    "cell_scale": 1,
                    "fit_grid": True,
                }
            )
            print(f"  {start:5.1f}s  {c.name}", flush=True)
            p.wait(c.seconds)
        p.resize(args.ui_cols, args.ui_rows)
        p.wait(0.4)
        p.send("?")
        p.wait(0.15)
    finally:
        p.close()
    for pattern in (0, 1):
        name = f"pattern-{pattern}"
        p = Terminal(
            native_command(args, name, [f"--test-pattern={pattern}"], False),
            args.cols,
            args.rows,
            args.work_dir / (name + ".cast.jsonl.gz"),
        )
        try:
            p.wait_log(
                args.work_dir / (name + ".log"),
                "Pipeline created successfully, running main loop",
            )
            p.wait(0.3)
            start = time.monotonic() - p.start
            seconds = 6 * args.segment_duration_scale
            p.wait(seconds)
            evidence["patterns"].append(
                {
                    "name": name,
                    "start": start,
                    "end": start + seconds,
                    "seconds": seconds,
                    "label": f"--test-pattern={pattern}",
                    "cols": args.cols,
                    "rows": args.rows,
                    "cell_scale": args.art_cell_scale,
                }
            )
        finally:
            p.close()
    return evidence


def find_font(args):
    choices = [args.font] if args.font else []
    choices += [
        Path(x)
        for x in (
            "C:/Windows/Fonts/JetBrainsMonoNerdFont-Regular.ttf",
            "C:/Windows/Fonts/consola.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
            "/System/Library/Fonts/Menlo.ttc",
        )
    ]
    for path in choices:
        if path and path.is_file():
            return path
    raise ValueError("No monospaced font found; pass --font /path/to/font.ttf")


class Rasterizer:
    def __init__(self, args):
        from PIL import Image, ImageDraw, ImageFont

        self.Image, self.ImageDraw = Image, ImageDraw
        self.ImageFont = ImageFont
        self.args = args
        self.font_path = find_font(args)
        self.font = ImageFont.truetype(str(self.font_path), 13)
        # JetBrains Mono Nerd Font lacks several Zalgo combining marks.
        # Pillow does not perform the font fallback a real terminal provides.
        marks_font = Path("C:/Windows/Fonts/consola.ttf")
        self.marks_path = (
            marks_font if os.name == "nt" and marks_font.is_file() else self.font_path
        )
        self.marks_font = ImageFont.truetype(str(self.marks_path), 13)
        self.label_font = ImageFont.truetype(str(find_font(args)), 22)
        self.colors = {
            "default": "#dedede",
            "black": "#0c0c0c",
            "red": "#e06c75",
            "green": "#98c379",
            "brown": "#e5c07b",
            "blue": "#61afef",
            "magenta": "#c678dd",
            "cyan": "#56b6c2",
            "white": "#dcdfe4",
            "brightblack": "#676e7b",
            "brightred": "#ff757f",
            "brightgreen": "#b9e68c",
            "brightbrown": "#ffd68a",
            "brightblue": "#82baff",
            "brightmagenta": "#e3a1f6",
            "brightcyan": "#83e2ea",
            "brightwhite": "#ffffff",
        }

    def color(self, value, background=False):
        if value == "default" and background:
            return "#0c0c0c"
        return (
            "#" + value
            if re.fullmatch("[0-9a-fA-F]{6}", value)
            else self.colors.get(value, "#dedede")
        )

    @functools.lru_cache(maxsize=4)
    def fonts(self, scale):
        return (
            self.ImageFont.truetype(str(self.font_path), 13 * scale),
            self.ImageFont.truetype(str(self.marks_path), 13 * scale),
        )

    @functools.lru_cache(maxsize=8192)
    def mask(self, char, scale=1):
        # Extra vertical room retains Zalgo's combining marks across cell rows.
        mask = self.Image.new("L", (CELL_W * 2 * scale, CELL_H * 3 * scale))
        font, marks_font = self.fonts(scale)
        draw = self.ImageDraw.Draw(mask)
        decomposed = unicodedata.normalize("NFD", char)
        base = "".join(c for c in decomposed if not unicodedata.combining(c))
        baseline = (CELL_H + 13) * scale
        draw.text((0, baseline), base, font=font, anchor="ls", fill=255)
        above = below = 0
        for mark in decomposed:
            kind = unicodedata.combining(mark)
            if not kind:
                continue
            # Draw marks independently: BASIC Pillow layout advances combining
            # glyphs and switching the entire cell font moves its baseline.
            box = draw.textbbox((0, baseline), mark, font=marks_font, anchor="ls")
            x = (CELL_W * scale - (box[2] - box[0])) // 2 - box[0]
            shift = 0
            if kind == 230:
                shift = baseline - 10 * scale - above * 2 * scale - box[3]
                above += 1
            elif kind == 220:
                shift = baseline + scale + below * 2 * scale - box[1]
                below += 1
            draw.text(
                (x, baseline + shift), mark, font=marks_font, anchor="ls", fill=255
            )
        return mask

    def draw(self, screen, label, cell_scale=1, fit_grid=False):
        args = self.args
        cell_w, cell_h = CELL_W * cell_scale, CELL_H * cell_scale
        width, height = screen.columns * cell_w, screen.lines * cell_h
        if not fit_grid and (width > args.width or height > args.height):
            raise ValueError(
                "Complete terminal grid must fit the video canvas; refusing to crop"
            )
        canvas_w, canvas_h = max(args.width, width), max(args.height, height)
        image = self.Image.new("RGB", (canvas_w, canvas_h), "#0c0c0c")
        draw = self.ImageDraw.Draw(image)
        dx, dy = (canvas_w - width) // 2, (canvas_h - height) // 2
        glyphs = []
        for y, row in screen.buffer.items():
            for x, char in row.items():
                fg, bg = self.color(char.fg), self.color(char.bg, True)
                if char.reverse:
                    fg, bg = bg, fg
                px, py = dx + x * cell_w, dy + y * cell_h
                if bg != "#0c0c0c":
                    draw.rectangle((px, py, px + cell_w - 1, py + cell_h - 1), fill=bg)
                if char.data.strip():
                    glyphs.append((px, py, char.data, fg))
        for px, py, char, fg in glyphs:
            mask = self.mask(char, cell_scale)
            image.paste(fg, (px, py - cell_h, px + cell_w * 2, py + cell_h * 2), mask)
        if image.size != (args.width, args.height):
            image.thumbnail((args.width, args.height), self.Image.Resampling.LANCZOS)
            fitted = self.Image.new("RGB", (args.width, args.height), "#0c0c0c")
            fitted.paste(
                image,
                ((args.width - image.width) // 2, (args.height - image.height) // 2),
            )
            image = fitted
            draw = self.ImageDraw.Draw(image)
        if args.opt_text_overlay and label:
            box = draw.textbbox((0, 0), label, font=self.label_font)
            w, h = box[2] - box[0], box[3] - box[1]
            # Reserve the same visible margin when a larger export is scaled
            # down to the README's desktop player width.
            margin = max(
                OVERLAY_BOTTOM_MARGIN, round(args.width * OVERLAY_BOTTOM_MARGIN / 838)
            )
            x, y = (args.width - w) // 2, args.height - h - margin
            draw.rounded_rectangle(
                (x - 18, y - 10, x + w + 18, y + h + 12),
                radius=9,
                fill="#101923",
                outline="#42596d",
                width=1,
            )
            draw.text((x, y - box[1]), label, font=self.label_font, fill="#f1f6fb")
        return image


def events(path):
    with gzip.open(path, "rt", encoding="utf-8") as stream:
        for line in stream:
            yield json.loads(line)


class TerminalReplay:
    """Commit synchronized VT updates atomically, avoiding half-drawn frames."""

    def __init__(self, stream):
        self.stream = stream
        self.pending = ""
        self.frame = None

    def feed(self, text):
        self.pending += text
        changed = False
        while True:
            match = re.search(r"\x1b\[\?2026([hl])", self.pending)
            if not match:
                # Retain only a possible synchronized-update marker prefix.
                # Keeping arbitrary trailing text truncates static TUIs that
                # emit nothing further until their next input event.
                markers = ("\x1b[?2026h", "\x1b[?2026l")
                suffix = max(
                    (
                        n
                        for n in range(1, min(len(self.pending), 8) + 1)
                        if any(
                            marker.startswith(self.pending[-n:]) for marker in markers
                        )
                    ),
                    default=0,
                )
                complete = self.pending[:-suffix] if suffix else self.pending
                self.pending = self.pending[-suffix:] if suffix else ""
                if self.frame is not None:
                    self.frame += complete
                elif complete:
                    self.stream.feed(complete)
                    changed = True
                return changed
            before, self.pending = (
                self.pending[: match.start()],
                self.pending[match.end() :],
            )
            if self.frame is not None:
                self.frame += before
            elif before:
                self.stream.feed(before)
                changed = True
            if match[1] == "h":
                self.frame = ""
            elif self.frame is not None:
                self.stream.feed(self.frame)
                self.frame = None
                changed = True


def replay_terminal(cols, rows):
    """pyte omits ECMA-48 REP, which native ASCII RLE uses for long runs."""
    import pyte
    from wcwidth import wcwidth

    class RecordingScreen(pyte.Screen):
        def reset(self):
            super().reset()
            self.last_graphic = ""

        def draw(self, data):
            # pyte wraps before testing character width. A combining mark
            # following the rightmost cell must stay on that cell, preserving
            # pending auto-wrap until the next spacing character.
            if data.isascii():
                super().draw(data)
                if data:
                    self.last_graphic = data[-1]
                return
            for char in data:
                if (
                    wcwidth(char) == 0
                    and unicodedata.combining(char)
                    and self.cursor.x == self.columns
                ):
                    line = self.buffer[self.cursor.y]
                    last = line[self.columns - 1]
                    line[self.columns - 1] = last._replace(
                        data=unicodedata.normalize("NFC", last.data + char)
                    )
                    self.dirty.add(self.cursor.y)
                else:
                    super().draw(char)
                if wcwidth(char) > 0:
                    self.last_graphic = char
                elif self.last_graphic and (
                    unicodedata.combining(char) or char == "\ufe0f"
                ):
                    self.last_graphic += char

        def repeat_character(self, count=1):
            if self.last_graphic:
                self.draw(self.last_graphic * max(1, count))

    class RecordingStream(pyte.Stream):
        csi = {**pyte.Stream.csi, "b": "repeat_character"}
        events = pyte.Stream.events | {"repeat_character"}

    screen = RecordingScreen(cols, rows)
    return screen, TerminalReplay(RecordingStream(screen))


def verify_zalgo_capture(args, evidence):
    """Check every complete decorated frame, including intermittent failures."""
    chapter = next(c for c in evidence["main"] if c["name"] == "zalgo")
    pending, frame, checked = "", None, 0
    strip = lambda value: "".join(
        c for c in unicodedata.normalize("NFD", value) if not unicodedata.combining(c)
    )
    for when, _, text in events(args.work_dir / "main.cast.jsonl.gz"):
        if when < chapter["start"] - 0.5:
            continue
        if when > chapter["end"]:
            break
        if "\ufffd" in text:
            raise RuntimeError("Zalgo capture contains replacement characters")
        pending += text
        while match := re.search(r"\x1b\[\?2026([hl])", pending):
            before, pending = pending[: match.start()], pending[match.end() :]
            if frame is not None:
                frame += before
            if match[1] == "h":
                frame = ""
            elif frame is not None:
                if when >= chapter["start"] and any(
                    unicodedata.combining(c) for c in frame
                ):
                    expected = re.sub(
                        r"\x1b\[[0-?]*[ -/]*[@-~]", "", frame
                    ).splitlines()
                    if len(expected) != args.rows or any(
                        len(strip(row)) != args.cols for row in expected
                    ):
                        raise RuntimeError(
                            f"Zalgo source rows wrap at {when:.3f}s; inspect terminal capture"
                        )
                    screen, stream = replay_terminal(args.cols, args.rows)
                    stream.feed("\x1b[?2026h" + frame + "\x1b[?2026l")
                    if any(
                        strip(actual) != strip(wanted)
                        for actual, wanted in zip(screen.display, expected)
                    ):
                        raise RuntimeError(
                            f"Zalgo replay moved base glyph rows at {when:.3f}s"
                        )
                    checked += 1
                frame = None
    if not checked:
        raise RuntimeError("No complete decorated Zalgo frames available to verify")
    result = {
        "decorated_frames_checked": checked,
        "columns": args.cols,
        "rows": args.rows,
        "replacement_characters": 0,
        "misplaced_rows": 0,
    }
    (args.work_dir / "zalgo-verification.json").write_text(
        json.dumps(result, indent=2), encoding="utf-8"
    )
    print(
        f"Verified {checked} Zalgo frames: complete rows and stable base glyph positions",
        flush=True,
    )
    return result


def render_capture(args, name, selected, raster, cached=()):
    screen, stream = replay_terminal(args.cols, args.rows)
    iterator = iter(events(args.work_dir / (name + ".cast.jsonl.gz")))
    pending = next(iterator, None)
    outputs = []
    elapsed = 0.0
    for chapter in selected:
        if chapter["name"] in cached:
            elapsed += chapter["seconds"]
            outputs.append(args.work_dir / (chapter["name"] + ".mp4"))
            continue
        print("Rendering " + chapter["name"] + "...", flush=True)
        target_cols, target_rows = chapter["cols"], chapter["rows"]
        if screen.columns != target_cols or screen.lines != target_rows:
            screen.resize(lines=target_rows, columns=target_cols)
        file = args.work_dir / (chapter["name"] + ".mp4")
        command = [
            args.ffmpeg,
            "-hide_banner",
            "-loglevel",
            "error",
            "-y",
            "-f",
            "rawvideo",
            "-pixel_format",
            "rgb24",
            "-video_size",
            f"{args.width}x{args.height}",
            "-framerate",
            str(FPS),
            "-i",
            "pipe:0",
            "-an",
            "-c:v",
            "libx264",
            "-preset",
            "ultrafast",
            "-threads",
            "2",
            "-crf",
            "14",
            "-pix_fmt",
            "yuv420p",
            str(file),
        ]
        COMMANDS.append(command)
        encoder = subprocess.Popen(command, stdin=subprocess.PIPE)
        # Quantize chapter boundaries cumulatively so fractional dwell times
        # do not accumulate a frame of timing error at every transition.
        count = max(
            1, round((elapsed + chapter["seconds"]) * FPS) - round(elapsed * FPS)
        )
        elapsed += chapter["seconds"]
        last_image = None
        try:
            for index in range(count):
                when = chapter["start"] + index / FPS * (
                    (chapter["end"] - chapter["start"]) / chapter["seconds"]
                )
                changed = False
                while pending is not None and pending[0] <= when:
                    changed = stream.feed(pending[2]) or changed
                    pending = next(iterator, None)
                if changed or last_image is None:
                    last_image = raster.draw(
                        screen,
                        chapter["label"],
                        chapter.get("cell_scale", 1),
                        chapter.get("fit_grid", False),
                    )
                encoder.stdin.write(last_image.tobytes())
                if index == count // 2:
                    if chapter["name"] == "splash" and not any(
                        "__" in line for line in screen.display
                    ):
                        raise RuntimeError(
                            "Splash logo is missing; inspect native CRLF composition"
                        )
                    if chapter["name"] == "sync" and any(
                        "Terminal too small" in line for line in screen.display
                    ):
                        raise RuntimeError(
                            "Sync inspector does not fit; increase the TUI terminal width"
                        )
                    if chapter["name"] == "outro" and any(
                        "ascii-chat Keyboard Shortcuts" in line
                        for line in screen.display
                    ):
                        raise RuntimeError(
                            "Outro still shows keyboard help; inspect the recording's resize/input timing"
                        )
                    last_image.save(args.work_dir / (chapter["name"] + ".png"))
                    (args.work_dir / (chapter["name"] + ".txt")).write_text(
                        "\n".join(screen.display), encoding="utf-8"
                    )
        finally:
            encoder.stdin.close()
            code = encoder.wait()
        if code:
            raise RuntimeError(f"FFmpeg encoder failed for {file} with exit {code}")
        outputs.append(file)
    return outputs


def fingerprint(args):
    # Encoding-only options can change while reusing the exact same recording.
    return {
        "recipe": 11,
        "runtime_profile": "isolated-defaults-v1",
        "segment_duration_scale": args.segment_duration_scale,
        "binary": str(args.binary),
        "binary_sha256": hashlib.sha256(args.binary.read_bytes()).hexdigest(),
        "dll_sha256": hashlib.sha256(
            args.binary.with_name("asciichat.dll").read_bytes()
        ).hexdigest()
        if os.name == "nt"
        else None,
        "media": str(args.media_file),
        "media_sha256": hashlib.sha256(args.media_file.read_bytes()).hexdigest(),
        "start": args.media_file_start,
        "cols": args.cols,
        "rows": args.rows,
        "ui_cols": args.ui_cols,
        "ui_rows": args.ui_rows,
        "art_cell_scale": args.art_cell_scale,
        "chapters": [
            {k: v for k, v in asdict(c).items() if k != "label"}
            for c in chapters(args.segment_duration_scale)
            + tui_chapters(args.segment_duration_scale)
        ],
    }


def compatible_fingerprint(saved, current):
    saved = json.loads(json.dumps(saved))
    if saved.get("recipe") == 9:
        saved["recipe"] = 10
        saved.pop("face", None)
        saved.pop("face_sha256", None)
        saved["chapters"] = [c for c in saved["chapters"] if c["name"] != "face-follow"]
    for chapter in saved["chapters"]:
        chapter.pop("label", None)
    return saved == json.loads(json.dumps(current))


def omit_legacy_face(evidence):
    if any(c["name"] == "face-follow" for c in evidence["main"]):
        evidence["main"] = [c for c in evidence["main"] if c["name"] != "face-follow"]
        # The legacy outro also contains that face. End with clean dog-video
        # footage from the introduction rather than replaying the face clip.
        intro = next(c for c in evidence["main"] if c["name"] == "intro")
        outro = next(c for c in evidence["main"] if c["name"] == "outro")
        outro["end"] = intro["end"]
        outro["start"] = outro["end"] - outro["seconds"]
        evidence["outro_capture"] = "intro"


def audio_quality(args):
    command = [
        args.ffmpeg,
        "-hide_banner",
        "-nostats",
        "-i",
        str(args.output),
        "-vn",
        "-af",
        "astats",
        "-f",
        "null",
        "-",
    ]
    COMMANDS.append(command)
    result = subprocess.run(command, capture_output=True, text=True, check=True)
    (args.work_dir / "audio-quality.txt").write_text(result.stderr, encoding="utf-8")
    overall = result.stderr.rsplit("Overall", 1)[-1]
    peak = re.search(r"Peak level dB: ([-+\d.]+)", overall)
    rms = re.search(r"RMS level dB: ([-+\d.]+)", overall)
    if not peak or not rms or float(peak[1]) >= 0 or float(rms[1]) < -50:
        raise RuntimeError(
            "Encoded soundtrack is clipped or silent; inspect audio-quality.txt"
        )
    return {"peak_dbfs": float(peak[1]), "rms_dbfs": float(rms[1])}


def soundtrack_filter(args, length, call_start, call_seconds):
    # Insert actual silence and resume the music afterward, preserving the
    # earlier waveform/FFT alignment. Short edge fades prevent edit clicks.
    return (
        f"[1:a]adelay={round(3000 * args.segment_duration_scale)}:all=1,apad,"
        f"atrim=duration={length - call_seconds},asetpts=PTS-STARTPTS,asplit=2[pre][post];"
        f"[pre]atrim=end={call_start},afade=t=out:st={max(0, call_start - 0.04)}:d=0.04[before];"
        f"anullsrc=r=44100:cl=stereo,atrim=duration={call_seconds}[silent];"
        f"[post]atrim=start={call_start},asetpts=PTS-STARTPTS,afade=t=in:d=0.04[after];"
        f"[before][silent][after]concat=n=3:v=0:a=1,{atempo(args.speed)},"
        f"alimiter=limit=0.84:level=false:latency=true,"
        f"afade=t=out:st={max(0, length / args.speed - 1.5)}:d=1.5[a]"
    )


def option_values(args):
    return json.loads(json.dumps(vars(args), default=str))


def reproduction_command(args):
    """Explicit fresh-run recipe; never depend on the original capture cache."""
    command = [sys.executable, str(Path(__file__).resolve())]
    for action in parser()._actions:
        key = action.dest
        if key in ("help", "dry_run", "reuse_capture", "face_file"):
            continue
        value = getattr(args, key)
        if key == "font":
            value = find_font(args)
        elif key == "work_dir":
            value = args.work_dir.with_name(args.work_dir.name + "-reproduced")
        elif key == "output":
            value = args.output.with_name(args.output.stem + "-reproduced.mp4")
        flag = next(s for s in action.option_strings if s.startswith("--"))
        if value is None:
            continue
        if isinstance(value, bool):
            command.append(flag + "=" + str(value).lower())
        elif isinstance(value, list):
            for item in value:
                command.extend([flag, str(item)])
        else:
            command.extend([flag, str(value)])
    return command


def provenance(args):
    packages = {}
    for name in ("Pillow", "pyte", "pywinpty" if os.name == "nt" else "pexpect"):
        packages[name] = importlib.metadata.version(name)
    fonts = [find_font(args)]
    fallback = Path("C:/Windows/Fonts/consola.ttf")
    if os.name == "nt" and fallback.is_file() and fallback not in fonts:
        fonts.append(fallback)
    return {
        "python": sys.version,
        "platform": sys.platform,
        "packages": packages,
        "ffmpeg": subprocess.check_output(
            [args.ffmpeg, "-version"], text=True
        ).splitlines()[0],
        "ffprobe": subprocess.check_output(
            [args.ffprobe, "-version"], text=True
        ).splitlines()[0],
        "generator_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        "inputs": fingerprint(args),
        "fonts": [
            {"path": str(p), "sha256": hashlib.sha256(p.read_bytes()).hexdigest()}
            for p in fonts
        ],
    }


def verify_encoded_call(args, files, durations, evidence):
    names = [p.stem for p in files]
    call_names = [c.name for c in call_chapters()]
    expected = names.index(call_names[0])
    if (
        names[expected : expected + 4] != call_names
        or names[expected + 4] != "open-media"
        or "face-follow" in names
        or names[-3:] != ["outro", "pattern-0", "pattern-1"]
    ):
        raise RuntimeError(
            "Incorrect edit order: call must precede TUIs and both test patterns must finish the video"
        )
    commands = evidence["call"]["commands"]
    if len(commands) != 5 or any(
        "client" not in cmd
        or "--audio=false" not in cmd
        or any(
            flag in cmd for flag in ("--render-mode", "--color-mode", "--color-filter")
        )
        for cmd in commands[1:]
    ):
        raise RuntimeError("Expected four muted clients with default ASCII rendering")
    for chapter in call_names:
        text = (args.work_dir / (chapter + ".txt")).read_text(encoding="utf-8")
        if "\ufffd" in text or any(c in text for c in ("\u2580", "\u2584")):
            raise RuntimeError(
                f"{chapter} contains corrupted UTF-8 or half-block rendering"
            )
    call_start = sum(durations[:expected]) / args.speed
    call_length = sum(durations[expected : expected + 4]) / args.speed
    if (
        abs(call_length - sum(c.seconds for c in call_chapters()) / args.speed)
        > 2 / args.output_fps
    ):
        raise RuntimeError("Encoded call does not match the scripted duration")
    result = {
        "start": call_start,
        "seconds": call_length,
        "participants": 4,
        "default_ascii": True,
    }
    margin = max(0.1 / args.speed, 2 / args.output_fps)
    if call_length > 2 * margin:
        command = [
            args.ffmpeg,
            "-hide_banner",
            "-nostats",
            "-ss",
            str(call_start + margin),
            "-t",
            str(call_length - 2 * margin),
            "-i",
            str(args.output),
            "-vn",
            "-af",
            "astats",
            "-f",
            "null",
            "-",
        ]
        COMMANDS.append(command)
        measured = subprocess.run(command, capture_output=True, text=True, check=True)
        (args.work_dir / "call-audio-quality.txt").write_text(
            measured.stderr, encoding="utf-8"
        )
        match = re.search(
            r"Peak level dB:\s*(-?inf|[-+\d.]+)",
            measured.stderr.rsplit("Overall", 1)[-1],
        )
        if not match or float(match[1]) > -75:
            raise RuntimeError(
                "The encoded call is audible; inspect call-audio-quality.txt"
            )
        result["audio"] = {
            "silent": True,
            "peak_dbfs": float(match[1]) if math.isfinite(float(match[1])) else None,
        }
    else:
        result["audio"] = {
            "status": "too short to measure at this --speed/--output-fps"
        }
    four = names.index("call-4")
    start, seconds = sum(durations[:four]) / args.speed, durations[four] / args.speed
    result["distinct_panel_frames"] = []
    if seconds * min(8, args.output_fps) >= 3:
        width, height = args.width // 2, args.height // 2
        for x, y in ((0, 0), (width, 0), (0, height), (width, height)):
            command = [
                args.ffmpeg,
                "-v",
                "error",
                "-ss",
                str(start),
                "-t",
                str(seconds),
                "-i",
                str(args.output),
                "-an",
                "-vf",
                f"crop={width}:{height}:{x}:{y},fps={min(8, args.output_fps)},scale=64:64",
                "-pix_fmt",
                "gray",
                "-f",
                "framemd5",
                "-",
            ]
            COMMANDS.append(command)
            data = subprocess.check_output(command, text=True)
            hashes = {
                line.rsplit(",", 1)[-1].strip()
                for line in data.splitlines()
                if line and not line.startswith("#")
            }
            if len(hashes) < 2:
                raise RuntimeError(
                    "An encoded call panel is frozen; inspect the review screenshots"
                )
            result["distinct_panel_frames"].append(len(hashes))
    return result


def export_review(args, files, durations):
    from PIL import Image, ImageDraw

    directory = args.work_dir / "review"
    directory.mkdir(exist_ok=True)
    thumb_w = min(419, args.width)
    thumb_h = round(thumb_w * args.height / args.width)
    sheet = Image.new(
        "RGB", (thumb_w * 3, (thumb_h + 24) * math.ceil(len(files) / 3)), "#111111"
    )
    draw = ImageDraw.Draw(sheet)
    offset, shots = 0.0, []
    for index, (file, seconds) in enumerate(zip(files, durations)):
        middle = (offset + seconds / 2) / args.speed
        path = directory / (file.stem + ".png")
        run(
            [
                args.ffmpeg,
                "-v",
                "error",
                "-y",
                "-ss",
                middle,
                "-i",
                args.output,
                "-frames:v",
                "1",
                path,
            ]
        )
        with Image.open(path) as frame:
            image = frame.convert("RGB").resize(
                (thumb_w, thumb_h), Image.Resampling.LANCZOS
            )
        x, y = index % 3 * thumb_w, index // 3 * (thumb_h + 24)
        draw.text((x + 6, y + 3), f"{file.stem}  {middle:.2f}s", fill="white")
        sheet.paste(image, (x, y + 24))
        shots.append({"chapter": file.stem, "seconds": middle, "path": str(path)})
        offset += seconds
    contact = directory / "contact-sheet.png"
    sheet.save(contact)
    return {"contact_sheet": str(contact), "frames": shots}


def assemble(args, files, evidence):
    concat = args.work_dir / "concat.txt"
    # Relative names avoid FFmpeg's platform-specific escaping of drive paths.
    concat.write_text("".join(f"file '{p.name}'\n" for p in files), encoding="utf-8")
    durations = [float(probe(p, args)["format"]["duration"]) for p in files]
    length = sum(durations)
    call_indices = [i for i, p in enumerate(files) if p.stem.startswith("call-")]
    call_start = sum(durations[: call_indices[0]])
    call_seconds = sum(durations[i] for i in call_indices)
    # Silence under splash and the call; retain clean source music elsewhere.
    video_filter = f"setpts=(PTS-STARTPTS)/{args.speed},fps={args.output_fps}"
    graph = f"[0:v]{video_filter}[v];" + soundtrack_filter(
        args, length, call_start, call_seconds
    )
    encode = [
        "-preset",
        "slow" if args.optimize else "fast",
        "-crf",
        "20" if args.optimize else "16",
    ]
    audio_rate, sample_rate = ("160k" if args.optimize else "192k"), "48000"
    if args.optimize and args.target_size_mb:
        bitrate = (
            int(args.target_size_mb * 1e6 * 0.97 * 8 / (length / args.speed)) - 96000
        )
        if bitrate < 100000:
            raise ValueError(
                "Size budget is too small for this duration; use a larger --target-size-mb"
            )
        pass_log = args.work_dir / ("size-pass-" + args.output.stem)
        preset = "slow" if args.optimize else "fast"
        print(
            f"Two-pass size target: {args.target_size_mb} MB / video {bitrate / 1000:.0f}k / audio 96k / {args.output_fps:g} fps",
            flush=True,
        )
        run(
            [
                args.ffmpeg,
                "-hide_banner",
                "-loglevel",
                "error",
                "-y",
                "-f",
                "concat",
                "-safe",
                "0",
                "-i",
                concat,
                "-vf",
                video_filter,
                "-an",
                "-c:v",
                "libx264",
                "-threads",
                "4",
                "-preset",
                preset,
                "-pix_fmt",
                "yuv420p",
                "-b:v",
                bitrate,
                "-pass",
                "1",
                "-passlogfile",
                pass_log,
                "-f",
                "null",
                os.devnull,
            ]
        )
        encode = [
            "-preset",
            preset,
            "-b:v",
            bitrate,
            "-pass",
            "2",
            "-passlogfile",
            pass_log,
        ]
        audio_rate, sample_rate = "96k", "44100"
    run(
        [
            args.ffmpeg,
            "-hide_banner",
            "-loglevel",
            "error",
            "-y",
            "-filter_complex_threads",
            "2",
            "-f",
            "concat",
            "-safe",
            "0",
            "-i",
            concat,
            "-i",
            args.work_dir / "performance.mkv",
            "-filter_complex",
            graph,
            "-map",
            "[v]",
            "-map",
            "[a]",
            "-c:v",
            "libx264",
            *encode,
            "-threads",
            "4",
            "-pix_fmt",
            "yuv420p",
            "-c:a",
            "aac",
            "-b:a",
            audio_rate,
            "-ar",
            sample_rate,
            "-movflags",
            "+faststart",
            "-t",
            f"{length / args.speed:.8f}",
            args.output,
        ]
    )
    result = probe(args.output, args)
    video = next(s for s in result["streams"] if s["codec_type"] == "video")
    audio = next(s for s in result["streams"] if s["codec_type"] == "audio")
    if (
        not math.isclose(float(Fraction(video["avg_frame_rate"])), args.output_fps)
        or audio["codec_name"] != "aac"
    ):
        raise RuntimeError(
            "Output verification failed: expected requested frame rate and AAC audio"
        )
    if (
        video["codec_name"] != "h264"
        or video["width"] != args.width
        or video["height"] != args.height
        or abs(float(result["format"]["duration"]) - length / args.speed)
        > max(0.08, 2 / args.output_fps)
    ):
        raise RuntimeError(
            "Encoded video dimensions, codec, or duration differ from the recipe"
        )
    if (
        args.optimize
        and args.target_size_mb
        and int(result["format"]["size"]) > args.target_size_mb * 1e6
    ):
        raise RuntimeError(
            "Encoder exceeded requested size budget; inspect manifest/encode logs"
        )
    quality = audio_quality(args)
    print("Verifying encoded call and exporting review frames...", flush=True)
    verification = {
        "status": "passed",
        "call": verify_encoded_call(args, files, durations, evidence),
        "audio_quality": quality,
        "output_sha256": hashlib.sha256(args.output.read_bytes()).hexdigest(),
    }
    review = export_review(args, files, durations)
    command = reproduction_command(args)
    (args.work_dir / "reproduce.py").write_text(
        "# Generated by generate-readme-demo-video.py; records fresh without reusing captures.\n"
        "import subprocess\nimport sys\n\nif __name__ == '__main__':\n"
        "    subprocess.run([sys.executable, *"
        + repr(command[1:])
        + "], check=True)\n",
        encoding="utf-8",
    )
    (args.work_dir / "verification.json").write_text(
        json.dumps(verification, indent=2), encoding="utf-8"
    )
    manifest = {
        "options": option_values(args),
        "output_probe": result,
        "recording": evidence,
        "silent_call": {
            "start": call_start / args.speed,
            "seconds": call_seconds / args.speed,
        },
        "verification": verification,
        "review": review,
        "reproduction_command": command,
        "provenance": provenance(args),
        "commands": COMMANDS,
        "audio_quality": quality,
        "raster_version": 9,
        "chapters": [p.stem for p in files],
    }
    (args.work_dir / "manifest.json").write_text(
        json.dumps(manifest, indent=2), encoding="utf-8"
    )
    (args.work_dir / (args.output.stem + ".manifest.json")).write_text(
        json.dumps(manifest, indent=2), encoding="utf-8"
    )
    print(
        f"\nReady: {args.output}\n{result['format']['duration']} seconds / {args.output_fps:g} fps / {int(result['format']['size']) / 1e6:.2f} MB",
        flush=True,
    )
    print(
        f"Chapter images, text, logs, recordings and manifest: {args.work_dir}",
        flush=True,
    )


def main():
    args = parser().parse_args()
    if args.call_media_file is not None:
        if len(args.call_media_file) != 4:
            parser().error("provide exactly four --call-media-file arguments")
        args.call_media_file = [p.resolve() for p in args.call_media_file]
        if any(not p.is_file() for p in args.call_media_file):
            parser().error("each --call-media-file must exist")
    if not args.optimize:
        args.target_size_mb = None
    if args.output_fps > FPS:
        parser().error("--output-fps cannot exceed the 33 fps capture rate")
    if args.width < 688 or args.height < 448 or args.width % 2 or args.height % 2:
        parser().error(
            "use even pixel dimensions of at least 688x448 so the terminal has at least 86x28 cells"
        )
    if args.output.suffix.lower() != ".mp4":
        parser().error("--output must end in .mp4 (GitHub-compatible H.264/AAC)")
    args.ui_cols, args.ui_rows = max(110, args.width // CELL_W), args.height // CELL_H
    args.cols, args.rows = (
        args.width // CELL_W // args.art_cell_scale,
        args.ui_rows // args.art_cell_scale,
    )
    if args.cols < 20 or args.rows < 10:
        parser().error(
            "native art requires at least 20 columns and 10 rows; increase pixel dimensions or reduce --art-cell-scale"
        )
    main_chapters = chapters(args.segment_duration_scale)
    if args.dry_run:
        print(
            json.dumps(
                {
                    "fps": FPS,
                    "output_fps": args.output_fps,
                    "target_size_mb": args.target_size_mb,
                    "terminal": [args.cols, args.rows],
                    "output_pixels": [args.width, args.height],
                    "ui_terminal": [args.ui_cols, args.ui_rows],
                    "art_cell_scale": args.art_cell_scale,
                    "test_patterns": [
                        {
                            "name": f"pattern-{i}",
                            "seconds": 6 * args.segment_duration_scale,
                        }
                        for i in (0, 1)
                    ],
                    "call": [asdict(c) for c in call_chapters()],
                    "speed": args.speed,
                    "optimize": args.optimize,
                    "overlay": args.opt_text_overlay,
                    "media_start": args.media_file_start,
                    "chapters": [
                        asdict(c)
                        for c in main_chapters
                        + tui_chapters(args.segment_duration_scale)
                    ],
                    "chapter_order": chapter_order(
                        ["splash"] + [c.name for c in main_chapters] + ["outro"],
                        [c.name for c in call_chapters()],
                        [
                            c.name
                            for c in tui_chapters(args.segment_duration_scale)
                            if c.name != "outro"
                        ],
                        ["pattern-0", "pattern-1"],
                    ),
                    "seconds": (
                        sum(c.seconds for c in call_chapters())
                        + 15 * args.segment_duration_scale
                        + sum(
                            c.seconds
                            for c in main_chapters
                            + tui_chapters(args.segment_duration_scale)
                        )
                    )
                    / args.speed,
                },
                indent=2,
            )
        )
        return
    for name in ("binary", "media_file", "work_dir", "output", "face_file", "font"):
        if getattr(args, name) is not None:
            setattr(args, name, getattr(args, name).resolve())
    for name in ("binary", "media_file"):
        if not getattr(args, name).is_file():
            raise ValueError(
                f"Missing --{name.replace('_', '-')}: {getattr(args, name)}"
            )
    if (
        args.binary == args.output
        or args.media_file == args.output
        or args.face_file == args.output
    ):
        raise ValueError("--output must not overwrite an input")
    args.work_dir.mkdir(parents=True, exist_ok=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    for program in (args.ffmpeg, args.ffprobe):
        if not shutil.which(program):
            raise ValueError(f"Executable not found: {program}")
    import pyte  # noqa: F401 -- fail before recording if dependencies are absent

    raster = Rasterizer(args)
    identity = fingerprint(args)
    evidence_file = args.work_dir / "recording.json"
    if args.reuse_capture:
        saved = json.loads(evidence_file.read_text(encoding="utf-8"))
        # Overlay wording does not change the native keyboard performance.
        if not compatible_fingerprint(saved["fingerprint"], identity):
            raise ValueError(
                "Saved recording settings do not match; omit --reuse-capture or choose its original binary/media/dimensions/start"
            )
        evidence = saved["evidence"]
        omit_legacy_face(evidence)
    else:
        prepare(args, main_chapters)
        evidence = record(args, main_chapters)
        evidence_file.write_text(
            json.dumps({"fingerprint": identity, "evidence": evidence}, indent=2),
            encoding="utf-8",
        )
    evidence["call"] = prepare_call(args)
    labels = {
        c.name: c.label
        for c in main_chapters + tui_chapters(args.segment_duration_scale)
    }
    for chapter in evidence["main"] + evidence["ui"]:
        chapter["label"] = labels[chapter["name"]]
    verify_zalgo_capture(args, evidence)
    # Find clean splash frames from its actual output, before normal media.
    # The logo's first box-drawing output follows initialization diagnostics.
    splash_times = [
        t
        for t, _, text in events(args.work_dir / "main.cast.jsonl.gz")
        if t < evidence["play"] and "Video chat in your terminal" in text
    ]
    if len(splash_times) < 2:
        raise RuntimeError(
            "No complete rainbow splash captured; inspect main.cast.jsonl.gz"
        )
    splash_start, splash_end = splash_times[0], splash_times[-1]
    splash = {
        "name": "splash",
        "label": "ascii-chat - video chat in your terminal",
        "seconds": 3 * args.segment_duration_scale,
        "start": splash_start + 0.03,
        "end": splash_end,
        "cols": args.ui_cols,
        "rows": args.ui_rows,
        "cell_scale": 1,
        "fit_grid": True,
    }
    selected = [splash] + evidence["main"]
    extras = evidence["call"]["chapters"] + evidence["ui"] + evidence["patterns"]
    expected_names = chapter_order(
        [c["name"] for c in selected],
        [c["name"] for c in evidence["call"]["chapters"]],
        [c["name"] for c in evidence["ui"]],
        [c["name"] for c in evidence["patterns"]],
    )
    files = None
    cached = set()
    manifest_path = args.work_dir / "manifest.json"
    if args.reuse_capture and manifest_path.is_file():
        previous = json.loads(manifest_path.read_text(encoding="utf-8"))
        raster_options = (
            "width",
            "height",
            "cols",
            "rows",
            "ui_cols",
            "ui_rows",
            "art_cell_scale",
            "font",
            "opt_text_overlay",
        )
        current = option_values(args)
        candidates = [args.work_dir / (name + ".mp4") for name in expected_names]
        if previous.get("raster_version") == 9 and all(
            previous["options"].get(k) == current[k] for k in raster_options
        ):
            old = {
                c["name"]: c
                for key in ("main", "ui", "patterns")
                for c in previous["recording"][key]
            }
            old.update(
                {
                    c["name"]: c
                    for c in previous["recording"].get("call", {}).get("chapters", [])
                }
            )
            cached = {
                c["name"]
                for c in selected + extras
                if old.get(c["name"]) == c
                and (args.work_dir / (c["name"] + ".mp4")).is_file()
            }
        if (
            previous.get("raster_version") == 9
            and previous["recording"] == evidence
            and previous["chapters"] == expected_names
            and all(previous["options"].get(k) == current[k] for k in raster_options)
            and all(p.is_file() for p in candidates)
        ):
            print("Reusing rendered chapters; applying export settings...", flush=True)
            files = candidates
    if files is None:
        main_selection = [
            c
            for c in selected
            if not (c["name"] == "outro" and evidence.get("outro_capture"))
        ]
        files = render_capture(args, "main", main_selection, raster, cached)
        if evidence.get("outro_capture"):
            outro = next(c for c in selected if c["name"] == "outro")
            files += render_capture(args, "main", [outro], raster, cached)
        patterns = []
        for c in evidence["patterns"]:
            patterns += render_capture(args, c["name"], [c], raster, cached)
        patterns += render_capture(
            args, "call", evidence["call"]["chapters"], raster, cached
        )
        patterns += render_capture(args, "ui", evidence["ui"], raster, cached)
        rendered = {p.stem: p for p in files + patterns}
        files = [rendered[name] for name in expected_names]
    assemble(args, files, evidence)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, RuntimeError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(f"Error: {error}")
