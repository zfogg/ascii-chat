"""Check deterministic audio hash output and uint64 position wrap under sanitizers."""

from pathlib import Path
import ctypes
import os
import sys


def main():
    library = Path(sys.argv[1]).resolve()
    dll_directories = []
    if os.name == "nt":
        for directory in (
            library.parent,
            library.parent.parent / "vcpkg_installed/x64-windows/debug/bin",
            library.parent.parent / "vcpkg_installed/x64-windows/bin",
        ):
            if directory.is_dir():
                dll_directories.append(os.add_dll_directory(str(directory)))

    native = ctypes.CDLL(str(library))
    native.audio_test_pattern.argtypes = [
        ctypes.POINTER(ctypes.c_float),
        ctypes.c_size_t,
        ctypes.c_uint64,
        ctypes.c_uint32,
    ]
    native.audio_test_pattern.restype = None

    native.ascii_random_seed.argtypes = [ctypes.c_char_p]
    native.ascii_random_seed.restype = None
    native.ascii_random_seed(b"ascii-chat-audio-probe")

    def mix64(value):
        mask = (1 << 64) - 1
        value = ((value ^ (value >> 30)) * 0xBF58476D1CE4E5B9) & mask
        value = ((value ^ (value >> 27)) * 0x94D049BB133111EB) & mask
        return (value ^ (value >> 31)) & mask

    def fnv1a(data):
        mask = (1 << 64) - 1
        value = 14695981039346656037
        for byte in data:
            value = ((value ^ byte) * 1099511628211) & mask
        return value

    import math

    seed_val = mix64(fnv1a(b"ascii-chat-audio-probe")) or 1
    noise_stream = mix64(seed_val ^ mix64(0x415544494F))

    def samples(position, count, rate):
        output = (ctypes.c_float * count)()
        native.audio_test_pattern(output, count, position, rate)
        return list(output)

    # Independent reference values from SplitMix64 noise stream.
    for rate, position in (
        (44100, 534712),
        (44100, 584325),
        (48000, 582000),
        (48000, 636000),
    ):
        phase = position % (rate * 20)
        h = (mix64(noise_stream ^ mix64(phase)) >> 32) & 0xFFFFFFFF
        u = phase / rate - 12.0
        beat = u % 1.0
        envelope = math.sin(2.0 * math.pi * beat) if beat < 0.5 else 0.0
        fade = min(1.0, min(u, 4.0 - u) / 0.08)
        fade = math.sin(math.pi / 2.0 * fade)
        fade *= fade
        expected = 0.045 * (h / 2147483648.0 - 1.0) * envelope * envelope * fade
        actual = samples(position, 1, rate)[0]
        assert abs(actual - expected) < 1e-7, (rate, position, actual, expected)

    for rate in (44100, 48000):
        final_position = (1 << 64) - 1
        assert samples(final_position - 1, 4, rate) == (
            samples(final_position - 1, 2, rate) + samples(0, 2, rate)
        )
        assert samples(12 * rate - 11, 1024, rate) == (
            samples(12 * rate - 11, 11, rate) + samples(12 * rate, 1013, rate)
        )
    print("PASS: noise hash reference samples and uint64 position wrap")


if __name__ == "__main__":
    main()
