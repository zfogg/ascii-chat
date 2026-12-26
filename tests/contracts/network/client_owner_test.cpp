#define ASCIICHAT_C_TEARDOWN network_client_owner_test_teardown
#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void network_client_owner_test_setup(void);
extern "C" void network_client_owner_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { network_client_owner_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        network_client_owner_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      network_client_owner_test_teardown();
    }
  }
};
} // namespace

extern "C" void
client_owner_test_lan_selection_commits_the_chosen_endpoint_and_releases_query_results(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "lan_selection_commits_the_chosen_endpoint_and_releases_query_results",
    "[client_owner] [contract]") {
  client_owner_test_lan_selection_commits_the_chosen_endpoint_and_releases_query_results();
}
extern "C" void
client_owner_test_cancelled_lan_selection_preserves_configured_endpoint_and_cleans_up(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "cancelled_lan_selection_preserves_configured_endpoint_and_cleans_up",
    "[client_owner] [contract]") {
  client_owner_test_cancelled_lan_selection_preserves_configured_endpoint_and_cleans_up();
}
extern "C" void
client_owner_test_explicit_destination_and_disabled_discovery_do_not_open_the_picker(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "explicit_destination_and_disabled_discovery_do_not_open_the_picker",
    "[client_owner] [contract]") {
  client_owner_test_explicit_destination_and_disabled_discovery_do_not_open_the_picker();
}
extern "C" void
client_owner_test_device_failure_is_returned_before_connection_attempts_and_audio_failure_is_optional(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "device_failure_is_returned_before_connection_attempts_and_audio_failure_"
    "is_optional",
    "[client_owner] [contract]") {
  client_owner_test_device_failure_is_returned_before_connection_attempts_and_audio_failure_is_optional();
}
extern "C" void
client_owner_test_missing_render_callback_and_failed_dial_are_cleaned_up_by_the_owner(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "missing_render_callback_and_failed_dial_are_cleaned_up_by_the_owner",
    "[client_owner] [contract]") {
  client_owner_test_missing_render_callback_and_failed_dial_are_cleaned_up_by_the_owner();
}
extern "C" void
client_owner_test_failed_worker_join_is_retried_before_borrowed_resources_can_be_released(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "failed_worker_join_is_retried_before_borrowed_resources_can_be_released",
    "[client_owner] [contract]") {
  client_owner_test_failed_worker_join_is_retried_before_borrowed_resources_can_be_released();
}
extern "C" void
client_owner_test_expired_snapshot_on_disconnect_succeeds_and_does_not_request_reconnection(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "expired_snapshot_on_disconnect_succeeds_and_does_not_request_reconnection",
    "[client_owner] [contract]") {
  client_owner_test_expired_snapshot_on_disconnect_succeeds_and_does_not_request_reconnection();
}
extern "C" void
client_owner_test_live_connection_publishes_dimensions_and_retains_a_peer_rejection(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "live_connection_publishes_dimensions_and_retains_a_peer_rejection",
    "[client_owner] [contract]") {
  client_owner_test_live_connection_publishes_dimensions_and_retains_a_peer_rejection();
}
extern "C" void
client_owner_test_runtime_and_connection_creation_failures_do_not_attempt_unowned_cleanup(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "runtime_and_connection_creation_failures_do_not_attempt_unowned_cleanup",
    "[client_owner] [contract]") {
  client_owner_test_runtime_and_connection_creation_failures_do_not_attempt_unowned_cleanup();
}
extern "C" void
client_owner_test_retry_policy_distinguishes_fatal_rejections_from_transient_disconnects(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_owner/"
    "retry_policy_distinguishes_fatal_rejections_from_transient_disconnects",
    "[client_owner] [contract]") {
  client_owner_test_retry_policy_distinguishes_fatal_rejections_from_transient_disconnects();
}
