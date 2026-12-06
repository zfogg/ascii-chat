#define ASCIICHAT_C_SETUP discovery_media_callbacks_test_setup
#define ASCIICHAT_C_TEARDOWN discovery_media_callbacks_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    media_callbacks_test_joins_preserve_worker_flags_until_each_handle_has_been_joined,
    "discovery_media/"
    "joins_preserve_worker_flags_until_each_handle_has_been_joined",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_remote_pcm_is_chunked_and_failed_submission_does_not_advance_observations,
    "discovery_media/"
    "remote_pcm_is_chunked_and_failed_submission_does_not_advance_observations",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_opus_decode_rejects_invalid_frames_and_preserves_the_disabled_audio_contract,
    "discovery_media/"
    "opus_decode_rejects_invalid_frames_and_preserves_the_disabled_audio_"
    "contract",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_error_callback_retains_a_bounded_message_and_requests_exit,
    "discovery_media/"
    "error_callback_retains_a_bounded_message_and_requests_exit",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_state_notifications_accept_all_roles_and_invalid_values,
    "discovery_media/state_notifications_accept_all_roles_and_invalid_values",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_role_negotiation_propagates_handoff_and_process_failures_and_honors_cancellation,
    "discovery_media/"
    "role_negotiation_propagates_handoff_and_process_failures_and_honors_"
    "cancellation",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_active_roles_require_their_committed_host_or_participant_transport,
    "discovery_media/"
    "active_roles_require_their_committed_host_or_participant_transport",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_entrypoint_cleans_up_the_owned_session_and_preserves_framework_errors,
    "discovery_media/"
    "entrypoint_cleans_up_the_owned_session_and_preserves_framework_errors",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_entrypoint_reports_callback_errors_even_when_framework_returns_success,
    "discovery_media/"
    "entrypoint_reports_callback_errors_even_when_framework_returns_success",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_constructor_failure_does_not_enter_the_shared_media_framework,
    "discovery_media/"
    "constructor_failure_does_not_enter_the_shared_media_framework",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_host_audio_startup_failures_leave_session_ownership_with_the_discovery_owner,
    "discovery_media/"
    "host_audio_startup_failures_leave_session_ownership_with_the_discovery_"
    "owner",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_host_capture_errors_are_propagated_after_render_cleanup,
    "discovery_media/host_capture_errors_are_propagated_after_render_cleanup",
    "[discovery_media] [contract]")
ASCIICHAT_C_TEST(
    media_callbacks_test_host_delivers_a_real_synthetic_frame_and_preserves_signaling_failure,
    "discovery_media/"
    "host_delivers_a_real_synthetic_frame_and_preserves_signaling_failure",
    "[discovery_media] [contract]")
