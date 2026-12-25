#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void network_server_main_test_contract_setup(void);
extern "C" void network_server_main_test_contract_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { network_server_main_test_contract_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        network_server_main_test_contract_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      network_server_main_test_contract_teardown();
    }
  }
};
} // namespace

extern "C" void
server_main_test_sdp_relay_preserves_ids_type_and_exact_nonterminated_payload(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "server_main_contract/"
                 "sdp_relay_preserves_ids_type_and_exact_nonterminated_payload",
                 "[server_main_contract] [contract]") {
  server_main_test_sdp_relay_preserves_ids_type_and_exact_nonterminated_payload();
}
extern "C" void
server_main_test_ice_relay_encodes_two_strings_and_bounds_combined_payload(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "server_main_contract/"
                 "ice_relay_encodes_two_strings_and_bounds_combined_payload",
                 "[server_main_contract] [contract]") {
  server_main_test_ice_relay_encodes_two_strings_and_bounds_combined_payload();
}
extern "C" void
server_main_test_identity_selection_skips_invalid_entries_and_commits_the_complete_loaded_set(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "identity_selection_skips_invalid_entries_and_commits_the_complete_loaded_"
    "set",
    "[server_main_contract] [contract]") {
  server_main_test_identity_selection_skips_invalid_entries_and_commits_the_complete_loaded_set();
}
extern "C" void
server_main_test_identity_failures_leave_encryption_disabled_and_report_key_errors(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "identity_failures_leave_encryption_disabled_and_report_key_errors",
    "[server_main_contract] [contract]") {
  server_main_test_identity_failures_leave_encryption_disabled_and_report_key_errors();
}
extern "C" void
server_main_test_legacy_single_identity_and_whitelist_failures_are_distinct_from_simple_mode(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "legacy_single_identity_and_whitelist_failures_are_distinct_from_simple_"
    "mode",
    "[server_main_contract] [contract]") {
  server_main_test_legacy_single_identity_and_whitelist_failures_are_distinct_from_simple_mode();
}
extern "C" void
server_main_test_discovery_request_preserves_security_policy_and_falls_back_when_mapping_expires(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "discovery_request_preserves_security_policy_and_falls_back_when_mapping_"
    "expires",
    "[server_main_contract] [contract]") {
  server_main_test_discovery_request_preserves_security_policy_and_falls_back_when_mapping_expires();
}
extern "C" void
server_main_test_turn_server_list_requires_credentials_trims_entries_and_bounds_capacity(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "turn_server_list_requires_credentials_trims_entries_and_bounds_capacity",
    "[server_main_contract] [contract]") {
  server_main_test_turn_server_list_requires_credentials_trims_entries_and_bounds_capacity();
}
extern "C" void
server_main_test_resource_initializers_propagate_failure_and_shutdown_supersedes_startup_errors(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "resource_initializers_propagate_failure_and_shutdown_supersedes_startup_"
    "errors",
    "[server_main_contract] [contract]") {
  server_main_test_resource_initializers_propagate_failure_and_shutdown_supersedes_startup_errors();
}
extern "C" void
server_main_test_discovery_keepalive_replies_only_while_transport_is_available(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "discovery_keepalive_replies_only_while_transport_is_available",
    "[server_main_contract] [contract]") {
  server_main_test_discovery_keepalive_replies_only_while_transport_is_available();
}
extern "C" void
server_main_test_per_connection_statistics_include_only_ready_clients_and_preserve_dimensions(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "per_connection_statistics_include_only_ready_clients_and_preserve_"
    "dimensions",
    "[server_main_contract] [contract]") {
  server_main_test_per_connection_statistics_include_only_ready_clients_and_preserve_dimensions();
}
extern "C" void
server_main_test_incoming_signaling_requires_a_peer_manager_and_complete_payload_before_forwarding(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "incoming_signaling_requires_a_peer_manager_and_complete_payload_before_"
    "forwarding",
    "[server_main_contract] [contract]") {
  server_main_test_incoming_signaling_requires_a_peer_manager_and_complete_payload_before_forwarding();
}
extern "C" void
server_main_test_ready_channels_transfer_ownership_only_after_authenticated_adoption(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "ready_channels_transfer_ownership_only_after_authenticated_adoption",
    "[server_main_contract] [contract]") {
  server_main_test_ready_channels_transfer_ownership_only_after_authenticated_adoption();
}
extern "C" void
server_main_test_lan_advertisements_preserve_session_identity_port_and_encryption_policy(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "lan_advertisements_preserve_session_identity_port_and_encryption_policy",
    "[server_main_contract] [contract]") {
  server_main_test_lan_advertisements_preserve_session_identity_port_and_encryption_policy();
}
extern "C" void
server_main_test_public_disclosure_requires_confirmation_and_authenticated_discovery_stays_private(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "server_main_contract/"
    "public_disclosure_requires_confirmation_and_authenticated_discovery_stays_"
    "private",
    "[server_main_contract] [contract]") {
  server_main_test_public_disclosure_requires_confirmation_and_authenticated_discovery_stays_private();
}
