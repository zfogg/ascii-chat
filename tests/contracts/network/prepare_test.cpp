#define ASCIICHAT_C_SETUP network_prepare_test_setup
#define ASCIICHAT_C_TEARDOWN network_prepare_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(prepare_test_wire_headers_and_crc,
                 "prepare/wire_headers_and_crc", "[prepare] [contract]")
ASCIICHAT_C_TEST(prepare_test_retained_async_owners,
                 "prepare/retained_async_owners", "[prepare] [contract]")
ASCIICHAT_C_TEST(prepare_test_sync_plain, "prepare/sync_plain",
                 "[prepare] [contract]")
ASCIICHAT_C_TEST(prepare_test_sync_encrypted, "prepare/sync_encrypted",
                 "[prepare] [contract]")
ASCIICHAT_C_TEST(prepare_test_async_plain, "prepare/async_plain",
                 "[prepare] [contract]")
ASCIICHAT_C_TEST(prepare_test_async_encrypted, "prepare/async_encrypted",
                 "[prepare] [contract]")
