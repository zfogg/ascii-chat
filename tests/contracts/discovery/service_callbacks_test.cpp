#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void discovery_service_callbacks_test_setup(void);
extern "C" void discovery_service_callbacks_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { discovery_service_callbacks_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        discovery_service_callbacks_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      discovery_service_callbacks_test_teardown();
    }
  }
};
} // namespace

extern "C" void
service_callbacks_test_initialization_failures_clear_ownership_and_allow_idempotent_shutdown(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "initialization_failures_clear_ownership_and_allow_idempotent_shutdown",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_initialization_failures_clear_ownership_and_allow_idempotent_shutdown();
}
extern "C" void
service_callbacks_test_database_and_rate_factory_failures_do_not_publish_partial_services(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "database_and_rate_factory_failures_do_not_publish_partial_services",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_database_and_rate_factory_failures_do_not_publish_partial_services();
}
extern "C" void
service_callbacks_test_worker_pool_failure_cleans_database_and_rate_limiter(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "discovery_service_callbacks/"
                 "worker_pool_failure_cleans_database_and_rate_limiter",
                 "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_worker_pool_failure_cleans_database_and_rate_limiter();
}
extern "C" void
service_callbacks_test_session_create_lookup_join_and_leave_commit_matching_connection_membership(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "session_create_lookup_join_and_leave_commit_matching_connection_"
    "membership",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_session_create_lookup_join_and_leave_commit_matching_connection_membership();
}
extern "C" void
service_callbacks_test_invalid_creation_and_address_claims_do_not_publish_a_session(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "discovery_service_callbacks/"
                 "invalid_creation_and_address_claims_do_not_publish_a_session",
                 "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_invalid_creation_and_address_claims_do_not_publish_a_session();
}
extern "C" void
service_callbacks_test_rate_limit_rejection_and_backend_failure_clear_pending_creation_proofs(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "rate_limit_rejection_and_backend_failure_clear_pending_creation_proofs",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_rate_limit_rejection_and_backend_failure_clear_pending_creation_proofs();
}
extern "C" void
service_callbacks_test_unknown_session_join_returns_a_rejection_without_membership_mutation(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "unknown_session_join_returns_a_rejection_without_membership_mutation",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_unknown_session_join_returns_a_rejection_without_membership_mutation();
}
extern "C" void
service_callbacks_test_connection_open_installs_identity_and_closing_releases_membership(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "connection_open_installs_identity_and_closing_releases_membership",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_connection_open_installs_identity_and_closing_releases_membership();
}
extern "C" void
service_callbacks_test_partial_creation_allows_keepalive_but_blocks_lookup_and_counts_wire_bytes(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "partial_creation_allows_keepalive_but_blocks_lookup_and_counts_wire_bytes",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_partial_creation_allows_keepalive_but_blocks_lookup_and_counts_wire_bytes();
}
extern "C" void
service_callbacks_test_sent_byte_statistics_include_the_serialized_packet_header(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "discovery_service_callbacks/"
                 "sent_byte_statistics_include_the_serialized_packet_header",
                 "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_sent_byte_statistics_include_the_serialized_packet_header();
}
extern "C" void
service_callbacks_test_startup_options_trim_and_bound_servers_and_install_identity_after_initialization(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "startup_options_trim_and_bound_servers_and_install_identity_after_"
    "initialization",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_startup_options_trim_and_bound_servers_and_install_identity_after_initialization();
}
extern "C" void
service_callbacks_test_startup_rejects_bad_port_or_identity_and_honors_cancellation_before_and_after_init(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "startup_rejects_bad_port_or_identity_and_honors_cancellation_before_and_"
    "after_init",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_startup_rejects_bad_port_or_identity_and_honors_cancellation_before_and_after_init();
}
extern "C" void
service_callbacks_test_startup_discards_overlong_ice_urls_and_credentials_instead_of_truncating_them(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "startup_discards_overlong_ice_urls_and_credentials_instead_of_truncating_"
    "them",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_startup_discards_overlong_ice_urls_and_credentials_instead_of_truncating_them();
}
extern "C" void
service_callbacks_test_entry_point_wires_lifecycle_callbacks_and_restores_interrupt_handler(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "entry_point_wires_lifecycle_callbacks_and_restores_interrupt_handler",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_entry_point_wires_lifecycle_callbacks_and_restores_interrupt_handler();
}
extern "C" void
service_callbacks_test_database_statistics_report_rows_totals_and_unavailability(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "discovery_service_callbacks/"
                 "database_statistics_report_rows_totals_and_unavailability",
                 "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_database_statistics_report_rows_totals_and_unavailability();
}
extern "C" void
service_callbacks_test_periodic_cleanup_expires_inactive_sessions_after_the_complete_poll_interval(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "periodic_cleanup_expires_inactive_sessions_after_the_complete_poll_"
    "interval",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_periodic_cleanup_expires_inactive_sessions_after_the_complete_poll_interval();
}
extern "C" void
service_callbacks_test_rate_cleanup_failure_does_not_prevent_expiring_inactive_sessions(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "rate_cleanup_failure_does_not_prevent_expiring_inactive_sessions",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_rate_cleanup_failure_does_not_prevent_expiring_inactive_sessions();
}
extern "C" void
service_callbacks_test_host_loss_requires_matching_transport_membership_before_mutating_handoff_state(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "host_loss_requires_matching_transport_membership_before_mutating_handoff_"
    "state",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_host_loss_requires_matching_transport_membership_before_mutating_handoff_state();
}
extern "C" void
service_callbacks_test_malformed_handoff_and_signaling_requests_reply_without_changing_membership(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_service_callbacks/"
    "malformed_handoff_and_signaling_requests_reply_without_changing_"
    "membership",
    "[discovery_service_callbacks] [contract]") {
  service_callbacks_test_malformed_handoff_and_signaling_requests_reply_without_changing_membership();
}
