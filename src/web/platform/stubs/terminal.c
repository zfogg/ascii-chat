/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <libplatform/terminal.h>

tty_info_t get_current_tty(void) { return (tty_info_t){0}; }

terminal_capabilities_t apply_color_mode_override(terminal_capabilities_t caps,
                                                  const terminal_options_t *) {
  return caps;
}

int terminal_clear_scrollback(int) { return 0; }

int terminal_reset(int) { return 0; }

void terminal_stop_resize_detection(void) {}

/** @} */
