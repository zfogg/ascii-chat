/**
 * @weakgroup tui
 * @{
 */

/**
 * @file
 * @ingroup tui
 */

#pragma once
#include <ascii-chat/ui/frame_buffer.h>
#include <libplatform/terminal.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_MEDIA_MIN_COLS 20
#define UI_MEDIA_MIN_ROWS 10

bool ui_too_small(terminal_size_t actual, terminal_size_t minimum);
/** Format the warning without allocation, for independent diagnostic renderers.
 */
size_t ui_too_small_format(char *output, size_t capacity,
                           terminal_size_t actual, terminal_size_t minimum);
/** Never writes outside actual dimensions, including a 1x1 terminal. */
void ui_too_small_render(frame_buffer_t *buffer, terminal_size_t actual,
                         terminal_size_t minimum);

#ifdef __cplusplus
}
#endif

/** @} */
