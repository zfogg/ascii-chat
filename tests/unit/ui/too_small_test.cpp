#include <ascii-chat/tui/too_small.h>
#include <catch2/catch_test_macros.hpp>
#include <climits>
#include <string.h>

TEST_CASE("ui_frame_buffer/rejects_overflow_without_losing_content",
          "[ui_frame_buffer] [unit]") {
  CHECK(frame_buffer_create(INT_MAX, INT_MAX) == nullptr);
  frame_buffer_t *buffer = frame_buffer_create(1, 1);
  REQUIRE(buffer != nullptr);
  frame_buffer_append(buffer, "x", 1);
  frame_buffer_append(buffer, "y", SIZE_MAX);
  CHECK(frame_buffer_get_length(buffer) == 1);
  CHECK(frame_buffer_get_content(buffer)[0] == 'x');

  const char suffix[] = "abcdefghijklmnop";
  frame_buffer_append(buffer, suffix, sizeof(suffix) - 1);
  REQUIRE(frame_buffer_get_length(buffer) == sizeof(suffix));
  CHECK(frame_buffer_get_content(buffer)[sizeof(suffix) - 1] == 'p');
  frame_buffer_destroy(buffer);
}

TEST_CASE("ui_too_small/media_boundaries", "[ui_too_small] [unit]") {
  terminal_size_t minimum = {.cols = UI_MEDIA_MIN_COLS,
                             .rows = UI_MEDIA_MIN_ROWS};
  REQUIRE(!(ui_too_small(minimum, minimum)));
  REQUIRE(ui_too_small((terminal_size_t){.cols = 19, .rows = 10}, minimum));
  REQUIRE(ui_too_small((terminal_size_t){.cols = 20, .rows = 9}, minimum));
  REQUIRE(!(ui_too_small((terminal_size_t){.cols = 80, .rows = 24}, minimum)));
  // Unknown measurements must not be interpreted as a real 0x0 terminal.
  REQUIRE(!(ui_too_small((terminal_size_t){0}, minimum)));
}

TEST_CASE("ui_too_small/one_cell_has_no_newline_or_out_of_bounds_cursor",
          "[ui_too_small] [unit]") {
  frame_buffer_t *buffer = frame_buffer_create(1, 1);
  REQUIRE((buffer) != nullptr);
  ui_too_small_render(buffer, (terminal_size_t){.cols = 1, .rows = 1},
                      (terminal_size_t){.cols = 20, .rows = 10});
  const char expected[] = "\033[0m\033[2J\033[?25l\033[1;1HT";
  REQUIRE((frame_buffer_get_length(buffer)) == (sizeof(expected) - 1));
  REQUIRE((memcmp(frame_buffer_get_content(buffer), expected,
                  sizeof(expected) - 1)) == (0));
  frame_buffer_destroy(buffer);
}

TEST_CASE("ui_too_small/unknown_dimensions_emit_nothing",
          "[ui_too_small] [unit]") {
  frame_buffer_t *buffer = frame_buffer_create(1, 1);
  REQUIRE((buffer) != nullptr);
  ui_too_small_render(buffer, (terminal_size_t){0},
                      (terminal_size_t){.cols = 20, .rows = 10});
  REQUIRE((frame_buffer_get_length(buffer)) == (0));
  frame_buffer_destroy(buffer);
}
