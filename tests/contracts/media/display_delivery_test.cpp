#define ASCIICHAT_C_SETUP media_display_delivery_test_setup
#define ASCIICHAT_C_TEARDOWN media_display_delivery_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    display_delivery_test_piped_frames_are_delimited_and_failed_output_is_latched_once,
    "display_delivery/"
    "piped_frames_are_delimited_and_failed_output_is_latched_once",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_interactive_pipe_preserves_newline_and_latches_broken_output,
    "display_delivery/"
    "interactive_pipe_preserves_newline_and_latches_broken_output",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_tty_frames_use_cursor_prefix_reuse_storage_and_distinguish_retained_submissions,
    "display_delivery/"
    "tty_frames_use_cursor_prefix_reuse_storage_and_distinguish_retained_"
    "submissions",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_ansi_stripping_expands_rep_before_discarding_color_sequences,
    "display_delivery/"
    "ansi_stripping_expands_rep_before_discarding_color_sequences",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_local_audio_playback_uses_the_borrowed_ring_without_network_jitter,
    "display_delivery/"
    "local_audio_playback_uses_the_borrowed_ring_without_network_jitter",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_constructor_rejects_incompatible_unicode_policy_and_cancellation_before_allocating,
    "display_delivery/"
    "constructor_rejects_incompatible_unicode_policy_and_cancellation_before_"
    "allocating",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_raw_delivery_preserves_bytes_and_selects_the_owned_terminal_descriptor,
    "display_delivery/"
    "raw_delivery_preserves_bytes_and_selects_the_owned_terminal_descriptor",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_rain_and_zalgo_effects_are_owned_by_the_display_and_work_for_received_text,
    "display_delivery/"
    "rain_and_zalgo_effects_are_owned_by_the_display_and_work_for_received_"
    "text",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_global_help_cancel_is_consumed_once_and_snapshot_tty_submission_starts_the_clock,
    "display_delivery/"
    "global_help_cancel_is_consumed_once_and_snapshot_tty_submission_starts_"
    "the_clock",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_invalid_conversion_and_recording_inputs_preserve_existing_display_state,
    "display_delivery/"
    "invalid_conversion_and_recording_inputs_preserve_existing_display_state",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_encoder_start_failure_rolls_back_constructor_and_preserves_the_cause,
    "display_delivery/"
    "encoder_start_failure_rolls_back_constructor_and_preserves_the_cause",
    "[display_delivery] [contract]")
ASCIICHAT_C_TEST(
    display_delivery_test_deferred_encoder_selects_media_then_option_then_default_fps_and_remains_retryable,
    "display_delivery/"
    "deferred_encoder_selects_media_then_option_then_default_fps_and_remains_"
    "retryable",
    "[display_delivery] [contract]")
