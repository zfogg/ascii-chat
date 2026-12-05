#include <libplatform/symbols.h>
#include <libplatform/system.h>

int platform_enable_keepawake(void) {
  return 0;
}

void platform_disable_keepawake(void) {}

void symbol_cache_destroy(void) {}

int platform_restore_timer_resolution(void) {
  return 0;
}

signal_handler_t platform_signal(int, signal_handler_t) {
  return NULL;
}

void platform_force_exit(int) {}
