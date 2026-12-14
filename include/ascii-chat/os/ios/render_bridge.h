#pragma once

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/* Capture terminal output into the shared libvterm/FreeType renderer. */
ssize_t ios_render_bridge_write(int fd, const void *data, size_t length);
void ios_render_bridge_flush(void);
/* Record a native frame boundary; the display link drains it once. */
void ios_render_bridge_request_flush(void);
void ios_render_bridge_configure(int cols, int rows, double font_size_pt);
void ios_render_bridge_configure_font(int cols, int rows, double font_size_pt,
                                      const char *font_spec);
void ios_render_bridge_get_dimensions(int *cols, int *rows);

/* Copy the most recent frame as BGRA into caller-owned storage. */
int ios_render_bridge_read_frame(uint8_t *pixels, size_t capacity, int *width,
                                 int *height, int *pitch);
void ios_render_bridge_reset(void);
uint64_t ios_render_bridge_sequence(void);
