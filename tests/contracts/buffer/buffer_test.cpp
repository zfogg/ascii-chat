#define ASCIICHAT_C_SETUP buffer_buffer_test_setup
#define ASCIICHAT_C_TEARDOWN buffer_buffer_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(buffer_test_allocation_contracts,
                 "buffer_ownership/allocation_contracts",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_workspace_contracts,
                 "buffer_ownership/workspace_contracts",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_queue_contracts,
                 "buffer_ownership/queue_contracts",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_concurrent_contracts,
                 "buffer_ownership/concurrent_contracts",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_concurrent_queue_contracts,
                 "buffer_ownership/concurrent_queue_contracts",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_concurrent_references,
                 "buffer_ownership/concurrent_references",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_process_budget_contracts,
                 "buffer_ownership/process_budget_contracts",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_media_contracts,
                 "buffer_ownership/media_contracts",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_client_admission_respects_process_budget,
                 "buffer_ownership/client_admission_respects_process_budget",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_websocket_control_reserve_contract,
                 "buffer_ownership/websocket_control_reserve_contract",
                 "[buffer_ownership] [contract]")
ASCIICHAT_C_TEST(buffer_test_concurrent_cold_start,
                 "buffer_ownership/concurrent_cold_start",
                 "[buffer_ownership] [contract]")
