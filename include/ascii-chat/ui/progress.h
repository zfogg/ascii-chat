/**
 * @weakgroup module_ui
 * @{
 */

/**
 * @file
 * @ingroup module_ui
 */

#pragma once
#include <ascii-chat/api.h>
#include <ascii-chat/ui/frame_buffer.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
/** Caller-owned ASCII/UTF-8 bar, styled using the active theme. */
ASCIICHAT_API void ui_progress_format(char *output, size_t capacity,
                                      double fraction, int width);
ASCIICHAT_API const char *ui_spinner_glyph(uint64_t elapsed_ns,
                                           bool use_colors);
/** Eight-dot animated indicator extracted from the update checker. */
ASCIICHAT_API void ui_spinner_render(frame_buffer_t *output, int row,
                                     int column, uint64_t elapsed_ns);

#ifdef __cplusplus
}
#endif

/** @} */
