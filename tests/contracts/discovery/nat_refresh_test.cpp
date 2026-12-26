#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void discovery_nat_refresh_test_setup(void);
extern "C" void discovery_nat_refresh_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { discovery_nat_refresh_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        discovery_nat_refresh_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      discovery_nat_refresh_test_teardown();
    }
  }
};
} // namespace

extern "C" void
nat_refresh_test_discovery_server_verification_fails_closed(void);
TEST_CASE_METHOD(ContractFixture,
                 "nat_refresh/discovery_server_verification_fails_closed",
                 "[nat_refresh] [contract]") {
  nat_refresh_test_discovery_server_verification_fails_closed();
}

extern "C" void
nat_refresh_test_stale_result_refreshes_without_overlap_or_cache_loss(void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/stale_result_refreshes_without_overlap_or_cache_loss",
    "[nat_refresh] [contract]") {
  nat_refresh_test_stale_result_refreshes_without_overlap_or_cache_loss();
}
extern "C" void
nat_refresh_test_failed_probe_and_failed_start_are_throttled_and_retryable(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/failed_probe_and_failed_start_are_throttled_and_retryable",
    "[nat_refresh] [contract]") {
  nat_refresh_test_failed_probe_and_failed_start_are_throttled_and_retryable();
}
extern "C" void
nat_refresh_test_host_liveness_uses_pongs_and_bounded_consecutive_failures(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/host_liveness_uses_pongs_and_bounded_consecutive_failures",
    "[nat_refresh] [contract]") {
  nat_refresh_test_host_liveness_uses_pongs_and_bounded_consecutive_failures();
}
extern "C" void
nat_refresh_test_failed_ping_sends_and_disconnected_transport_are_not_mistaken_for_a_live_host(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "failed_ping_sends_and_disconnected_transport_are_not_mistaken_for_a_live_"
    "host",
    "[nat_refresh] [contract]") {
  nat_refresh_test_failed_ping_sends_and_disconnected_transport_are_not_mistaken_for_a_live_host();
}
extern "C" void
nat_refresh_test_host_loss_reports_identity_and_waits_for_authoritative_handoff(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "host_loss_reports_identity_and_waits_for_authoritative_handoff",
    "[nat_refresh] [contract]") {
  nat_refresh_test_host_loss_reports_identity_and_waits_for_authoritative_handoff();
}
extern "C" void
nat_refresh_test_committed_tcp_role_change_clears_old_liveness_and_requires_a_new_connection(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "committed_tcp_role_change_clears_old_liveness_and_requires_a_new_"
    "connection",
    "[nat_refresh] [contract]") {
  nat_refresh_test_committed_tcp_role_change_clears_old_liveness_and_requires_a_new_connection();
}
extern "C" void
nat_refresh_test_webrtc_credentials_must_be_complete_bounded_and_compatible_with_relay_policy(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "webrtc_credentials_must_be_complete_bounded_and_compatible_with_relay_"
    "policy",
    "[nat_refresh] [contract]") {
  nat_refresh_test_webrtc_credentials_must_be_complete_bounded_and_compatible_with_relay_policy();
}
extern "C" void
nat_refresh_test_custom_turn_configuration_trims_urls_and_retains_full_credentials_without_network_io(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "custom_turn_configuration_trims_urls_and_retains_full_credentials_without_"
    "network_io",
    "[nat_refresh] [contract]") {
  nat_refresh_test_custom_turn_configuration_trims_urls_and_retains_full_credentials_without_network_io();
}
extern "C" void
nat_refresh_test_retry_exhaustion_is_terminal_and_retry_rebuilds_the_peer_manager_after_backoff(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "retry_exhaustion_is_terminal_and_retry_rebuilds_the_peer_manager_after_"
    "backoff",
    "[nat_refresh] [contract]") {
  nat_refresh_test_retry_exhaustion_is_terminal_and_retry_rebuilds_the_peer_manager_after_backoff();
}
extern "C" void
nat_refresh_test_backoff_is_saturated_before_shift_overflow_for_extreme_attempt_counts(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "backoff_is_saturated_before_shift_overflow_for_extreme_attempt_counts",
    "[nat_refresh] [contract]") {
  nat_refresh_test_backoff_is_saturated_before_shift_overflow_for_extreme_attempt_counts();
}
extern "C" void
nat_refresh_test_explicit_identity_configuration_is_copied_and_cancelled_start_does_not_connect(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "explicit_identity_configuration_is_copied_and_cancelled_start_does_not_"
    "connect",
    "[nat_refresh] [contract]") {
  nat_refresh_test_explicit_identity_configuration_is_copied_and_cancelled_start_does_not_connect();
}
extern "C" void
nat_refresh_test_multiple_identity_keys_are_loaded_completely_or_constructor_rejects_them(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "multiple_identity_keys_are_loaded_completely_or_constructor_rejects_them",
    "[nat_refresh] [contract]") {
  nat_refresh_test_multiple_identity_keys_are_loaded_completely_or_constructor_rejects_them();
}
extern "C" void
nat_refresh_test_absent_session_is_rejected_without_allocating_or_publishing_transport_state(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "absent_session_is_rejected_without_allocating_or_publishing_transport_"
    "state",
    "[nat_refresh] [contract]") {
  nat_refresh_test_absent_session_is_rejected_without_allocating_or_publishing_transport_state();
}
extern "C" void
nat_refresh_test_late_or_unexpected_webrtc_transport_does_not_change_the_direct_tcp_role(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "late_or_unexpected_webrtc_transport_does_not_change_the_direct_tcp_role",
    "[nat_refresh] [contract]") {
  nat_refresh_test_late_or_unexpected_webrtc_transport_does_not_change_the_direct_tcp_role();
}
extern "C" void
nat_refresh_test_ready_webrtc_channel_can_create_or_replace_a_participant_and_reset_retry_state(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "ready_webrtc_channel_can_create_or_replace_a_participant_and_reset_retry_"
    "state",
    "[nat_refresh] [contract]") {
  nat_refresh_test_ready_webrtc_channel_can_create_or_replace_a_participant_and_reset_retry_state();
}
extern "C" void
nat_refresh_test_host_without_listener_rejects_a_ready_channel_and_frees_its_owned_transport(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "host_without_listener_rejects_a_ready_channel_and_frees_its_owned_"
    "transport",
    "[nat_refresh] [contract]") {
  nat_refresh_test_host_without_listener_rejects_a_ready_channel_and_frees_its_owned_transport();
}
extern "C" void
nat_refresh_test_malformed_signaling_is_not_forwarded_and_valid_packets_preserve_the_peer_manager_target(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "malformed_signaling_is_not_forwarded_and_valid_packets_preserve_the_peer_"
    "manager_target",
    "[nat_refresh] [contract]") {
  nat_refresh_test_malformed_signaling_is_not_forwarded_and_valid_packets_preserve_the_peer_manager_target();
}
extern "C" void
nat_refresh_test_peer_manager_creation_failure_releases_stun_and_turn_arrays_before_retry(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "peer_manager_creation_failure_releases_stun_and_turn_arrays_before_retry",
    "[nat_refresh] [contract]") {
  nat_refresh_test_peer_manager_creation_failure_releases_stun_and_turn_arrays_before_retry();
}
extern "C" void
nat_refresh_test_webrtc_handoff_releases_old_host_and_peer_and_propagates_reinitialization_failure(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "webrtc_handoff_releases_old_host_and_peer_and_propagates_reinitialization_"
    "failure",
    "[nat_refresh] [contract]") {
  nat_refresh_test_webrtc_handoff_releases_old_host_and_peer_and_propagates_reinitialization_failure();
}
extern "C" void
nat_refresh_test_signaling_send_failures_are_reported_and_successful_messages_preserve_identity_and_payload(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "nat_refresh/"
    "signaling_send_failures_are_reported_and_successful_messages_preserve_"
    "identity_and_payload",
    "[nat_refresh] [contract]") {
  nat_refresh_test_signaling_send_failures_are_reported_and_successful_messages_preserve_identity_and_payload();
}
