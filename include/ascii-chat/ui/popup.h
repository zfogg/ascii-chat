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
#include <ascii-chat/log/log.h>
#include <ascii-chat/ui/frame_buffer.h>
#include <libplatform/terminal.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  UI_POPUP_TOP,
  UI_POPUP_SEPARATOR,
  UI_POPUP_BOTTOM,
  UI_POPUP_RULE
} ui_popup_edge_t;
/** Shared chrome for streaming notices and nested dialog panels. No newline. */
ASCIICHAT_API asciichat_error_t ui_popup_rule(frame_buffer_t *output, int width,
                                              ui_popup_edge_t edge,
                                              bool double_border, bool unicode,
                                              log_color_t color);
ASCIICHAT_API asciichat_error_t ui_popup_frame(frame_buffer_t *output, int row,
                                               int column, int width,
                                               int height, log_color_t color);
ASCIICHAT_API asciichat_error_t ui_popup_frame_with_encoding(
    frame_buffer_t *output, int row, int column, int width, int height,
    log_color_t color, bool unicode);

/** Draw a frame with a centered, clipped title embedded in its top border. */
ASCIICHAT_API asciichat_error_t ui_popup_frame_titled(frame_buffer_t *output,
                                                      int row, int column,
                                                      int width, int height,
                                                      log_color_t color,
                                                      const char *title);

/** A compact modal drawn over an already-rendered terminal frame. */
/**
 * @brief When code needs to work with ui popup, it keeps `title`, `lines`,
 * `line_count`, `footer` here instead of scattering it across globals.
 * Initialization establishes the handles and sizes; teardown must release any
 * allocation, lock, thread, or callback context recorded in those fields.
 */
typedef struct {
  const char *title;
  const char *const *lines;
  size_t line_count;
  const char *footer;
  int minimum_width;
  int top_margin;
} ui_popup_t;

/** Draw a centered box without clearing the frame beneath it. */
ASCIICHAT_API bool ui_popup_render(frame_buffer_t *output, terminal_size_t size,
                                   const ui_popup_t *box);

#ifdef __cplusplus
}
#endif

/** @} */
