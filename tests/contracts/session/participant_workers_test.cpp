#define ASCIICHAT_C_SETUP session_participant_workers_test_setup
#define ASCIICHAT_C_TEARDOWN session_participant_workers_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    participant_workers_test_capture_source_selection_preserves_urls_files_stdin_and_webcam_index,
    "participant_workers/"
    "capture_source_selection_preserves_urls_files_stdin_and_webcam_index",
    "[participant_workers] [contract]")
ASCIICHAT_C_TEST(
    participant_workers_test_failed_start_is_retryable_and_failed_join_retains_the_live_workers_capture,
    "participant_workers/"
    "failed_start_is_retryable_and_failed_join_retains_the_live_workers_"
    "capture",
    "[participant_workers] [contract]")
ASCIICHAT_C_TEST(
    participant_workers_test_disabled_or_transitioning_media_cannot_start_or_replace_transport,
    "participant_workers/"
    "disabled_or_transitioning_media_cannot_start_or_replace_transport",
    "[participant_workers] [contract]")
ASCIICHAT_C_TEST(
    participant_workers_test_borrowed_transport_cannot_silently_change_ownership,
    "participant_workers/borrowed_transport_cannot_silently_change_ownership",
    "[participant_workers] [contract]")
ASCIICHAT_C_TEST(
    participant_workers_test_video_worker_retries_missing_frames_and_keeps_capture_on_failed_delivery,
    "participant_workers/"
    "video_worker_retries_missing_frames_and_keeps_capture_on_failed_delivery",
    "[participant_workers] [contract]")
ASCIICHAT_C_TEST(
    participant_workers_test_audio_worker_accumulates_partial_stereo_reads_before_sending_one_frame,
    "participant_workers/"
    "audio_worker_accumulates_partial_stereo_reads_before_sending_one_frame",
    "[participant_workers] [contract]")
ASCIICHAT_C_TEST(
    participant_workers_test_audio_worker_downmixes_stereo_capture_for_an_existing_mono_encoder,
    "participant_workers/"
    "audio_worker_downmixes_stereo_capture_for_an_existing_mono_encoder",
    "[participant_workers] [contract]")
ASCIICHAT_C_TEST(
    participant_workers_test_rejected_settings_notify_the_caller_but_invalid_payloads_preserve_committed_values,
    "participant_workers/"
    "rejected_settings_notify_the_caller_but_invalid_payloads_preserve_"
    "committed_values",
    "[participant_workers] [contract]")
ASCIICHAT_C_TEST(
    participant_workers_test_failed_audio_join_retains_encoder_and_rejects_restart_until_the_worker_is_joined,
    "participant_workers/"
    "failed_audio_join_retains_encoder_and_rejects_restart_until_the_worker_is_"
    "joined",
    "[participant_workers] [contract]")
ASCIICHAT_C_TEST(
    participant_workers_test_constructor_owns_identity_strings_and_rejects_an_out_of_range_endpoint_before_connecting,
    "participant_workers/"
    "constructor_owns_identity_strings_and_rejects_an_out_of_range_endpoint_"
    "before_connecting",
    "[participant_workers] [contract]")
