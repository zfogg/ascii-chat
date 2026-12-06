#define ASCIICHAT_C_SETUP errno_errno_test_setup
#define ASCIICHAT_C_TEARDOWN errno_errno_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(errno_test_diagnostic_verbosity_contract,
                 "errno_stack/diagnostic_verbosity_contract",
                 "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_network_recovery_contract,
                 "errno_stack/network_recovery_contract",
                 "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_peek_contract, "errno_stack/peek_contract",
                 "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_stack_contract, "errno_stack/stack_contract",
                 "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_selectable_errno_contract,
                 "errno_stack/selectable_errno_contract",
                 "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_scopes_and_history,
                 "errno_stack/scopes_and_history", "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_capacity_contract, "errno_stack/capacity_contract",
                 "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_formatted_error_contract,
                 "errno_stack/formatted_error_contract",
                 "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_cross_thread_contract,
                 "errno_stack/cross_thread_contract",
                 "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_cross_thread_history_timing,
                 "errno_stack/cross_thread_history_timing",
                 "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_concurrency_contract,
                 "errno_stack/concurrency_contract", "[errno_stack] [contract]")
ASCIICHAT_C_TEST(errno_test_scheduler_shutdown_and_first_exit_code,
                 "errno_stack/scheduler_shutdown_and_first_exit_code",
                 "[errno_stack] [contract]")
