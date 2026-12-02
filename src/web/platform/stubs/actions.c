/**
 * @file src/web/platform/stubs/actions.c
 * @brief Browser adapters for terminal input and power management.
 */

#include <libplatform/keyboard.h>
#include <libplatform/system.h>

int platform_enable_keepawake(void) {
  return 0; // No-op in browser (browser manages power)
}

void platform_disable_keepawake(void) {
  // No-op in browser
}

bool keyboard_request_background(void) {
  return false;
}

bool keyboard_input_available(void) {
  return false;
}

keyboard_key_t keyboard_read_nonblocking(void) {
  return KEY_NONE; // No input available in WASM
}

void keyboard_destroy(void) {
  // No-op - no keyboard to destroy in WASM
}
