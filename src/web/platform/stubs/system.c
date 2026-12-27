/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <libplatform/system.h>

int platform_enable_keepawake(void) { return 0; }

void platform_disable_keepawake(void) {}

int platform_restore_timer_resolution(void) { return 0; }

signal_handler_t platform_signal(int, signal_handler_t) { return NULL; }

void platform_force_exit(int) {}

/** @} */
