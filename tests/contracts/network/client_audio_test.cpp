#define ASCIICHAT_C_SETUP network_client_audio_test_audio_contract_setup
#define ASCIICHAT_C_TEARDOWN network_client_audio_test_audio_contract_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    client_audio_test_queue_partial_mutex_initialization_is_releasable,
    "client_audio_contract/queue_partial_mutex_initialization_is_releasable",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_queue_partial_condition_initialization_is_releasable,
    "client_audio_contract/"
    "queue_partial_condition_initialization_is_releasable",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_sender_start_failure_retains_queue_until_owner_finalization,
    "client_audio_contract/"
    "sender_start_failure_retains_queue_until_owner_finalization",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_queue_owns_payload_and_frame_sizes_and_applies_bounded_backpressure,
    "client_audio_contract/"
    "queue_owns_payload_and_frame_sizes_and_applies_bounded_backpressure",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_sender_continues_after_local_rejection_and_exits_after_network_failure,
    "client_audio_contract/"
    "sender_continues_after_local_rejection_and_exits_after_network_failure",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_received_pcm_checks_bounds_and_delivers_non_silent_audio_to_owned_playback,
    "client_audio_contract/"
    "received_pcm_checks_bounds_and_delivers_non_silent_audio_to_owned_"
    "playback",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_pipeline_decodes_real_opus_and_capture_stop_preserves_application_audio_until_cleanup,
    "client_audio_contract/"
    "pipeline_decodes_real_opus_and_capture_stop_preserves_application_audio_"
    "until_cleanup",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_capture_worker_encodes_oversized_input_and_flushes_a_partial_batch_after_idle,
    "client_audio_contract/"
    "capture_worker_encodes_oversized_input_and_flushes_a_partial_batch_after_"
    "idle",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_protocol_startup_retains_resources_for_owner_cleanup_at_each_checkpoint,
    "client_audio_contract/"
    "protocol_startup_retains_resources_for_owner_cleanup_at_each_checkpoint",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_protocol_startup_reports_each_worker_failure,
    "client_audio_contract/protocol_startup_reports_each_worker_failure",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_startup_prefers_a_received_rejection_and_restores_transport_timeout,
    "client_audio_contract/"
    "startup_prefers_a_received_rejection_and_restores_transport_timeout",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_startup_control_send_failures_stop_before_spawning_receivers,
    "client_audio_contract/"
    "startup_control_send_failures_stop_before_spawning_receivers",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_server_error_callbacks_distinguish_audio_degradation_from_connection_rejection,
    "client_audio_contract/"
    "server_error_callbacks_distinguish_audio_degradation_from_connection_"
    "rejection",
    "[client_audio_contract] [contract]")
ASCIICHAT_C_TEST(
    client_audio_test_control_callbacks_do_not_replace_the_active_media_transport,
    "client_audio_contract/"
    "control_callbacks_do_not_replace_the_active_media_transport",
    "[client_audio_contract] [contract]")
