#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    session_process_test_state_dispatch_keepalive_and_migration,
    "discovery_session_process/state_dispatch_keepalive_and_migration",
    "[discovery_session_process] [contract]")
ASCIICHAT_C_TEST(session_process_test_tcp_establishment_and_negotiation,
                 "discovery_session_process/tcp_establishment_and_negotiation",
                 "[discovery_session_process] [contract]")
ASCIICHAT_C_TEST(
    session_process_test_authoritative_designation_is_idempotent_and_session_scoped,
    "discovery_session_process/"
    "authoritative_designation_is_idempotent_and_session_scoped",
    "[discovery_session_process] [contract]")
ASCIICHAT_C_TEST(
    session_process_test_host_fanout_authority_isolation_and_reconnect,
    "discovery_session_process/host_fanout_authority_isolation_and_reconnect",
    "[discovery_session_process] [contract]")
