#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(input_test_normalizes_paths_and_rejects_invalid_sources,
                 "media_input/normalizes_paths_and_rejects_invalid_sources",
                 "[media_input] [contract]")
ASCIICHAT_C_TEST(input_test_keyboard_stream_and_media_editor,
                 "media_input/keyboard_stream_and_media_editor",
                 "[media_input] [contract]")
ASCIICHAT_C_TEST(
    input_test_session_seek_pause_and_media_toggle_preserve_capture_and_flush_borrowed_audio,
    "media_input/"
    "session_seek_pause_and_media_toggle_preserve_capture_and_flush_borrowed_"
    "audio",
    "[media_input] [contract]")
ASCIICHAT_C_TEST(
    input_test_help_logs_volume_and_close_actions_route_to_the_owning_ui,
    "media_input/help_logs_volume_and_close_actions_route_to_the_owning_ui",
    "[media_input] [contract]")
