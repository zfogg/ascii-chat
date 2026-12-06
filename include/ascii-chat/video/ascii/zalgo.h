/**
 * @weakgroup video
 * @{
 */

/**
 * @file
 * @ingroup video
 */

#pragma once

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define ZALGO_MAX_MARKS 10
#define ZALGO_FIELD_AXIS_POINTS 8

#include <ascii-chat/asciichat_errno.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Decorate an ANSI frame with deterministic combining marks. Caller frees
 * *output. REP is expanded before decoration. Only printable ASCII bases are
 * decorated; whitespace, existing UTF-8, and escape sequences are preserved.
 * The byte limit excludes the NUL terminator; on overflow returns an error with
 * *output = NULL.
 */
asciichat_error_t zalgo_apply(const char *input, size_t length, int level,
                              size_t max_output_bytes, char **output);

/**
 * Decorate a live ANSI frame using its cell grid and an explicit monotonic
 * time. The buffer ownership and byte limit are the same as zalgo_apply().
 */
asciichat_error_t zalgo_apply_animated(const char *input, size_t length,
                                       int level, size_t max_output_bytes,
                                       uint64_t time_ns, char **output);

/** Motion and distance parameters shared by the ANSI and raster renderers. */
typedef struct {
  struct {
    float x, y;
    float inv_radius_squared;
  } points[ZALGO_FIELD_AXIS_POINTS * ZALGO_FIELD_AXIS_POINTS];
  uint64_t stream;
  unsigned point_count;
  float scale;
  float cell_aspect;
} zalgo_field_t;

/** Sample the drifting field once per frame. Cell aspect is height divided by
 * width. */
void zalgo_field_init(zalgo_field_t *field, uint32_t cols, uint32_t rows,
                      float cell_aspect, uint64_t time_ns);

/** Get the locally weighted combining marks at one occupied cell. */
unsigned zalgo_field_marks(const zalgo_field_t *field, uint32_t row,
                           uint32_t col, int level,
                           uint16_t marks[ZALGO_MAX_MARKS]);

/** Static distribution used by text snapshots. Returns 0-10 marks for one cell.
 */
unsigned zalgo_cell_marks(uint32_t row, uint32_t col, int level,
                          uint16_t marks[ZALGO_MAX_MARKS]);

#ifdef __cplusplus
}
#endif

/** @} */
