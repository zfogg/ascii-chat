/**
 * @weakgroup tui
 * @{
 */

/**
 * @file
 * @ingroup tui
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/ui/frame_buffer.h>
#include <libplatform/terminal.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Render the discovery invitation into a frame without writing to the
 * terminal. An empty string shows creation progress; joining shows connection
 * progress. Text is plain ASCII, and the Run instruction immediately follows
 * the string.
 */
ASCIICHAT_API void invitation_render(frame_buffer_t *buf, terminal_size_t size,
                                     const char *session_string, bool joining,
                                     int animation_frame, bool use_colors);

/** Shared rainbow logo used by the startup splash and discovery invitation. */
void invitation_render_logo(frame_buffer_t *buf, int cols, int animation_frame,
                            bool use_colors, bool compact);

/** Render a rainbow cloud line used by the reconnect status header. */
void invitation_render_rainbow_clouds(frame_buffer_t *buf, int cols,
                                      int animation_frame, bool use_colors,
                                      bool unicode);

#ifdef __cplusplus
}
#endif

/** @} */
