#define ASCIICHAT_C_SETUP media_capture_transactions_test_transaction_setup
#define ASCIICHAT_C_TEARDOWN                                                   \
  media_capture_transactions_test_transaction_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    capture_transactions_test_automatic_configuration_selects_each_source_kind_and_preserves_explicit_paths,
    "capture_transactions/"
    "automatic_configuration_selects_each_source_kind_and_preserves_explicit_"
    "paths",
    "[capture_transactions] [contract]")
ASCIICHAT_C_TEST(
    capture_transactions_test_source_and_video_start_failures_release_partial_context_and_preserve_error_cause,
    "capture_transactions/"
    "source_and_video_start_failures_release_partial_context_and_preserve_"
    "error_cause",
    "[capture_transactions] [contract]")
ASCIICHAT_C_TEST(
    capture_transactions_test_join_failure_defers_commit_without_releasing_either_source,
    "capture_transactions/"
    "join_failure_defers_commit_without_releasing_either_source",
    "[capture_transactions] [contract]")
ASCIICHAT_C_TEST(
    capture_transactions_test_audio_stop_failure_discards_candidate_and_retains_presented_source,
    "capture_transactions/"
    "audio_stop_failure_discards_candidate_and_retains_presented_source",
    "[capture_transactions] [contract]")
ASCIICHAT_C_TEST(
    capture_transactions_test_replacement_audio_start_failure_restores_previous_audio_and_video,
    "capture_transactions/"
    "replacement_audio_start_failure_restores_previous_audio_and_video",
    "[capture_transactions] [contract]")
ASCIICHAT_C_TEST(
    capture_transactions_test_failed_stop_of_replacement_audio_retains_the_borrowed_candidate_until_teardown,
    "capture_transactions/"
    "failed_stop_of_replacement_audio_retains_the_borrowed_candidate_until_"
    "teardown",
    "[capture_transactions] [contract]")
ASCIICHAT_C_TEST(
    capture_transactions_test_hiding_file_media_uses_a_synthetic_camera_and_restores_playback,
    "capture_transactions/"
    "hiding_file_media_uses_a_synthetic_camera_and_restores_playback",
    "[capture_transactions] [contract]")
ASCIICHAT_C_TEST(
    capture_transactions_test_missing_camera_keeps_animations_available_and_restores_file_playback,
    "capture_transactions/"
    "missing_camera_keeps_animations_available_and_restores_file_playback",
    "[capture_transactions] [contract]")
ASCIICHAT_C_TEST(
    capture_transactions_test_file_audio_selection_and_bounded_reads_use_the_selected_source,
    "capture_transactions/"
    "file_audio_selection_and_bounded_reads_use_the_selected_source",
    "[capture_transactions] [contract]")
