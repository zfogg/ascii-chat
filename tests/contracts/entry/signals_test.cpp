#define ASCIICHAT_C_SETUP entry_signals_test_setup
#define ASCIICHAT_C_TEARDOWN entry_signals_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    signals_test_signal_exit_sets_the_global_flag_before_notifying_the_mode_owner,
    "entry_signals/"
    "signal_exit_sets_the_global_flag_before_notifying_the_mode_owner",
    "[entry_signals] [contract]")
ASCIICHAT_C_TEST(
    signals_test_console_close_and_break_follow_help_dismissal_then_shutdown_then_forced_exit,
    "entry_signals/"
    "console_close_and_break_follow_help_dismissal_then_shutdown_then_forced_"
    "exit",
    "[entry_signals] [contract]")
#ifndef _WIN32
ASCIICHAT_C_TEST(
    signals_test_posix_interrupt_dismisses_help_and_termination_interrupts_the_owner,
    "entry_signals/"
    "posix_interrupt_dismisses_help_and_termination_interrupts_the_owner",
    "[entry_signals] [contract]")
#endif

ASCIICHAT_C_TEST(
    signals_test_mode_lookup_rejects_out_of_range_values_and_log_paths_keep_mode_names,
    "entry_signals/"
    "mode_lookup_rejects_out_of_range_values_and_log_paths_keep_mode_names",
    "[entry_signals] [contract]")
