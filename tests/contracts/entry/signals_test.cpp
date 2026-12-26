#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void entry_signals_test_setup(void);
extern "C" void entry_signals_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { entry_signals_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        entry_signals_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      entry_signals_test_teardown();
    }
  }
};
} // namespace

extern "C" void
signals_test_signal_exit_sets_the_global_flag_before_notifying_the_mode_owner(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "entry_signals/"
    "signal_exit_sets_the_global_flag_before_notifying_the_mode_owner",
    "[entry_signals] [contract]") {
  signals_test_signal_exit_sets_the_global_flag_before_notifying_the_mode_owner();
}
extern "C" void
signals_test_console_close_and_break_follow_help_dismissal_then_shutdown_then_forced_exit(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "entry_signals/"
    "console_close_and_break_follow_help_dismissal_then_shutdown_then_forced_"
    "exit",
    "[entry_signals] [contract]") {
  signals_test_console_close_and_break_follow_help_dismissal_then_shutdown_then_forced_exit();
}
#ifndef _WIN32
extern "C" void
signals_test_posix_interrupt_dismisses_help_and_termination_interrupts_the_owner(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "entry_signals/"
    "posix_interrupt_dismisses_help_and_termination_interrupts_the_owner",
    "[entry_signals] [contract]") {
  signals_test_posix_interrupt_dismisses_help_and_termination_interrupts_the_owner();
}
#endif

extern "C" void
signals_test_mode_lookup_rejects_out_of_range_values_and_log_paths_keep_mode_names(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "entry_signals/"
    "mode_lookup_rejects_out_of_range_values_and_log_paths_keep_mode_names",
    "[entry_signals] [contract]") {
  signals_test_mode_lookup_rejects_out_of_range_values_and_log_paths_keep_mode_names();
}
