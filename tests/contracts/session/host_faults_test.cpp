#define ASCIICHAT_C_SETUP session_host_faults_test_setup
#define ASCIICHAT_C_TEARDOWN session_host_faults_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    host_faults_test_mutex_failure_does_not_publish_host_and_configuration_strings_are_owned,
    "host_faults/"
    "mutex_failure_does_not_publish_host_and_configuration_strings_are_owned",
    "[host_faults] [contract]")
ASCIICHAT_C_TEST(
    host_faults_test_memory_participant_allocation_failure_does_not_consume_capacity_or_publish_admission,
    "host_faults/"
    "memory_participant_allocation_failure_does_not_consume_capacity_or_"
    "publish_admission",
    "[host_faults] [contract]")
ASCIICHAT_C_TEST(
    host_faults_test_network_participant_allocation_failure_keeps_caller_transport_and_capacity,
    "host_faults/"
    "network_participant_allocation_failure_keeps_caller_transport_and_"
    "capacity",
    "[host_faults] [contract]")
ASCIICHAT_C_TEST(
    host_faults_test_failed_frame_resize_preserves_the_last_committed_video_buffer_and_pixels,
    "host_faults/"
    "failed_frame_resize_preserves_the_last_committed_video_buffer_and_pixels",
    "[host_faults] [contract]")
ASCIICHAT_C_TEST(
    host_faults_test_malformed_injected_frame_is_rejected_before_replacing_the_committed_buffer,
    "host_faults/"
    "malformed_injected_frame_is_rejected_before_replacing_the_committed_"
    "buffer",
    "[host_faults] [contract]")
ASCIICHAT_C_TEST(
    host_faults_test_render_start_failure_is_retryable_and_failed_stop_retains_worker_owned_audio,
    "host_faults/"
    "render_start_failure_is_retryable_and_failed_stop_retains_worker_owned_"
    "audio",
    "[host_faults] [contract]")
ASCIICHAT_C_TEST(
    host_faults_test_host_renderer_waits_for_peer_capabilities_before_presenting_local_frames,
    "host_faults/"
    "host_renderer_waits_for_peer_capabilities_before_presenting_local_frames",
    "[host_faults] [contract]")
