#define ASCIICHAT_C_TEARDOWN                                                   \
  media_capture_transactions_test_transaction_teardown
#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void media_capture_transactions_test_transaction_setup(void);
extern "C" void media_capture_transactions_test_transaction_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { media_capture_transactions_test_transaction_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        media_capture_transactions_test_transaction_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      media_capture_transactions_test_transaction_teardown();
    }
  }
};
} // namespace

extern "C" void
capture_transactions_test_automatic_configuration_selects_each_source_kind_and_preserves_explicit_paths(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "automatic_configuration_selects_each_source_kind_and_preserves_explicit_"
    "paths",
    "[capture_transactions] [contract]") {
  capture_transactions_test_automatic_configuration_selects_each_source_kind_and_preserves_explicit_paths();
}
extern "C" void
capture_transactions_test_source_and_video_start_failures_release_partial_context_and_preserve_error_cause(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "source_and_video_start_failures_release_partial_context_and_preserve_"
    "error_cause",
    "[capture_transactions] [contract]") {
  capture_transactions_test_source_and_video_start_failures_release_partial_context_and_preserve_error_cause();
}
extern "C" void
capture_transactions_test_join_failure_defers_commit_without_releasing_either_source(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "capture_transactions/"
                 "join_failure_defers_commit_without_releasing_either_source",
                 "[capture_transactions] [contract]") {
  capture_transactions_test_join_failure_defers_commit_without_releasing_either_source();
}
extern "C" void
capture_transactions_test_audio_stop_failure_discards_candidate_and_retains_presented_source(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "audio_stop_failure_discards_candidate_and_retains_presented_source",
    "[capture_transactions] [contract]") {
  capture_transactions_test_audio_stop_failure_discards_candidate_and_retains_presented_source();
}
extern "C" void
capture_transactions_test_replacement_audio_start_failure_restores_previous_audio_and_video(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "replacement_audio_start_failure_restores_previous_audio_and_video",
    "[capture_transactions] [contract]") {
  capture_transactions_test_replacement_audio_start_failure_restores_previous_audio_and_video();
}
extern "C" void
capture_transactions_test_failed_stop_of_replacement_audio_retains_the_borrowed_candidate_until_teardown(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "failed_stop_of_replacement_audio_retains_the_borrowed_candidate_until_"
    "teardown",
    "[capture_transactions] [contract]") {
  capture_transactions_test_failed_stop_of_replacement_audio_retains_the_borrowed_candidate_until_teardown();
}
extern "C" void
capture_transactions_test_hiding_file_media_uses_a_synthetic_camera_and_restores_playback(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "hiding_file_media_uses_a_synthetic_camera_and_restores_playback",
    "[capture_transactions] [contract]") {
  capture_transactions_test_hiding_file_media_uses_a_synthetic_camera_and_restores_playback();
}
extern "C" void
capture_transactions_test_missing_camera_keeps_animations_available_and_restores_file_playback(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "missing_camera_keeps_animations_available_and_restores_file_playback",
    "[capture_transactions] [contract]") {
  capture_transactions_test_missing_camera_keeps_animations_available_and_restores_file_playback();
}
extern "C" void
capture_transactions_test_file_audio_selection_and_bounded_reads_use_the_selected_source(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "file_audio_selection_and_bounded_reads_use_the_selected_source",
    "[capture_transactions] [contract]") {
  capture_transactions_test_file_audio_selection_and_bounded_reads_use_the_selected_source();
}
extern "C" void
capture_transactions_test_partial_lock_and_tracker_failures_release_resources_and_allow_fresh_initialization(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "partial_lock_and_tracker_failures_release_resources_and_allow_fresh_"
    "initialization",
    "[capture_transactions] [contract]") {
  capture_transactions_test_partial_lock_and_tracker_failures_release_resources_and_allow_fresh_initialization();
}
extern "C" void
capture_transactions_test_initial_seek_is_best_effort_and_success_resets_frame_timing(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "capture_transactions/"
                 "initial_seek_is_best_effort_and_success_resets_frame_timing",
                 "[capture_transactions] [contract]") {
  capture_transactions_test_initial_seek_is_best_effort_and_success_resets_frame_timing();
}
extern "C" void
capture_transactions_test_failed_loader_start_leaves_current_media_usable_and_later_open_can_retry(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "failed_loader_start_leaves_current_media_usable_and_later_open_can_retry",
    "[capture_transactions] [contract]") {
  capture_transactions_test_failed_loader_start_leaves_current_media_usable_and_later_open_can_retry();
}
extern "C" void
capture_transactions_test_failed_loader_join_retains_capture_for_a_later_cleanup_attempt(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "capture_transactions/"
    "failed_loader_join_retains_capture_for_a_later_cleanup_attempt",
    "[capture_transactions] [contract]") {
  capture_transactions_test_failed_loader_join_retains_capture_for_a_later_cleanup_attempt();
}
