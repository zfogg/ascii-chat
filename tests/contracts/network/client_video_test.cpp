#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void network_client_video_test_setup(void);
extern "C" void network_client_video_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { network_client_video_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        network_client_video_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      network_client_video_test_teardown();
    }
  }
};
} // namespace

extern "C" void
client_video_test_capture_selection_prioritizes_url_then_stdin_file_test_pattern_and_camera(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "capture_selection_prioritizes_url_then_stdin_file_test_pattern_and_camera",
    "[client_video_contract] [contract]") {
  client_video_test_capture_selection_prioritizes_url_then_stdin_file_test_pattern_and_camera();
}
extern "C" void
client_video_test_capture_factory_preserves_specific_failure_and_supplies_a_fallback_error(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "capture_factory_preserves_specific_failure_and_supplies_a_fallback_error",
    "[client_video_contract] [contract]") {
  client_video_test_capture_factory_preserves_specific_failure_and_supplies_a_fallback_error();
}
extern "C" void
client_video_test_capture_worker_start_failure_is_retryable_and_existing_worker_is_not_duplicated(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "capture_worker_start_failure_is_retryable_and_existing_worker_is_not_"
    "duplicated",
    "[client_video_contract] [contract]") {
  client_video_test_capture_worker_start_failure_is_retryable_and_existing_worker_is_not_duplicated();
}
extern "C" void
client_video_test_automatic_codec_failure_falls_back_to_h264_then_raw_without_losing_connection(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "automatic_codec_failure_falls_back_to_h264_then_raw_without_losing_"
    "connection",
    "[client_video_contract] [contract]") {
  client_video_test_automatic_codec_failure_falls_back_to_h264_then_raw_without_losing_connection();
}
extern "C" void
client_video_test_encoder_availability_probe_does_not_create_client_errors(
    void);
TEST_CASE_METHOD(ContractFixture,
                 "client_video_contract/"
                 "encoder_availability_probe_does_not_create_client_errors",
                 "[client_video_contract] [contract]") {
  client_video_test_encoder_availability_probe_does_not_create_client_errors();
}
extern "C" void
client_video_test_forced_codec_failure_requests_exit_without_falling_back(void);
TEST_CASE_METHOD(ContractFixture,
                 "client_video_contract/"
                 "forced_codec_failure_requests_exit_without_falling_back",
                 "[client_video_contract] [contract]") {
  client_video_test_forced_codec_failure_requests_exit_without_falling_back();
}
extern "C" void
client_video_test_capture_decode_failure_requests_exit_before_encoding_any_frame(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "capture_decode_failure_requests_exit_before_encoding_any_frame",
    "[client_video_contract] [contract]") {
  client_video_test_capture_decode_failure_requests_exit_before_encoding_any_frame();
}
extern "C" void
client_video_test_missing_frame_can_wait_for_later_capture_without_losing_connection(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "missing_frame_can_wait_for_later_capture_without_losing_connection",
    "[client_video_contract] [contract]") {
  client_video_test_missing_frame_can_wait_for_later_capture_without_losing_connection();
}
extern "C" void
client_video_test_local_video_rejection_is_dropped_while_transport_failure_marks_connection_lost(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "local_video_rejection_is_dropped_while_transport_failure_marks_connection_"
    "lost",
    "[client_video_contract] [contract]") {
  client_video_test_local_video_rejection_is_dropped_while_transport_failure_marks_connection_lost();
}
extern "C" void
client_video_test_raw_codec_and_requested_encoded_codec_send_a_frame_without_fallback(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "raw_codec_and_requested_encoded_codec_send_a_frame_without_fallback",
    "[client_video_contract] [contract]") {
  client_video_test_raw_codec_and_requested_encoded_codec_send_a_frame_without_fallback();
}
extern "C" void
client_video_test_display_adapter_honors_first_frame_and_keeps_borrowed_display_alive_after_cleanup(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "display_adapter_honors_first_frame_and_keeps_borrowed_display_alive_after_"
    "cleanup",
    "[client_video_contract] [contract]") {
  client_video_test_display_adapter_honors_first_frame_and_keeps_borrowed_display_alive_after_cleanup();
}
extern "C" void
client_video_test_display_initialization_selects_local_controls_for_file_url_and_stdin_and_releases_them(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "display_initialization_selects_local_controls_for_file_url_and_stdin_and_"
    "releases_them",
    "[client_video_contract] [contract]") {
  client_video_test_display_initialization_selects_local_controls_for_file_url_and_stdin_and_releases_them();
}
extern "C" void
client_video_test_local_capture_failure_degrades_keyboard_controls_while_display_remains_available(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_video_contract/"
    "local_capture_failure_degrades_keyboard_controls_while_display_remains_"
    "available",
    "[client_video_contract] [contract]") {
  client_video_test_local_capture_failure_degrades_keyboard_controls_while_display_remains_available();
}
