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
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/ui/frame_buffer.h>
#include <libplatform/terminal.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_RECONNECT_TARGET_BUFFER_SIZE 256
#define UI_RECONNECT_DETAIL_BUFFER_SIZE 256

/**
 * Host-provided connection facts for the reconnect view. The values are
 * deliberately descriptive rather than another connection-state enum: native
 * and browser callers can pass their existing transport and handshake state.
 */
typedef struct {
  const char *target;
  const char *transport;
  const char *encryption;
  const char *handshake;
  const char *protocol;
  const char *last_error;
  uint32_t attempt;
  uint32_t attempts;
  uint32_t retry_seconds;
  bool can_cancel; ///< The host can cancel from this view.
  bool can_retry;  ///< The host can immediately start the next attempt.
  bool connected_before;
  bool use_colors;
} ui_reconnect_view_t;

/** Minimum dimensions for the centered reconnect panel. */
terminal_size_t ui_reconnect_minimum(void);

/** Render the independent reconnect TUI into an owned frame buffer. */
asciichat_error_t ui_reconnect_render(frame_buffer_t *output,
                                      terminal_size_t size,
                                      const ui_reconnect_view_t *view,
                                      uint64_t animation_frame);

/** Publish or remove the native controller's reconnect screen. */
ASCIICHAT_API asciichat_error_t ui_reconnect_controller_set(bool visible,
                                              const ui_reconnect_view_t *view);

#ifdef __cplusplus
}
#endif

/** @} */
