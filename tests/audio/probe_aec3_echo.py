"""Measure the compiled AEC3 path with known echo and independent near-end speech-like signals."""

# Apply the shared test policy before importing helpers or starting native children.
from pathlib import Path as _TestPath
import sys as _test_sys

_test_sys.path.insert(
    0,
    str(
        next(
            p
            for p in _TestPath(__file__).resolve().parents
            if (p / "tests" / "_environment.py").is_file()
        )
        / "tests"
    ),
)
import _environment  # noqa: F401


import ctypes as c
import json
import os
from pathlib import Path
import sys
import tempfile
import numpy as np
from ascii_chat_tests.audio_spectral import load

lib = load(Path(sys.argv[1]).resolve())
channels = 2 if "--stereo" in sys.argv[2:] else 1


from ascii_chat_tests.pipeline_ctypes import Config, Flags

lib.asciichat_shared_init.argtypes = [c.c_char_p, c.c_bool, c.c_bool]
lib.options_init.argtypes = [c.c_int, c.POINTER(c.c_char_p)]
lib.client_audio_pipeline_default_config.restype = Config
lib.client_audio_pipeline_create.argtypes = [c.POINTER(Config)]
lib.client_audio_pipeline_create.restype = c.c_void_p
lib.client_audio_pipeline_destroy.argtypes = [c.c_void_p]
lib.client_audio_pipeline_process_duplex.argtypes = [
    c.c_void_p,
    c.c_void_p,
    c.c_int,
    c.c_void_p,
    c.c_int,
    c.c_void_p,
]
previous = Path.cwd()
with tempfile.TemporaryDirectory() as directory:
    os.chdir(directory)
    assert lib.asciichat_shared_init(None, False, False) == 0
    args = [b"ascii-chat", b"--log-level=error", b"client", b"--spectral-audio=false"]
    argv = (c.c_char_p * (len(args) + 1))(*args, None)
    assert lib.options_init(len(args), argv) == 0
    results = []
    rate = 48000
    size = 18 * rate
    rng = np.random.default_rng(39)
    far = np.convolve(rng.normal(0, 0.2, size), np.ones(8) / 8, "same").astype(
        "float32"
    )
    time = np.arange(size) / rate
    pitch = 2 * np.pi * (170 * time + 3 * np.sin(2 * np.pi * 2 * time))
    near = (
        0.15
        * (0.6 + 0.4 * np.sin(2 * np.pi * 3 * time))
        * (np.sin(pitch) + 0.4 * np.sin(2 * pitch) + 0.2 * np.sin(3 * pitch))
    ).astype("float32")
    near[: 12 * rate] = 0
    if channels == 2:
        independent = np.convolve(
            rng.normal(0, 0.2, size), np.ones(8) / 8, "same"
        ).astype("float32")
        far = np.column_stack((far, independent))
        near = np.column_stack((near, near * 0.8))
    for delay_ms, level in [(40, 0.4), (100, 0.8)]:
        config = lib.client_audio_pipeline_default_config()
        assert (
            config.sample_rate,
            config.frame_duration_ms,
            config.opus_bitrate,
            config.opus_application,
            config.jitter_margin_ms,
        ) == (48000, 20, 32000, 2048, 60)
        config.flags = Flags(echo_cancel=True)
        config.processor.rnnoise_enabled = False
        config.channels = config.encoder_channels = channels
        pipeline = lib.client_audio_pipeline_create(c.byref(config))
        assert pipeline
        delay = delay_ms * 48
        echo = np.zeros_like(far)
        echo[delay:] = far[:-delay] * level
        echo[delay + 960 :] += far[: -delay - 960] * level * 0.2
        mic = echo + near
        out = np.zeros_like(far)
        for start in range(0, size, 480):
            lib.client_audio_pipeline_process_duplex(
                pipeline,
                far[start:].ctypes.data,
                480 * channels,
                mic[start:].ctypes.data,
                480 * channels,
                out[start:].ctypes.data,
            )
        assert np.isfinite(out).all()
        # Require echo reduction on every capture channel independently.
        erle = np.min(
            10
            * np.log10(
                np.mean(echo[8 * rate : 11 * rate] ** 2, axis=0)
                / np.maximum(1e-12, np.mean(out[8 * rate : 11 * rate] ** 2, axis=0))
            )
        )
        # Find the analysis/synthesis filterbank delay without assuming zero latency.
        reference = near[14 * rate : 17 * rate].reshape(-1)
        best = (-1, 0, 0)
        for lag in range(0, 2049):
            actual = out[14 * rate + lag : 17 * rate + lag].reshape(-1)
            gain = float(reference @ actual / (reference @ reference))
            corr = float(
                reference
                @ actual
                / np.sqrt((reference @ reference) * (actual @ actual) + 1e-20)
            )
            if corr > best[0]:
                best = (corr, lag, gain)
        result = dict(
            channels=channels,
            delay_ms=delay_ms,
            echo_gain=level,
            erle_db=float(erle),
            near_correlation=best[0],
            near_delay_samples=best[1],
            near_gain=best[2],
        )
        results.append(result)
        print(json.dumps(result), flush=True)
        assert erle > 10, result
        assert best[0] > 0.5 and 0.25 < best[2] < 1.5, result
        lib.client_audio_pipeline_destroy(pipeline)
    lib.options_state_destroy()
    lib.asciichat_shared_destroy()
    os.chdir(previous)
print(
    "PASS: AEC3 echo reduction and double-talk preservation; synthetic acoustic model, not hardware certification"
)
