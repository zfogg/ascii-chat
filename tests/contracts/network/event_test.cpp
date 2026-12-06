#define ASCIICHAT_C_SETUP network_event_test_setup
#define ASCIICHAT_C_TEARDOWN network_event_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(event_test_accepted_start_failure,
                 "network_events/accepted_start_failure",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_decoder_fragmentation_and_reuse,
                 "network_events/decoder_fragmentation_and_reuse",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_echo, "network_events/echo",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_deadline, "network_events/deadline",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_cancel_echo, "network_events/cancel_echo",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_push, "network_events/push",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_zerocopy_push, "network_events/zerocopy_push",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_cancel_zerocopy, "network_events/cancel_zerocopy",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_expire_push, "network_events/expire_push",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_expire_zerocopy, "network_events/expire_zerocopy",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_drain_push, "network_events/drain_push",
                 "[network_events] [contract]")
ASCIICHAT_C_TEST(event_test_drain_zerocopy, "network_events/drain_zerocopy",
                 "[network_events] [contract]")
