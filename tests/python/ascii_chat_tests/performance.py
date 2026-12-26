"""Assertions shared by the native frame-rate benchmarks."""


def count_ascii_frames(output: bytes, height: int) -> int:
    frames, remaining_rows = divmod(len(output.splitlines()), height)
    assert not remaining_rows, f"incomplete ASCII frame ({remaining_rows} rows)"
    return frames


def assert_frame_rate(frames: int, elapsed: float, minimum: float) -> None:
    fps = frames / elapsed
    measurement = (
        f"rendered {frames} frames in {elapsed:.2f}s ({fps:.1f} FPS, "
        f"minimum {minimum:g} FPS)"
    )
    print(measurement)
    assert fps >= minimum, measurement
