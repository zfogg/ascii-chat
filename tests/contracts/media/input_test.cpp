#include <catch2/catch_test_macros.hpp>

extern "C" void input_test_normalizes_paths_and_rejects_invalid_sources(void);
TEST_CASE("media_input/normalizes_paths_and_rejects_invalid_sources",
          "[media_input] [contract]") {
  input_test_normalizes_paths_and_rejects_invalid_sources();
}
extern "C" void input_test_keyboard_stream_and_media_editor(void);
TEST_CASE("media_input/keyboard_stream_and_media_editor",
          "[media_input] [contract]") {
  input_test_keyboard_stream_and_media_editor();
}
extern "C" void
input_test_session_seek_pause_and_media_toggle_preserve_capture_and_flush_borrowed_audio(
    void);
TEST_CASE(
    "media_input/"
    "session_seek_pause_and_media_toggle_preserve_capture_and_flush_borrowed_"
    "audio",
    "[media_input] [contract]") {
  input_test_session_seek_pause_and_media_toggle_preserve_capture_and_flush_borrowed_audio();
}
extern "C" void
input_test_help_logs_volume_and_close_actions_route_to_the_owning_ui(void);
TEST_CASE(
    "media_input/help_logs_volume_and_close_actions_route_to_the_owning_ui",
    "[media_input] [contract]") {
  input_test_help_logs_volume_and_close_actions_route_to_the_owning_ui();
}
