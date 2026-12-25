#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void network_client_audio_test_audio_contract_setup(void);
extern "C" void network_client_audio_test_audio_contract_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { network_client_audio_test_audio_contract_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        network_client_audio_test_audio_contract_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      network_client_audio_test_audio_contract_teardown();
    }
  }
};
} // namespace

extern "C" void
client_audio_test_queue_partial_mutex_initialization_is_releasable(void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/queue_partial_mutex_initialization_is_releasable",
    "[client_audio_contract] [contract]") {
  client_audio_test_queue_partial_mutex_initialization_is_releasable();
}
extern "C" void
client_audio_test_queue_partial_condition_initialization_is_releasable(void);
TEST_CASE_METHOD(ContractFixture,
                 "client_audio_contract/"
                 "queue_partial_condition_initialization_is_releasable",
                 "[client_audio_contract] [contract]") {
  client_audio_test_queue_partial_condition_initialization_is_releasable();
}
extern "C" void
client_audio_test_sender_start_failure_retains_queue_until_owner_finalization(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "client_audio_contract/"
                 "sender_start_failure_retains_queue_until_owner_finalization",
                 "[client_audio_contract] [contract]") {
  client_audio_test_sender_start_failure_retains_queue_until_owner_finalization();
}
extern "C" void
client_audio_test_queue_owns_payload_and_frame_sizes_and_applies_bounded_backpressure(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/"
    "queue_owns_payload_and_frame_sizes_and_applies_bounded_backpressure",
    "[client_audio_contract] [contract]") {
  client_audio_test_queue_owns_payload_and_frame_sizes_and_applies_bounded_backpressure();
}
extern "C" void
client_audio_test_sender_continues_after_local_rejection_and_exits_after_network_failure(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/"
    "sender_continues_after_local_rejection_and_exits_after_network_failure",
    "[client_audio_contract] [contract]") {
  client_audio_test_sender_continues_after_local_rejection_and_exits_after_network_failure();
}
extern "C" void
client_audio_test_received_pcm_checks_bounds_and_delivers_non_silent_audio_to_owned_playback(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/"
    "received_pcm_checks_bounds_and_delivers_non_silent_audio_to_owned_"
    "playback",
    "[client_audio_contract] [contract]") {
  client_audio_test_received_pcm_checks_bounds_and_delivers_non_silent_audio_to_owned_playback();
}
extern "C" void
client_audio_test_pipeline_decodes_real_opus_and_capture_stop_preserves_application_audio_until_cleanup(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/"
    "pipeline_decodes_real_opus_and_capture_stop_preserves_application_audio_"
    "until_cleanup",
    "[client_audio_contract] [contract]") {
  client_audio_test_pipeline_decodes_real_opus_and_capture_stop_preserves_application_audio_until_cleanup();
}
extern "C" void
client_audio_test_capture_worker_encodes_oversized_input_and_flushes_a_partial_batch_after_idle(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/"
    "capture_worker_encodes_oversized_input_and_flushes_a_partial_batch_after_"
    "idle",
    "[client_audio_contract] [contract]") {
  client_audio_test_capture_worker_encodes_oversized_input_and_flushes_a_partial_batch_after_idle();
}
extern "C" void
client_audio_test_protocol_startup_retains_resources_for_owner_cleanup_at_each_checkpoint(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/"
    "protocol_startup_retains_resources_for_owner_cleanup_at_each_checkpoint",
    "[client_audio_contract] [contract]") {
  client_audio_test_protocol_startup_retains_resources_for_owner_cleanup_at_each_checkpoint();
}
extern "C" void
client_audio_test_protocol_startup_reports_each_worker_failure(void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/protocol_startup_reports_each_worker_failure",
    "[client_audio_contract] [contract]") {
  client_audio_test_protocol_startup_reports_each_worker_failure();
}
extern "C" void
client_audio_test_startup_prefers_a_received_rejection_and_restores_transport_timeout(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/"
    "startup_prefers_a_received_rejection_and_restores_transport_timeout",
    "[client_audio_contract] [contract]") {
  client_audio_test_startup_prefers_a_received_rejection_and_restores_transport_timeout();
}
extern "C" void
client_audio_test_startup_control_send_failures_stop_before_spawning_receivers(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "client_audio_contract/"
                 "startup_control_send_failures_stop_before_spawning_receivers",
                 "[client_audio_contract] [contract]") {
  client_audio_test_startup_control_send_failures_stop_before_spawning_receivers();
}
extern "C" void
client_audio_test_server_error_callbacks_distinguish_audio_degradation_from_connection_rejection(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_audio_contract/"
    "server_error_callbacks_distinguish_audio_degradation_from_connection_"
    "rejection",
    "[client_audio_contract] [contract]") {
  client_audio_test_server_error_callbacks_distinguish_audio_degradation_from_connection_rejection();
}
extern "C" void
client_audio_test_control_callbacks_do_not_replace_the_active_media_transport(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "client_audio_contract/"
                 "control_callbacks_do_not_replace_the_active_media_transport",
                 "[client_audio_contract] [contract]") {
  client_audio_test_control_callbacks_do_not_replace_the_active_media_transport();
}
