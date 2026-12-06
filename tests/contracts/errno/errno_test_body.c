#include "../worker_assert.h"
#include "../../catch2_c_assertions.h"
#define CHECK_WORKER ASCIICHAT_WORKER_ASSERT
#undef CHECK
#define CHECK(...) REQUIRE(__VA_ARGS__)
#include "../../standalone/errno/errno_fixture.h"

void errno_errno_test_setup(void) {
  log_init(NULL, LOG_WARN, false, false);
  errno_suppress(true);
}

void errno_errno_test_teardown(void) {
  CLEAR_ERRNO_ALL();
  errno_destroy();
  log_destroy();
}
void errno_test_diagnostic_verbosity_contract(void) {
  diagnostic_verbosity_contract();
}

void errno_test_network_recovery_contract(void) {
  network_recovery_contract();
}

void errno_test_peek_contract(void) {
  peek_contract();
}

void errno_test_stack_contract(void) {
  stack_contract();
}

void errno_test_selectable_errno_contract(void) {
  selectable_errno_contract();
}

void errno_test_scopes_and_history(void) {
  scopes_and_history();
}

void errno_test_capacity_contract(void) {
  capacity_contract();
}

void errno_test_formatted_error_contract(void) {
  formatted_error_contract();
}

void errno_test_cross_thread_contract(void) {
  cross_thread_contract();
}

void errno_test_cross_thread_history_timing(void) {
  cross_thread_history_timing();
}

void errno_test_concurrency_contract(void) {
  concurrency_contract();
}

void errno_test_scheduler_shutdown_and_first_exit_code(void) {
  REQUIRE((debug_stats_init()) == (ASCIICHAT_OK));
  REQUIRE((debug_stats_start_thread()) == (ASCIICHAT_OK));
  REQUIRE((debug_sync_start_thread(0, 0)) == (ASCIICHAT_OK));
  REQUIRE((debug_errno_start_thread()) == (ASCIICHAT_OK));
  debug_errno_print_delayed(60 * NS_PER_SEC_INT);
  debug_sync_print_state_delayed(60 * NS_PER_SEC_INT);
  debug_sync_print_backtrace_delayed(60 * NS_PER_SEC_INT);
  platform_sleep_ns(5 * NS_PER_MS_INT);
  uint64_t start = time_get_ns();
  debug_sync_destroy();
  debug_errno_destroy();
  debug_stats_destroy();
  REQUIRE(time_get_ns() - start < NS_PER_SEC_INT);
  errno_destroy();
  REQUIRE((asciichat_error_stats_get().registered_threads) == (0));
  errno_request_exit(ERROR_CRYPTO_AUTH);
  errno_request_exit(ERROR_MEDIA_OPEN);
  CLEAR_ERRNO_ALL();
  errno_shutdown();
  REQUIRE((errno_exit_code()) == (ERROR_CRYPTO_AUTH));
  errno_shutdown();
}
