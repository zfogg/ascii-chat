/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <libplatform/keyboard.h>

bool keyboard_request_background(void) { return false; }

bool keyboard_input_available(void) { return false; }

keyboard_key_t keyboard_read_nonblocking(void) {
  return KEY_NONE; // No input available in WASM
}

void keyboard_destroy(void) {
  // No-op - no keyboard to destroy in WASM
}

/** @} */
