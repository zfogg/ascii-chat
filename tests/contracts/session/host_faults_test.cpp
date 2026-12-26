#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void session_host_faults_test_setup(void);
extern "C" void session_host_faults_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { session_host_faults_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        session_host_faults_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      session_host_faults_test_teardown();
    }
  }
};
} // namespace

extern "C" void
host_faults_test_mutex_failure_does_not_publish_host_and_configuration_strings_are_owned(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "host_faults/"
    "mutex_failure_does_not_publish_host_and_configuration_strings_are_owned",
    "[host_faults] [contract]") {
  host_faults_test_mutex_failure_does_not_publish_host_and_configuration_strings_are_owned();
}
extern "C" void
host_faults_test_memory_participant_allocation_failure_does_not_consume_capacity_or_publish_admission(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "host_faults/"
    "memory_participant_allocation_failure_does_not_consume_capacity_or_"
    "publish_admission",
    "[host_faults] [contract]") {
  host_faults_test_memory_participant_allocation_failure_does_not_consume_capacity_or_publish_admission();
}
extern "C" void
host_faults_test_network_participant_allocation_failure_keeps_caller_transport_and_capacity(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "host_faults/"
    "network_participant_allocation_failure_keeps_caller_transport_and_"
    "capacity",
    "[host_faults] [contract]") {
  host_faults_test_network_participant_allocation_failure_keeps_caller_transport_and_capacity();
}
extern "C" void
host_faults_test_failed_frame_resize_preserves_the_last_committed_video_buffer_and_pixels(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "host_faults/"
    "failed_frame_resize_preserves_the_last_committed_video_buffer_and_pixels",
    "[host_faults] [contract]") {
  host_faults_test_failed_frame_resize_preserves_the_last_committed_video_buffer_and_pixels();
}
extern "C" void
host_faults_test_malformed_injected_frame_is_rejected_before_replacing_the_committed_buffer(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "host_faults/"
    "malformed_injected_frame_is_rejected_before_replacing_the_committed_"
    "buffer",
    "[host_faults] [contract]") {
  host_faults_test_malformed_injected_frame_is_rejected_before_replacing_the_committed_buffer();
}
extern "C" void
host_faults_test_render_start_failure_is_retryable_and_failed_stop_retains_worker_owned_audio(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "host_faults/"
    "render_start_failure_is_retryable_and_failed_stop_retains_worker_owned_"
    "audio",
    "[host_faults] [contract]") {
  host_faults_test_render_start_failure_is_retryable_and_failed_stop_retains_worker_owned_audio();
}
extern "C" void
host_faults_test_host_renderer_waits_for_peer_capabilities_before_presenting_local_frames(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "host_faults/"
    "host_renderer_waits_for_peer_capabilities_before_presenting_local_frames",
    "[host_faults] [contract]") {
  host_faults_test_host_renderer_waits_for_peer_capabilities_before_presenting_local_frames();
}
