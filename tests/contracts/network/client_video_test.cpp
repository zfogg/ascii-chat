#define ASCIICHAT_C_SETUP network_client_video_test_setup
#define ASCIICHAT_C_TEARDOWN network_client_video_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    client_video_test_capture_selection_prioritizes_url_then_stdin_file_test_pattern_and_camera,
    "client_video_contract/"
    "capture_selection_prioritizes_url_then_stdin_file_test_pattern_and_camera",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_capture_factory_preserves_specific_failure_and_supplies_a_fallback_error,
    "client_video_contract/"
    "capture_factory_preserves_specific_failure_and_supplies_a_fallback_error",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_capture_worker_start_failure_is_retryable_and_existing_worker_is_not_duplicated,
    "client_video_contract/"
    "capture_worker_start_failure_is_retryable_and_existing_worker_is_not_"
    "duplicated",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_automatic_codec_failure_falls_back_to_h264_then_raw_without_losing_connection,
    "client_video_contract/"
    "automatic_codec_failure_falls_back_to_h264_then_raw_without_losing_"
    "connection",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_encoder_availability_probe_does_not_create_client_errors,
    "client_video_contract/"
    "encoder_availability_probe_does_not_create_client_errors",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_forced_codec_failure_requests_exit_without_falling_back,
    "client_video_contract/"
    "forced_codec_failure_requests_exit_without_falling_back",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_capture_decode_failure_requests_exit_before_encoding_any_frame,
    "client_video_contract/"
    "capture_decode_failure_requests_exit_before_encoding_any_frame",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_missing_frame_can_wait_for_later_capture_without_losing_connection,
    "client_video_contract/"
    "missing_frame_can_wait_for_later_capture_without_losing_connection",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_local_video_rejection_is_dropped_while_transport_failure_marks_connection_lost,
    "client_video_contract/"
    "local_video_rejection_is_dropped_while_transport_failure_marks_connection_"
    "lost",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_raw_codec_and_requested_encoded_codec_send_a_frame_without_fallback,
    "client_video_contract/"
    "raw_codec_and_requested_encoded_codec_send_a_frame_without_fallback",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_display_adapter_honors_first_frame_and_keeps_borrowed_display_alive_after_cleanup,
    "client_video_contract/"
    "display_adapter_honors_first_frame_and_keeps_borrowed_display_alive_after_"
    "cleanup",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_display_initialization_selects_local_controls_for_file_url_and_stdin_and_releases_them,
    "client_video_contract/"
    "display_initialization_selects_local_controls_for_file_url_and_stdin_and_"
    "releases_them",
    "[client_video_contract] [contract]")
ASCIICHAT_C_TEST(
    client_video_test_local_capture_failure_degrades_keyboard_controls_while_display_remains_available,
    "client_video_contract/"
    "local_capture_failure_degrades_keyboard_controls_while_display_remains_"
    "available",
    "[client_video_contract] [contract]")
