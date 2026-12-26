#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void media_display_delivery_test_setup(void);
extern "C" void media_display_delivery_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { media_display_delivery_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        media_display_delivery_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      media_display_delivery_test_teardown();
    }
  }
};
} // namespace

extern "C" void
display_delivery_test_piped_frames_are_delimited_and_failed_output_is_latched_once(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "display_delivery/"
                 "piped_frames_are_delimited_and_failed_output_is_latched_once",
                 "[display_delivery] [contract]") {
  display_delivery_test_piped_frames_are_delimited_and_failed_output_is_latched_once();
}
extern "C" void
display_delivery_test_interactive_pipe_preserves_newline_and_latches_broken_output(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "display_delivery/"
                 "interactive_pipe_preserves_newline_and_latches_broken_output",
                 "[display_delivery] [contract]") {
  display_delivery_test_interactive_pipe_preserves_newline_and_latches_broken_output();
}
extern "C" void
display_delivery_test_tty_frames_use_cursor_prefix_reuse_storage_and_distinguish_retained_submissions(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "display_delivery/"
    "tty_frames_use_cursor_prefix_reuse_storage_and_distinguish_retained_"
    "submissions",
    "[display_delivery] [contract]") {
  display_delivery_test_tty_frames_use_cursor_prefix_reuse_storage_and_distinguish_retained_submissions();
}
extern "C" void
display_delivery_test_ansi_stripping_expands_rep_before_discarding_color_sequences(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "display_delivery/"
                 "ansi_stripping_expands_rep_before_discarding_color_sequences",
                 "[display_delivery] [contract]") {
  display_delivery_test_ansi_stripping_expands_rep_before_discarding_color_sequences();
}
extern "C" void
display_delivery_test_local_audio_playback_uses_the_borrowed_ring_without_network_jitter(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "display_delivery/"
    "local_audio_playback_uses_the_borrowed_ring_without_network_jitter",
    "[display_delivery] [contract]") {
  display_delivery_test_local_audio_playback_uses_the_borrowed_ring_without_network_jitter();
}
extern "C" void
display_delivery_test_constructor_rejects_incompatible_unicode_policy_and_cancellation_before_allocating(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "display_delivery/"
    "constructor_rejects_incompatible_unicode_policy_and_cancellation_before_"
    "allocating",
    "[display_delivery] [contract]") {
  display_delivery_test_constructor_rejects_incompatible_unicode_policy_and_cancellation_before_allocating();
}
extern "C" void
display_delivery_test_raw_delivery_preserves_bytes_and_selects_the_owned_terminal_descriptor(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "display_delivery/"
    "raw_delivery_preserves_bytes_and_selects_the_owned_terminal_descriptor",
    "[display_delivery] [contract]") {
  display_delivery_test_raw_delivery_preserves_bytes_and_selects_the_owned_terminal_descriptor();
}
extern "C" void
display_delivery_test_rain_and_zalgo_effects_are_owned_by_the_display_and_work_for_received_text(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "display_delivery/"
    "rain_and_zalgo_effects_are_owned_by_the_display_and_work_for_received_"
    "text",
    "[display_delivery] [contract]") {
  display_delivery_test_rain_and_zalgo_effects_are_owned_by_the_display_and_work_for_received_text();
}
extern "C" void
display_delivery_test_global_help_cancel_is_consumed_once_and_snapshot_tty_submission_starts_the_clock(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "display_delivery/"
    "global_help_cancel_is_consumed_once_and_snapshot_tty_submission_starts_"
    "the_clock",
    "[display_delivery] [contract]") {
  display_delivery_test_global_help_cancel_is_consumed_once_and_snapshot_tty_submission_starts_the_clock();
}
extern "C" void
display_delivery_test_invalid_conversion_and_recording_inputs_preserve_existing_display_state(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "display_delivery/"
    "invalid_conversion_and_recording_inputs_preserve_existing_display_state",
    "[display_delivery] [contract]") {
  display_delivery_test_invalid_conversion_and_recording_inputs_preserve_existing_display_state();
}
extern "C" void
display_delivery_test_encoder_start_failure_rolls_back_constructor_and_preserves_the_cause(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "display_delivery/"
    "encoder_start_failure_rolls_back_constructor_and_preserves_the_cause",
    "[display_delivery] [contract]") {
  display_delivery_test_encoder_start_failure_rolls_back_constructor_and_preserves_the_cause();
}
extern "C" void
display_delivery_test_deferred_encoder_selects_media_then_option_then_default_fps_and_remains_retryable(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "display_delivery/"
    "deferred_encoder_selects_media_then_option_then_default_fps_and_remains_"
    "retryable",
    "[display_delivery] [contract]") {
  display_delivery_test_deferred_encoder_selects_media_then_option_then_default_fps_and_remains_retryable();
}
