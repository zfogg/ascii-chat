#define ASCIICHAT_C_SETUP session_establish_test_setup
#define ASCIICHAT_C_TEARDOWN session_establish_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(establish_test_retries_password_on_a_fresh_owner,
                 "session_establishment/retries_password_on_a_fresh_owner",
                 "[session_establishment] [contract]")
ASCIICHAT_C_TEST(
    establish_test_retains_failed_prepare_for_caller_cleanup,
    "session_establishment/retains_failed_prepare_for_caller_cleanup",
    "[session_establishment] [contract]")
ASCIICHAT_C_TEST(establish_test_does_not_retry_protocol_failure,
                 "session_establishment/does_not_retry_protocol_failure",
                 "[session_establishment] [contract]")
ASCIICHAT_C_TEST(
    establish_test_falls_back_only_after_quic_open_timeout,
    "session_establishment/falls_back_only_after_quic_open_timeout",
    "[session_establishment] [contract]")
ASCIICHAT_C_TEST(
    establish_test_never_falls_back_after_negotiation_timeout,
    "session_establishment/never_falls_back_after_negotiation_timeout",
    "[session_establishment] [contract]")
ASCIICHAT_C_TEST(
    establish_test_never_falls_back_after_tls_failure_or_cancellation,
    "session_establishment/never_falls_back_after_tls_failure_or_cancellation",
    "[session_establishment] [contract]")
ASCIICHAT_C_TEST(
    establish_test_password_retry_dismisses_only_negotiation_errors,
    "session_establishment/password_retry_dismisses_only_negotiation_errors",
    "[session_establishment] [contract]")
ASCIICHAT_C_TEST(
    establish_test_password_retry_without_recorded_errors_preserves_earlier_error,
    "session_establishment/"
    "password_retry_without_recorded_errors_preserves_earlier_error",
    "[session_establishment] [contract]")
ASCIICHAT_C_TEST(
    establish_test_password_retry_preserves_cleanup_errors,
    "session_establishment/password_retry_preserves_cleanup_errors",
    "[session_establishment] [contract]")
ASCIICHAT_C_TEST(establish_test_prompt_cancellation_has_no_live_owner,
                 "session_establishment/prompt_cancellation_has_no_live_owner",
                 "[session_establishment] [contract]")
ASCIICHAT_C_TEST(establish_test_dial_failure_preserves_cause,
                 "session_establishment/dial_failure_preserves_cause",
                 "[session_establishment] [contract]")
ASCIICHAT_C_TEST(establish_test_rejects_overwriting_an_existing_owner,
                 "session_establishment/rejects_overwriting_an_existing_owner",
                 "[session_establishment] [contract]")
ASCIICHAT_C_TEST(
    establish_test_network_attempt_reports_challenge_without_prompting_or_disposing,
    "session_establishment/"
    "network_attempt_reports_challenge_without_prompting_or_disposing",
    "[session_establishment] [contract]")
ASCIICHAT_C_TEST(
    establish_test_network_attempt_uses_explicit_protocol_and_authentication_policy,
    "session_establishment/"
    "network_attempt_uses_explicit_protocol_and_authentication_policy",
    "[session_establishment] [contract]")
