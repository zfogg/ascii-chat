/**
 * @weakgroup module_ui
 * @{
 */

/**
 * @file
 * @ingroup module_ui
 */

#pragma once

/** Extra clipping storage for ellipsis, ANSI resets, and the terminating NUL.
 */
#define UI_CLIPPED_TEXT_OVERHEAD 32

#include <ascii-chat/api.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/ui/frame_buffer.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum { UI_ALIGN_LEFT, UI_ALIGN_RIGHT, UI_ALIGN_CENTER } ui_alignment_t;
/** ANSI-aware, UTF-8-safe clipping/padding into caller-owned storage. */
ASCIICHAT_API size_t ui_text_cell(char *out, size_t capacity, const char *text,
                                  int width, ui_alignment_t alignment);
/** Theme-aware numeric/boolean styling; numeric suffixes retain default color.
 */
ASCIICHAT_API void ui_text_values(char *out, size_t capacity, const char *text);
ASCIICHAT_API void ui_text_values_style(char *out, size_t capacity,
                                        const char *text,
                                        log_color_t zero_color);
ASCIICHAT_API void ui_text_render_values(frame_buffer_t *out, const char *text);
/** Theme-aware prefix for incremental formatting, derived from
 * colored_string(). */
ASCIICHAT_API const char *ui_text_color_prefix(log_color_t color);

#ifdef __cplusplus
}
#endif

/** @} */
