/**
 * @file
 * @ingroup wasm_platform
 * @brief Platform initialization for WASM/Emscripten
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/asciichat_errno.h>

int platform_init(void) {
  // No special initialization needed for WASM
  return ASCIICHAT_OK;
}

void platform_destroy(void) {
  // No cleanup needed for WASM
}

/** @} */
