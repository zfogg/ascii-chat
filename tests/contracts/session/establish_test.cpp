#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void session_establish_test_setup(void);
extern "C" void session_establish_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { session_establish_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        session_establish_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      session_establish_test_teardown();
    }
  }
};
} // namespace

extern "C" void establish_test_retries_password_on_a_fresh_owner(void);
TEST_CASE_METHOD(ContractFixture,
                 "session_establishment/retries_password_on_a_fresh_owner",
                 "[session_establishment] [contract]") {
  establish_test_retries_password_on_a_fresh_owner();
}
extern "C" void establish_test_retains_failed_prepare_for_caller_cleanup(void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_establishment/retains_failed_prepare_for_caller_cleanup",
    "[session_establishment] [contract]") {
  establish_test_retains_failed_prepare_for_caller_cleanup();
}
extern "C" void establish_test_does_not_retry_protocol_failure(void);
TEST_CASE_METHOD(ContractFixture,
                 "session_establishment/does_not_retry_protocol_failure",
                 "[session_establishment] [contract]") {
  establish_test_does_not_retry_protocol_failure();
}
extern "C" void establish_test_falls_back_only_after_quic_open_timeout(void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_establishment/falls_back_only_after_quic_open_timeout",
    "[session_establishment] [contract]") {
  establish_test_falls_back_only_after_quic_open_timeout();
}
extern "C" void establish_test_never_falls_back_after_negotiation_timeout(void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_establishment/never_falls_back_after_negotiation_timeout",
    "[session_establishment] [contract]") {
  establish_test_never_falls_back_after_negotiation_timeout();
}
extern "C" void
establish_test_never_falls_back_after_tls_failure_or_cancellation(void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_establishment/never_falls_back_after_tls_failure_or_cancellation",
    "[session_establishment] [contract]") {
  establish_test_never_falls_back_after_tls_failure_or_cancellation();
}
extern "C" void
establish_test_password_retry_dismisses_only_negotiation_errors(void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_establishment/password_retry_dismisses_only_negotiation_errors",
    "[session_establishment] [contract]") {
  establish_test_password_retry_dismisses_only_negotiation_errors();
}
extern "C" void
establish_test_password_retry_without_recorded_errors_preserves_earlier_error(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_establishment/"
    "password_retry_without_recorded_errors_preserves_earlier_error",
    "[session_establishment] [contract]") {
  establish_test_password_retry_without_recorded_errors_preserves_earlier_error();
}
extern "C" void establish_test_password_retry_preserves_cleanup_errors(void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_establishment/password_retry_preserves_cleanup_errors",
    "[session_establishment] [contract]") {
  establish_test_password_retry_preserves_cleanup_errors();
}
extern "C" void establish_test_prompt_cancellation_has_no_live_owner(void);
TEST_CASE_METHOD(ContractFixture,
                 "session_establishment/prompt_cancellation_has_no_live_owner",
                 "[session_establishment] [contract]") {
  establish_test_prompt_cancellation_has_no_live_owner();
}
extern "C" void establish_test_dial_failure_preserves_cause(void);
TEST_CASE_METHOD(ContractFixture,
                 "session_establishment/dial_failure_preserves_cause",
                 "[session_establishment] [contract]") {
  establish_test_dial_failure_preserves_cause();
}
extern "C" void establish_test_rejects_overwriting_an_existing_owner(void);
TEST_CASE_METHOD(ContractFixture,
                 "session_establishment/rejects_overwriting_an_existing_owner",
                 "[session_establishment] [contract]") {
  establish_test_rejects_overwriting_an_existing_owner();
}
extern "C" void
establish_test_network_attempt_reports_challenge_without_prompting_or_disposing(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_establishment/"
    "network_attempt_reports_challenge_without_prompting_or_disposing",
    "[session_establishment] [contract]") {
  establish_test_network_attempt_reports_challenge_without_prompting_or_disposing();
}
extern "C" void
establish_test_network_attempt_uses_explicit_protocol_and_authentication_policy(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_establishment/"
    "network_attempt_uses_explicit_protocol_and_authentication_policy",
    "[session_establishment] [contract]") {
  establish_test_network_attempt_uses_explicit_protocol_and_authentication_policy();
}
