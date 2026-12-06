#define ASCIICHAT_C_SETUP network_connection_test_setup
#define ASCIICHAT_C_TEARDOWN network_connection_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(connection_test_establishment_controls,
                 "network_connections/establishment_controls",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(
    connection_test_tcp_packet_rejection_is_delivered_before_close,
    "network_connections/tcp_packet_rejection_is_delivered_before_close",
    "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_tcp_echo, "network_connections/tcp_echo",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_tcp_reject, "network_connections/tcp_reject",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_tcp_stall, "network_connections/tcp_stall",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_tcp_failed_join,
                 "network_connections/tcp_failed_join",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_tcp_partial_start,
                 "network_connections/tcp_partial_start",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_tcp_close, "network_connections/tcp_close",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_websocket_echo,
                 "network_connections/websocket_echo",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_websocket_reject,
                 "network_connections/websocket_reject",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_websocket_stall,
                 "network_connections/websocket_stall",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_websocket_failed_join,
                 "network_connections/websocket_failed_join",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_websocket_partial_start,
                 "network_connections/websocket_partial_start",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_websocket_close,
                 "network_connections/websocket_close",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_websocket_concurrent_close,
                 "network_connections/websocket_concurrent_close",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_webrtc_echo, "network_connections/webrtc_echo",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_webrtc_reject,
                 "network_connections/webrtc_reject",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_webrtc_idle_timeout_reports_error,
                 "network_connections/webrtc_idle_timeout_reports_error",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_webrtc_failed_join,
                 "network_connections/webrtc_failed_join",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_webrtc_partial_start,
                 "network_connections/webrtc_partial_start",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_webrtc_close,
                 "network_connections/webrtc_close",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_stalled_upgrade_deadline,
                 "network_connections/stalled_upgrade_deadline",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_cancelled_upgrade,
                 "network_connections/cancelled_upgrade",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_unicode_hostname_tcp_echo,
                 "network_connections/unicode_hostname_tcp_echo",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(connection_test_unicode_hostname_websocket_echo,
                 "network_connections/unicode_hostname_websocket_echo",
                 "[network_connections] [contract]")
ASCIICHAT_C_TEST(
    connection_test_explicit_zero_websocket_ports_are_rejected_before_connection,
    "network_connections/"
    "explicit_zero_websocket_ports_are_rejected_before_connection",
    "[network_connections] [contract]")
