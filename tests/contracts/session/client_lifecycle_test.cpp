#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void session_client_lifecycle_test_setup(void);
extern "C" void session_client_lifecycle_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { session_client_lifecycle_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        session_client_lifecycle_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      session_client_lifecycle_test_teardown();
    }
  }
};
} // namespace

extern "C" void
client_lifecycle_test_optional_keepawake_failure_preserves_prior_errors_without_notification(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_lifecycle/"
    "optional_keepawake_failure_preserves_prior_errors_without_notification",
    "[client_lifecycle] [contract]") {
  client_lifecycle_test_optional_keepawake_failure_preserves_prior_errors_without_notification();
}
extern "C" void
client_lifecycle_test_successful_keepawake_restores_error_cause_scope(void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_lifecycle/successful_keepawake_restores_error_cause_scope",
    "[client_lifecycle] [contract]") {
  client_lifecycle_test_successful_keepawake_restores_error_cause_scope();
}
extern "C" void
client_lifecycle_test_mirror_webcam_selection_validates_devices_but_explicit_sources_bypass_enumeration(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_lifecycle/"
    "mirror_webcam_selection_validates_devices_but_explicit_sources_bypass_"
    "enumeration",
    "[client_lifecycle] [contract]") {
  client_lifecycle_test_mirror_webcam_selection_validates_devices_but_explicit_sources_bypass_enumeration();
}
extern "C" void
client_lifecycle_test_absent_required_run_and_conflicting_keepawake_fail_before_creating_display(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_lifecycle/"
    "absent_required_run_and_conflicting_keepawake_fail_before_creating_"
    "display",
    "[client_lifecycle] [contract]") {
  client_lifecycle_test_absent_required_run_and_conflicting_keepawake_fail_before_creating_display();
}
extern "C" void
client_lifecycle_test_exit_adapters_combine_global_and_per_session_cancellation(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "client_lifecycle/"
                 "exit_adapters_combine_global_and_per_session_cancellation",
                 "[client_lifecycle] [contract]") {
  client_lifecycle_test_exit_adapters_combine_global_and_per_session_cancellation();
}
extern "C" void
client_lifecycle_test_stdin_render_constraints_reject_width_and_reader_failure_before_allocating_capture(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_lifecycle/"
    "stdin_render_constraints_reject_width_and_reader_failure_before_"
    "allocating_capture",
    "[client_lifecycle] [contract]") {
  client_lifecycle_test_stdin_render_constraints_reject_width_and_reader_failure_before_allocating_capture();
}
extern "C" void
client_lifecycle_test_capture_factory_failure_propagates_for_network_capture_without_creating_local_devices(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_lifecycle/"
    "capture_factory_failure_propagates_for_network_capture_without_creating_"
    "local_devices",
    "[client_lifecycle] [contract]") {
  client_lifecycle_test_capture_factory_failure_propagates_for_network_capture_without_creating_local_devices();
}
extern "C" void
client_lifecycle_test_mirror_audio_start_failure_retains_context_and_retries_only_after_options_change(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_lifecycle/"
    "mirror_audio_start_failure_retains_context_and_retries_only_after_options_"
    "change",
    "[client_lifecycle] [contract]") {
  client_lifecycle_test_mirror_audio_start_failure_retains_context_and_retries_only_after_options_change();
}
extern "C" void
client_lifecycle_test_mirror_audio_init_failure_has_no_context_and_file_audio_selection_preserves_source_ownership(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_lifecycle/"
    "mirror_audio_init_failure_has_no_context_and_file_audio_selection_"
    "preserves_source_ownership",
    "[client_lifecycle] [contract]") {
  client_lifecycle_test_mirror_audio_init_failure_has_no_context_and_file_audio_selection_preserves_source_ownership();
}
extern "C" void
client_lifecycle_test_default_retry_policy_obeys_limits_and_success_and_uses_bounded_rejection_backoff(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_lifecycle/"
    "default_retry_policy_obeys_limits_and_success_and_uses_bounded_rejection_"
    "backoff",
    "[client_lifecycle] [contract]") {
  client_lifecycle_test_default_retry_policy_obeys_limits_and_success_and_uses_bounded_rejection_backoff();
}

extern "C" void client_lifecycle_test_mirror_audio_follows_live_captions(void);
TEST_CASE_METHOD(ContractFixture,
                 "client_lifecycle/mirror_audio_follows_live_captions",
                 "[client_lifecycle] [contract]") {
  client_lifecycle_test_mirror_audio_follows_live_captions();
}
