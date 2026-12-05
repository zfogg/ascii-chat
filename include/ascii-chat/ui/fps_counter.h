/**
 * @file ui/fps_counter.h
 * @brief ⏱️ FPS counter for measuring output write throughput
 * @ingroup session
 * @addtogroup session
 * @{
 *
 * Provides a rolling-window FPS counter that measures the actual throughput
 * of frame output operations (platform_write_all). Maintains a circular buffer
 * of timestamps to compute stable FPS readings.
 *
 * USAGE:
 * ------
 * ```c
 * fps_counter_t *fps = fps_counter_create();
 *
 * // After each frame write to terminal
 * fps_counter_tick(fps);
 *
 * // Get current FPS for display
 * float current_fps = fps_counter_get(fps);
 *
 * fps_counter_destroy(fps);
 * ```
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date February 2026
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Opaque FPS counter handle
 *
 * Maintains a rolling window of frame timestamps for FPS calculation.
 */
typedef struct fps_counter_s fps_counter_t;

/**
 * @brief Create a new FPS counter
 * @return Pointer to counter, or NULL on failure
 *
 * Creates and initializes a rolling-window FPS counter with a buffer
 * for 30 frame timestamps.
 *
 * @note Call fps_counter_destroy() to free resources when done.
 */
fps_counter_t *fps_counter_create(void);

/**
 * @brief Destroy FPS counter and free resources
 * @param counter Counter to destroy (can be NULL)
 */
void fps_counter_destroy(fps_counter_t *counter);

/**
 * @brief Record a frame timestamp
 * @param counter FPS counter (must not be NULL)
 *
 * Call this immediately after a frame write completes to record
 * the output throughput. Uses nanosecond-precision timing.
 */
void fps_counter_tick(fps_counter_t *counter);

/**
 * @brief Get the current FPS value
 * @param counter FPS counter (can be NULL)
 * @return Current FPS as a float, or 0.0 if counter is NULL or insufficient
 * data
 *
 * Returns a rolling-window average FPS based on the last 30 frames.
 * Stable FPS reading after at least 2 frames have been recorded.
 * Returns zero after two seconds without a completed frame. The next tick
 * starts a fresh window so pauses do not distort resumed playback.
 */
float fps_counter_get(fps_counter_t *counter);

/** Clear samples when the displayed screen changes. Single-owner API. */
void fps_counter_reset(fps_counter_t *counter);

/** Record/read using an explicit monotonic timestamp, in nanoseconds. */
void fps_counter_tick_at(fps_counter_t *counter, uint64_t now);
float fps_counter_get_at(fps_counter_t *counter, uint64_t now);

/** Presentation hooks. All calls for a counter must run on its owning thread.
 */
bool fps_counter_set_visible(fps_counter_t *counter, bool visible);
/** Set the effective frame-rate target shown beside the measured rate. */
void fps_counter_set_effective_fps(fps_counter_t *counter, unsigned int fps);
void fps_counter_frame_begin(fps_counter_t *counter, bool measure);
void fps_counter_write_begin(fps_counter_t *counter);
void fps_counter_write_end(fps_counter_t *counter, bool complete);
/** Finish at the supplied monotonic timestamp; failed or empty presentations do
 * not count. */
void fps_counter_frame_end(fps_counter_t *counter, uint64_t now);
/** Draw the overlay if visible and changed, and periodically report output
 * timing. */
void fps_counter_render(fps_counter_t *counter, int fd, int columns,
                        bool redrawn);
size_t fps_counter_format(fps_counter_t *counter, char *buffer, size_t capacity,
                          int columns, bool redrawn);

/** @} */

/** Count an acquired frame ID once, after its complete write. Zero denotes a
 * UI-only redraw. */
bool fps_counter_frame_begin_id(fps_counter_t *counter, uint64_t frame_id);

#ifdef __cplusplus
}
#endif
