#define ASCIICHAT_C_SETUP network_server_client_test_setup
#define ASCIICHAT_C_TEARDOWN network_server_client_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    server_client_test_admission_limit_lookup_and_removal_reuse_the_slot_without_reusing_identity,
    "server_client/"
    "admission_limit_lookup_and_removal_reuse_the_slot_without_reusing_"
    "identity",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_id_collisions_are_retried_before_registry_insertion,
    "server_client/id_collisions_are_retried_before_registry_insertion",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_worker_readiness_sends_state_before_start_and_counts_active_publishers,
    "server_client/"
    "worker_readiness_sends_state_before_start_and_counts_active_publishers",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_raw_callback_owns_pixels_and_tracks_latest_frame_and_sequence,
    "server_client/"
    "raw_callback_owns_pixels_and_tracks_latest_frame_and_sequence",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_audio_callbacks_ignore_unannounced_samples_then_deliver_to_capture_ring,
    "server_client/"
    "audio_callbacks_ignore_unannounced_samples_then_deliver_to_capture_ring",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_ping_is_serialized_and_shutdown_suppresses_the_reply,
    "server_client/ping_is_serialized_and_shutdown_suppresses_the_reply",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_encoded_uploads_reuse_the_decoder_and_switch_between_hevc_and_h264,
    "server_client/"
    "encoded_uploads_reuse_the_decoder_and_switch_between_hevc_and_h264",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_unadvertised_encoded_upload_disconnects_without_creating_a_decoder,
    "server_client/"
    "unadvertised_encoded_upload_disconnects_without_creating_a_decoder",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_compatibility_ping_serializes_failures_and_shutdown_without_dropping_transport,
    "server_client/"
    "compatibility_ping_serializes_failures_and_shutdown_without_dropping_"
    "transport",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_remote_logs_validate_direction_and_preserve_client_media,
    "server_client/remote_logs_validate_direction_and_preserve_client_media",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_legacy_raw_frames_validate_dimensions_length_and_own_successful_pixels,
    "server_client/"
    "legacy_raw_frames_validate_dimensions_length_and_own_successful_pixels",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_legacy_pcm_validates_stream_alignment_limits_and_recovers_with_a_valid_batch,
    "server_client/"
    "legacy_pcm_validates_stream_alignment_limits_and_recovers_with_a_valid_"
    "batch",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_legacy_pcm_batch_rejects_bad_headers_and_counts_without_publishing_samples,
    "server_client/"
    "legacy_pcm_batch_rejects_bad_headers_and_counts_without_publishing_"
    "samples",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_single_opus_compatibility_rejects_bad_metadata_and_decodes_real_audio,
    "server_client/"
    "single_opus_compatibility_rejects_bad_metadata_and_decodes_real_audio",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_decrypted_dispatch_routes_controls_and_rejects_unknown_packets,
    "server_client/"
    "decrypted_dispatch_routes_controls_and_rejects_unknown_packets",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_decrypted_dispatch_enforces_real_rate_limits_and_reports_backend_failure,
    "server_client/"
    "decrypted_dispatch_enforces_real_rate_limits_and_reports_backend_failure",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_callback_dispatch_delivers_join_capabilities_keepalive_and_leave,
    "server_client/"
    "callback_dispatch_delivers_join_capabilities_keepalive_and_leave",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_admission_rolls_back_partial_buffers_and_sync_before_a_successful_retry,
    "server_client/"
    "admission_rolls_back_partial_buffers_and_sync_before_a_successful_retry",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_concurrent_removal_is_idempotent_and_failed_state_send_does_not_skip_worker_start,
    "server_client/"
    "concurrent_removal_is_idempotent_and_failed_state_send_does_not_skip_"
    "worker_start",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_single_opus_callback_wraps_real_audio_and_ignores_incompatible_metadata,
    "server_client/"
    "single_opus_callback_wraps_real_audio_and_ignores_incompatible_metadata",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_compatibility_callbacks_validate_protocol_audio_and_remote_log_before_mutating_client,
    "server_client/"
    "compatibility_callbacks_validate_protocol_audio_and_remote_log_before_"
    "mutating_client",
    "[server_client] [contract]")
ASCIICHAT_C_TEST(
    server_client_test_image_callback_rejects_invalid_dimensions_and_handles_an_absent_video_buffer,
    "server_client/"
    "image_callback_rejects_invalid_dimensions_and_handles_an_absent_video_"
    "buffer",
    "[server_client] [contract]")
