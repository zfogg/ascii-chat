/**
 * @file src/web/platform/stubs/misc.c
 * @brief Browser adapters for terminal, socket and process facilities.
 */

#include <libplatform/terminal.h>
#include <libplatform/keyboard.h>
#include <libplatform/socket.h>
#include <stddef.h>

int keyboard_init(void) {
  return 0;
}

int socket_init(void) {
  return 0;
}

tty_info_t get_current_tty(void) {
  tty_info_t tty = {0};
  return tty;
}

terminal_capabilities_t apply_color_mode_override(terminal_capabilities_t caps, const terminal_options_t *options) {
  (void)options;
  return caps;
}

/* Terminal stubs */
int terminal_clear_scrollback(int fd) {
  (void)fd;
  return 0;
}

int terminal_reset(int fd) {
  (void)fd;
  return 0;
}

/* Symbol cache stubs */
typedef void symbol_cache_t;
void symbol_cache_destroy(void) {}

/* Terminal resize detection stubs */
void terminal_stop_resize_detection(void) {}

int platform_restore_timer_resolution(void) {
  return 0;
}

/* Platform signal stubs */
typedef void (*signal_handler_t)(int);

signal_handler_t platform_signal(int sig, signal_handler_t handler) {
  (void)sig;
  (void)handler;
  return NULL;
}

void platform_force_exit(int exit_code) {
  (void)exit_code;
}

void set_interrupt_callback(void (*callback)(void)) {
  (void)callback;
}
