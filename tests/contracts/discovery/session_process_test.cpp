#include <catch2/catch_test_macros.hpp>

extern "C" void
session_process_test_state_dispatch_keepalive_and_migration(void);
TEST_CASE("discovery_session_process/state_dispatch_keepalive_and_migration",
          "[discovery_session_process] [contract]") {
  session_process_test_state_dispatch_keepalive_and_migration();
}
extern "C" void session_process_test_tcp_establishment_and_negotiation(void);
TEST_CASE("discovery_session_process/tcp_establishment_and_negotiation",
          "[discovery_session_process] [contract]") {
  session_process_test_tcp_establishment_and_negotiation();
}
extern "C" void
session_process_test_authoritative_designation_is_idempotent_and_session_scoped(
    void);
TEST_CASE("discovery_session_process/"
          "authoritative_designation_is_idempotent_and_session_scoped",
          "[discovery_session_process] [contract]") {
  session_process_test_authoritative_designation_is_idempotent_and_session_scoped();
}
extern "C" void
session_process_test_host_fanout_authority_isolation_and_reconnect(void);
TEST_CASE(
    "discovery_session_process/host_fanout_authority_isolation_and_reconnect",
    "[discovery_session_process] [contract]") {
  session_process_test_host_fanout_authority_isolation_and_reconnect();
}
