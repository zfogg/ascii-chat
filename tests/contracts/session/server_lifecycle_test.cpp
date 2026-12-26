#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void session_server_lifecycle_test_setup(void);
extern "C" void session_server_lifecycle_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { session_server_lifecycle_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        session_server_lifecycle_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      session_server_lifecycle_test_teardown();
    }
  }
};
} // namespace

extern "C" void
server_lifecycle_test_missing_callbacks_and_conflicting_keepawake_reject_start_before_allocating_listener(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_lifecycle/"
    "missing_callbacks_and_conflicting_keepawake_reject_start_before_"
    "allocating_listener",
    "[server_lifecycle] [contract]") {
  server_lifecycle_test_missing_callbacks_and_conflicting_keepawake_reject_start_before_allocating_listener();
}
extern "C" void
server_lifecycle_test_listener_creation_failure_runs_mode_cleanup_without_starting_mode_or_event_loop(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_lifecycle/"
    "listener_creation_failure_runs_mode_cleanup_without_starting_mode_or_"
    "event_loop",
    "[server_lifecycle] [contract]") {
  server_lifecycle_test_listener_creation_failure_runs_mode_cleanup_without_starting_mode_or_event_loop();
}
extern "C" void
server_lifecycle_test_mode_failure_and_requested_shutdown_never_start_accepting_connections(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_lifecycle/"
    "mode_failure_and_requested_shutdown_never_start_accepting_connections",
    "[server_lifecycle] [contract]") {
  server_lifecycle_test_mode_failure_and_requested_shutdown_never_start_accepting_connections();
}
extern "C" void
server_lifecycle_test_event_loop_start_and_run_failures_return_the_failure_after_owned_resources_are_released(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_lifecycle/"
    "event_loop_start_and_run_failures_return_the_failure_after_owned_"
    "resources_are_released",
    "[server_lifecycle] [contract]") {
  server_lifecycle_test_event_loop_start_and_run_failures_return_the_failure_after_owned_resources_are_released();
}
extern "C" void
server_lifecycle_test_listener_options_preserve_ipv4_ipv6_websocket_and_packet_limits(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_lifecycle/"
    "listener_options_preserve_ipv4_ipv6_websocket_and_packet_limits",
    "[server_lifecycle] [contract]") {
  server_lifecycle_test_listener_options_preserve_ipv4_ipv6_websocket_and_packet_limits();
}
extern "C" void
server_lifecycle_test_mapping_and_advertisement_failures_are_nonfatal_and_remove_mappings_before_mode_cleanup(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_lifecycle/"
    "mapping_and_advertisement_failures_are_nonfatal_and_remove_mappings_"
    "before_mode_cleanup",
    "[server_lifecycle] [contract]") {
  server_lifecycle_test_mapping_and_advertisement_failures_are_nonfatal_and_remove_mappings_before_mode_cleanup();
}
extern "C" void
server_lifecycle_test_failed_renewal_worker_removes_both_tcp_and_websocket_mappings(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_lifecycle/"
    "failed_renewal_worker_removes_both_tcp_and_websocket_mappings",
    "[server_lifecycle] [contract]") {
  server_lifecycle_test_failed_renewal_worker_removes_both_tcp_and_websocket_mappings();
}
extern "C" void
server_lifecycle_test_renewal_attempts_each_expired_mapping_and_handles_failed_refresh_before_stop(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_lifecycle/"
    "renewal_attempts_each_expired_mapping_and_handles_failed_refresh_before_"
    "stop",
    "[server_lifecycle] [contract]") {
  server_lifecycle_test_renewal_attempts_each_expired_mapping_and_handles_failed_refresh_before_stop();
}
extern "C" void
server_lifecycle_test_status_worker_lifetime_tracks_start_success_and_failure(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_lifecycle/status_worker_lifetime_tracks_start_success_and_failure",
    "[server_lifecycle] [contract]") {
  server_lifecycle_test_status_worker_lifetime_tracks_start_success_and_failure();
}
