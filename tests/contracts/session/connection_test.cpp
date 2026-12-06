#define ASCIICHAT_C_SETUP session_connection_test_setup
#define ASCIICHAT_C_TEARDOWN session_connection_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(connection_test_protocol_dispatch_and_packets,
                 "session_connections/protocol_dispatch_and_packets",
                 "[session_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_webrtc_interrupt_cancels_pending_io,
                 "session_connections/webrtc_interrupt_cancels_pending_io",
                 "[session_connections] [contract]")
ASCIICHAT_C_TEST(
    connection_test_disconnected_peer_preserves_receive_cause_without_queuing_rejection,
    "session_connections/"
    "disconnected_peer_preserves_receive_cause_without_queuing_rejection",
    "[session_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_retains_owners_until_workers_join,
                 "session_connections/retains_owners_until_workers_join",
                 "[session_connections] [contract]")
