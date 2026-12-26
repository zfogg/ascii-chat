"""Validate the compiled test signal and optionally export one loop to WAV."""

import argparse
import ctypes as c
from pathlib import Path

import numpy as np


def main():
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
    from ascii_chat_tests.media import write_pcm_wav
    from ascii_chat_tests.audio_spectral import load

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library")
    parser.add_argument("--wav")
    args = parser.parse_args()
    lib = load(Path(args.library).resolve())
    lib.audio_test_pattern.restype = None
    lib.audio_test_pattern.argtypes = [
        c.POINTER(c.c_float),
        c.c_size_t,
        c.c_uint64,
        c.c_uint32,
    ]

    def render(position, count, rate):
        out = np.empty(count, dtype=np.float32)
        lib.audio_test_pattern(
            out.ctypes.data_as(c.POINTER(c.c_float)), count, position, rate
        )
        return out

    for rate in (44100, 48000):
        signal = render(0, 20 * rate, rate)
        assert np.isfinite(signal).all()
        assert np.max(np.abs(signal)) <= 0.18
        assert np.array_equal(signal, render(20 * rate, 20 * rate, rate))
        assert np.max(np.abs(signal[18 * rate :])) == 0
        for start in (0, 127, 4 * rate - 13, 12 * rate - 11, 20 * rate - 31):
            assert np.array_equal(
                render(start, 1024, rate), np.r_[signal, signal][start : start + 1024]
            )
        # The noise stream is derived from ascii_random_seed + SplitMix64.
        lib.ascii_random_seed.argtypes = [c.c_char_p]
        lib.ascii_random_seed.restype = None
        lib.ascii_random_seed(b"ascii-chat-audio-probe")

        def mix64(value):
            mask = (1 << 64) - 1
            value = ((value ^ (value >> 30)) * 0xBF58476D1CE4E5B9) & mask
            value = ((value ^ (value >> 27)) * 0x94D049BB133111EB) & mask
            return (value ^ (value >> 31)) & mask

        seed_val = 14695981039346656037
        for byte in b"ascii-chat-audio-probe":
            seed_val = ((seed_val ^ byte) * 1099511628211) & ((1 << 64) - 1)
        seed_val = mix64(seed_val) or 1
        noise_stream = mix64(seed_val ^ mix64(0x415544494F))

        for position in (12 * rate + rate // 8, 13 * rate + rate // 4):
            phase = position % (rate * 20)
            h = (mix64(noise_stream ^ mix64(phase)) >> 32) & 0xFFFFFFFF
            u = phase / rate - 12
            beat = u % 1
            envelope = np.sin(2 * np.pi * beat) if beat < 0.5 else 0
            expected = 0.045 * (h / 2147483648.0 - 1) * envelope * envelope
            assert np.isclose(render(position, 1, rate)[0], expected, atol=1e-7)
        # Sample positions wrap at UINT64_MAX just as uint64_t addition does.
        last = (1 << 64) - 1
        assert np.array_equal(
            render(last - 1, 4, rate),
            np.r_[render(last - 1, 2, rate), render(0, 2, rate)],
        )
        # Every audible section has meaningful energy, at conservative levels.
        for start, end in ((0, 4), (4, 8), (8, 12), (12, 16), (16, 18)):
            rms = np.sqrt(np.mean(signal[start * rate : end * rate] ** 2))
            assert 0.005 < rms < 0.12, (start, rms)
        # Verify the swept tone actually traverses the intended frequency range.
        for second, expected in ((8.5, 218), (11.5, 2063)):
            window = signal[int((second - 0.05) * rate) : int((second + 0.05) * rate)]
            peak = (
                np.argmax(abs(np.fft.rfft(window * np.hanning(len(window)))))
                * rate
                / len(window)
            )
            assert abs(peak - expected) < 60, (second, peak)
    if args.wav:
        write_pcm_wav(
            args.wav, (signal * 32767).astype("<i2").tobytes(), sample_rate=48000
        )
    print(
        "PASS: peak/RMS bounds, quiet rest, repeat, arbitrary block boundaries, sweep, 44.1/48 kHz"
    )


if __name__ == "__main__":
    main()
