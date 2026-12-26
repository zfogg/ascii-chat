#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void errno_errno_test_setup(void);
extern "C" void errno_errno_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { errno_errno_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        errno_errno_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      errno_errno_test_teardown();
    }
  }
};
} // namespace

extern "C" void errno_test_diagnostic_verbosity_contract(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/diagnostic_verbosity_contract",
                 "[errno_stack] [contract]") {
  errno_test_diagnostic_verbosity_contract();
}
extern "C" void errno_test_network_recovery_contract(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/network_recovery_contract",
                 "[errno_stack] [contract]") {
  errno_test_network_recovery_contract();
}
extern "C" void errno_test_peek_contract(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/peek_contract",
                 "[errno_stack] [contract]") {
  errno_test_peek_contract();
}
extern "C" void errno_test_stack_contract(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/stack_contract",
                 "[errno_stack] [contract]") {
  errno_test_stack_contract();
}
extern "C" void errno_test_selectable_errno_contract(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/selectable_errno_contract",
                 "[errno_stack] [contract]") {
  errno_test_selectable_errno_contract();
}
extern "C" void errno_test_scopes_and_history(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/scopes_and_history",
                 "[errno_stack] [contract]") {
  errno_test_scopes_and_history();
}
extern "C" void errno_test_capacity_contract(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/capacity_contract",
                 "[errno_stack] [contract]") {
  errno_test_capacity_contract();
}
extern "C" void errno_test_formatted_error_contract(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/formatted_error_contract",
                 "[errno_stack] [contract]") {
  errno_test_formatted_error_contract();
}
extern "C" void errno_test_cross_thread_contract(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/cross_thread_contract",
                 "[errno_stack] [contract]") {
  errno_test_cross_thread_contract();
}
extern "C" void errno_test_cross_thread_history_timing(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/cross_thread_history_timing",
                 "[errno_stack] [contract]") {
  errno_test_cross_thread_history_timing();
}
extern "C" void errno_test_concurrency_contract(void);
TEST_CASE_METHOD(ContractFixture, "errno_stack/concurrency_contract",
                 "[errno_stack] [contract]") {
  errno_test_concurrency_contract();
}
extern "C" void errno_test_scheduler_shutdown_and_first_exit_code(void);
TEST_CASE_METHOD(ContractFixture,
                 "errno_stack/scheduler_shutdown_and_first_exit_code",
                 "[errno_stack] [contract]") {
  errno_test_scheduler_shutdown_and_first_exit_code();
}
