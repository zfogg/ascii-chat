#define ASCIICHAT_C_SETUP network_server_render_test_setup
#define ASCIICHAT_C_TEARDOWN network_server_render_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    server_render_test_failed_worker_creation_rolls_back_flags_and_preserves_joinable_handles,
    "server_render/"
    "failed_worker_creation_rolls_back_flags_and_preserves_joinable_handles",
    "[server_render] [contract]")
ASCIICHAT_C_TEST(
    server_render_test_join_failures_retain_handles_until_successful_retry_and_stop_is_idempotent,
    "server_render/"
    "join_failures_retain_handles_until_successful_retry_and_stop_is_"
    "idempotent",
    "[server_render] [contract]")
ASCIICHAT_C_TEST(
    server_render_test_missing_contexts_and_encoder_failure_do_not_start_rendering,
    "server_render/missing_contexts_and_encoder_failure_do_not_start_rendering",
    "[server_render] [contract]")
ASCIICHAT_C_TEST(
    server_render_test_video_waits_for_capabilities_and_supplies_default_dimensions_before_delivery,
    "server_render/"
    "video_waits_for_capabilities_and_supplies_default_dimensions_before_"
    "delivery",
    "[server_render] [contract]")
ASCIICHAT_C_TEST(
    server_render_test_shutdown_during_capability_wait_and_absent_frames_do_not_queue_video,
    "server_render/"
    "shutdown_during_capability_wait_and_absent_frames_do_not_queue_video",
    "[server_render] [contract]")
ASCIICHAT_C_TEST(
    server_render_test_absent_mixer_yields_without_queuing_or_leaking_the_encoder,
    "server_render/absent_mixer_yields_without_queuing_or_leaking_the_encoder",
    "[server_render] [contract]")
ASCIICHAT_C_TEST(
    server_render_test_partial_mixes_form_one_decodable_stereo_packet_and_failed_delivery_is_recoverable,
    "server_render/"
    "partial_mixes_form_one_decodable_stereo_packet_and_failed_delivery_is_"
    "recoverable",
    "[server_render] [contract]")
