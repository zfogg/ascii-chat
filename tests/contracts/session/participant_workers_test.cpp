#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void session_participant_workers_test_setup(void);
extern "C" void session_participant_workers_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { session_participant_workers_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        session_participant_workers_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      session_participant_workers_test_teardown();
    }
  }
};
} // namespace

extern "C" void
participant_workers_test_capture_source_selection_preserves_urls_files_stdin_and_webcam_index(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/"
    "capture_source_selection_preserves_urls_files_stdin_and_webcam_index",
    "[participant_workers] [contract]") {
  participant_workers_test_capture_source_selection_preserves_urls_files_stdin_and_webcam_index();
}
extern "C" void
participant_workers_test_failed_start_is_retryable_and_failed_join_retains_the_live_workers_capture(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/"
    "failed_start_is_retryable_and_failed_join_retains_the_live_workers_"
    "capture",
    "[participant_workers] [contract]") {
  participant_workers_test_failed_start_is_retryable_and_failed_join_retains_the_live_workers_capture();
}
extern "C" void
participant_workers_test_disabled_or_transitioning_media_cannot_start_or_replace_transport(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/"
    "disabled_or_transitioning_media_cannot_start_or_replace_transport",
    "[participant_workers] [contract]") {
  participant_workers_test_disabled_or_transitioning_media_cannot_start_or_replace_transport();
}
extern "C" void
participant_workers_test_borrowed_transport_cannot_silently_change_ownership(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/borrowed_transport_cannot_silently_change_ownership",
    "[participant_workers] [contract]") {
  participant_workers_test_borrowed_transport_cannot_silently_change_ownership();
}
extern "C" void
participant_workers_test_video_worker_retries_missing_frames_and_keeps_capture_on_failed_delivery(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/"
    "video_worker_retries_missing_frames_and_keeps_capture_on_failed_delivery",
    "[participant_workers] [contract]") {
  participant_workers_test_video_worker_retries_missing_frames_and_keeps_capture_on_failed_delivery();
}
extern "C" void
participant_workers_test_audio_worker_accumulates_partial_stereo_reads_before_sending_one_frame(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/"
    "audio_worker_accumulates_partial_stereo_reads_before_sending_one_frame",
    "[participant_workers] [contract]") {
  participant_workers_test_audio_worker_accumulates_partial_stereo_reads_before_sending_one_frame();
}
extern "C" void
participant_workers_test_audio_worker_downmixes_stereo_capture_for_an_existing_mono_encoder(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/"
    "audio_worker_downmixes_stereo_capture_for_an_existing_mono_encoder",
    "[participant_workers] [contract]") {
  participant_workers_test_audio_worker_downmixes_stereo_capture_for_an_existing_mono_encoder();
}
extern "C" void
participant_workers_test_rejected_settings_notify_the_caller_but_invalid_payloads_preserve_committed_values(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/"
    "rejected_settings_notify_the_caller_but_invalid_payloads_preserve_"
    "committed_values",
    "[participant_workers] [contract]") {
  participant_workers_test_rejected_settings_notify_the_caller_but_invalid_payloads_preserve_committed_values();
}
extern "C" void
participant_workers_test_failed_audio_join_retains_encoder_and_rejects_restart_until_the_worker_is_joined(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/"
    "failed_audio_join_retains_encoder_and_rejects_restart_until_the_worker_is_"
    "joined",
    "[participant_workers] [contract]") {
  participant_workers_test_failed_audio_join_retains_encoder_and_rejects_restart_until_the_worker_is_joined();
}
extern "C" void
participant_workers_test_constructor_owns_identity_strings_and_rejects_an_out_of_range_endpoint_before_connecting(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "participant_workers/"
    "constructor_owns_identity_strings_and_rejects_an_out_of_range_endpoint_"
    "before_connecting",
    "[participant_workers] [contract]") {
  participant_workers_test_constructor_owns_identity_strings_and_rejects_an_out_of_range_endpoint_before_connecting();
}
