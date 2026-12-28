#include "common/session/display.h"
#include "common/session/frame_validation.h"
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/video/ascii/common.h>
#include <ascii-chat/video/rgba/color_filter.h>
#include <catch2/catch_test_macros.hpp>
#include <options/runtime.h>
#include <string.h>

namespace {
struct DisplayConversionFixture {
  session_display_ctx_t *display = nullptr;
  image_t *image = nullptr;

  DisplayConversionFixture() {
    try {
      log_init(NULL, LOG_DEV, false, false);
      log_set_terminal_output(false);
      REQUIRE((options_state_init()) == (ASCIICHAT_OK));
      options_t options = options_t_new();
      options.width = 64;
      options.height = 24;
      options.stretch = true;
      options.color_mode = TERM_COLOR_NONE;
      options.render_mode = RENDER_MODE_FOREGROUND;
      options.renderer = ASCII_RENDERER_LUMINANCE;
      options.force_utf8 = UTF8_SETTING_TRUE;
      REQUIRE((options_state_set(&options)) == (ASCIICHAT_OK));
      session_display_config_t config = {.snapshot_mode = true,
                                         .palette_type = PALETTE_CUSTOM,
                                         .custom_palette = ".#",
                                         .color_mode = TERM_COLOR_NONE};
      display = session_display_create(&config);
      REQUIRE((display) != nullptr);
      image = image_new(8, 4);
      REQUIRE((image) != nullptr);
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 8; ++x) {
          uint8_t gray = y < 2 ? (x < 4 ? 0 : 255) : (x < 4 ? 170 : 85);
          image->pixels[y * 8 + x] = (rgb_pixel_t){gray, gray, gray};
        }
    } catch (...) {
      release();
      throw;
    }
  }

  ~DisplayConversionFixture() { release(); }

  void release() {
    image_destroy(image);
    session_display_set_global_context_public(NULL);
    session_display_destroy(display);
    options_state_destroy();
    CLEAR_ERRNO_ALL();
    log_destroy();
  }
};
} // namespace

TEST_CASE_METHOD(DisplayConversionFixture,
                 "session_display_conversion/"
                 "flips_match_explicit_quadrants_and_never_modify_the_input",
                 "[session_display_conversion] [unit]") {
  rgb_pixel_t original[32];
  memcpy(original, image->pixels, sizeof(original));
  const uint8_t quadrants[4][4] = {{0, 255, 170, 85},
                                   {255, 0, 85, 170},
                                   {170, 85, 0, 255},
                                   {85, 170, 255, 0}};
  image_t *expected = image_new(8, 4);
  REQUIRE((expected) != nullptr);
  for (unsigned flips = 0; flips < 4; ++flips) {
    for (int y = 0; y < 4; ++y)
      for (int x = 0; x < 8; ++x) {
        uint8_t gray = quadrants[flips][(y >= 2 ? 2 : 0) + (x >= 4)];
        expected->pixels[y * 8 + x] = (rgb_pixel_t){gray, gray, gray};
      }
    REQUIRE((options_set_bool("flip_x", false)) == (ASCIICHAT_OK));
    REQUIRE((options_set_bool("flip_y", false)) == (ASCIICHAT_OK));
    char *reference = session_display_convert_to_ascii(display, expected);
    REQUIRE((reference) != nullptr);
    REQUIRE((options_set_bool("flip_x", (flips & 1) != 0)) == (ASCIICHAT_OK));
    REQUIRE((options_set_bool("flip_y", (flips & 2) != 0)) == (ASCIICHAT_OK));
    char *actual = session_display_convert_to_ascii_reuse(display, image);
    REQUIRE((actual) != nullptr);
    REQUIRE(std::strcmp((actual), (reference)) == 0);
    REQUIRE(std::memcmp((image->pixels), (original), (sizeof(original))) == 0);
    session_display_release_ascii(display, actual);
    SAFE_FREE(reference);
  }
  image_destroy(expected);
}

TEST_CASE_METHOD(
    DisplayConversionFixture,
    "session_display_conversion/"
    "reused_output_can_be_followed_by_owned_output_and_a_size_change",
    "[session_display_conversion] [unit]") {
  char *owned = session_display_convert_to_ascii(display, image);
  REQUIRE((owned) != nullptr);
  char *reused = session_display_convert_to_ascii_reuse(display, image);
  REQUIRE((reused) != nullptr);
  REQUIRE(std::strcmp((reused), (owned)) == 0);
  session_display_release_ascii(display, reused);
  REQUIRE((options_set_int("width", 40)) == (ASCIICHAT_OK));
  char *smaller = session_display_convert_to_ascii_reuse(display, image);
  REQUIRE((smaller) != nullptr);
  REQUIRE(std::strcmp((smaller), (owned)) != 0);
  REQUIRE((session_frame_validate(smaller, strlen(smaller), 40, 24)) ==
          (ASCIICHAT_OK));
  session_display_release_ascii(display, smaller);
  REQUIRE((options_set_int("width", 64)) == (ASCIICHAT_OK));
  reused = session_display_convert_to_ascii_reuse(display, image);
  REQUIRE((reused) != nullptr);
  REQUIRE(std::strcmp((reused), (owned)) == 0);
  session_display_release_ascii(display, reused);
  SAFE_FREE(owned);
}

TEST_CASE_METHOD(
    DisplayConversionFixture,
    "session_display_conversion/runtime_renderer_and_palette_change_together",
    "[session_display_conversion] [unit]") {
  REQUIRE((options_set_int("palette_type", PALETTE_DIGITAL)) == (ASCIICHAT_OK));
  char *before = session_display_convert_to_ascii_reuse(display, image);
  REQUIRE((before) != nullptr);
  session_display_release_ascii(display, before);
  options_edit_t edits[] = {
      {.name = "renderer",
       .type = OPTIONS_VALUE_INT,
       .value.integer = ASCII_RENDERER_GLYPH},
      {.name = "palette_type",
       .type = OPTIONS_VALUE_INT,
       .value.integer = PALETTE_CUSTOM},
      {.name = "palette_custom",
       .type = OPTIONS_VALUE_STRING,
       .value.string = "@#"},
  };
  options_patch_t patch = {
      .edits = edits, .count = 3, .expected_revision = OPTIONS_REVISION_ANY};
  REQUIRE((options_apply_patch(&patch, NULL)) == (ASCIICHAT_OK));
  char *after = session_display_convert_to_ascii_reuse(display, image);
  REQUIRE((after) != nullptr);
  REQUIRE((strpbrk(after, "@#")) != nullptr);
  session_display_release_ascii(display, after);
}

TEST_CASE_METHOD(DisplayConversionFixture,
                 "session_display_conversion/"
                 "filters_and_dynamic_rain_leave_the_source_image_intact",
                 "[session_display_conversion] [unit]") {
  rgb_pixel_t original[32];
  memcpy(original, image->pixels, sizeof(original));
  char *plain = session_display_convert_to_ascii(display, image);
  REQUIRE((plain) != nullptr);
  const color_filter_t filters[] = {COLOR_FILTER_RED, COLOR_FILTER_RAINBOW,
                                    COLOR_FILTER_NONE};
  for (size_t i = 0; i < sizeof(filters) / sizeof(filters[0]); ++i) {
    REQUIRE((options_set_int("color_filter", filters[i])) == (ASCIICHAT_OK));
    char *ascii = session_display_convert_to_ascii_reuse(display, image);
    REQUIRE((ascii) != nullptr);
    REQUIRE(std::memcmp((image->pixels), (original), (sizeof(original))) == 0);
    session_display_release_ascii(display, ascii);
  }
  REQUIRE((options_set_bool("matrix_rain", true)) == (ASCIICHAT_OK));
  char *rain = session_display_convert_to_ascii_reuse(display, image);
  asciichat_error_context_t error{};
  const bool has_error = errno_has(&error);
  INFO("digital rain conversion failed: has_error="
       << has_error << " code=" << static_cast<int>(error.code) << " ("
       << asciichat_error_string(error.code) << ") msg=\""
       << error.context_message << "\"");
  REQUIRE((rain) != nullptr);
  session_display_release_ascii(display, rain);
  REQUIRE((options_set_bool("matrix_rain", false)) == (ASCIICHAT_OK));
  char *restored = session_display_convert_to_ascii_reuse(display, image);
  REQUIRE((restored) != nullptr);
  REQUIRE(std::strcmp((restored), (plain)) == 0);
  session_display_release_ascii(display, restored);
  REQUIRE(std::memcmp((image->pixels), (original), (sizeof(original))) == 0);
  SAFE_FREE(plain);
}

TEST_CASE_METHOD(
    DisplayConversionFixture,
    "session_display_conversion/"
    "display_queries_track_borrowed_reader_and_frame_rate_without_recording",
    "[session_display_conversion] [unit]") {
  REQUIRE(std::strcmp((session_display_get_palette_chars(display)), (".#")) ==
          0);
  REQUIRE((session_display_get_palette_len(display)) == (2));
  REQUIRE((session_display_get_luminance_palette(display)) != nullptr);
  REQUIRE((session_display_get_caps(display)->color_level) ==
          (TERM_COLOR_NONE));
  REQUIRE(!(session_display_has_render_file(display)));
  REQUIRE(!(session_display_has_audio_playback(display)));
  REQUIRE(!(session_display_has_first_frame(display)));
  session_display_reset_first_frame(display);
  session_display_set_render_fps(display, 24);
  REQUIRE((session_display_get_render_fps(display)) == (24));
  session_display_set_render_fps(display, 0);
  REQUIRE((session_display_get_render_fps(display)) == (0));
  int reader;
  session_display_set_stdin_reader(display, &reader);
  REQUIRE((session_display_get_stdin_reader(display)) == (&reader));
  session_display_set_stdin_reader(display, NULL);
  REQUIRE((session_display_get_stdin_reader(display)) == nullptr);
  session_display_set_global_context_public(display);
  REQUIRE((session_display_get_global_context()) == (display));
  session_display_set_snapshot_actual_duration(display, 0.5);
  REQUIRE((session_display_finish_render_file(display)) == (ASCIICHAT_OK));
  float sample = 0.5f;
  REQUIRE((session_display_write_audio(display, &sample, 1)) == (ASCIICHAT_OK));
  REQUIRE((session_display_convert_to_ascii(display, NULL)) == nullptr);
}

static bool cancel(void *context) {
  ++*(unsigned *)context;
  return true;
}
TEST_CASE_METHOD(
    DisplayConversionFixture,
    "session_display_conversion/"
    "cancellation_prevents_context_creation_and_invalid_palette_falls_back",
    "[session_display_conversion] [unit]") {
  unsigned calls = 0;
  session_display_config_t config = {.should_exit_callback = cancel,
                                     .callback_data = &calls};
  REQUIRE((session_display_create(&config)) == nullptr);
  REQUIRE((calls) == (1));
  config = (session_display_config_t){.snapshot_mode = true,
                                      .palette_type = PALETTE_CUSTOM,
                                      .custom_palette = "",
                                      .color_mode = TERM_COLOR_NONE};
  session_display_ctx_t *fallback = session_display_create(&config);
  REQUIRE((fallback) != nullptr);
  REQUIRE(std::strcmp((session_display_get_palette_chars(fallback)),
                      (get_builtin_palette(PALETTE_STANDARD)->chars)) == 0);
  session_display_destroy(fallback);
}

TEST_CASE_METHOD(
    DisplayConversionFixture,
    "session_display_conversion/"
    "matrix_rain_respects_custom_unicode_and_half_block_frame_contracts",
    "[session_display_conversion] [unit]") {
  REQUIRE((options_set_bool("matrix_rain", true)) == (ASCIICHAT_OK));
  const char *palettes[] = {".#", " .", "01", "░▒▓█"};
  for (const char *palette : palettes) {
    REQUIRE((options_set_int("render_mode", RENDER_MODE_FOREGROUND)) ==
            (ASCIICHAT_OK));
    REQUIRE((options_set_int("palette_type", PALETTE_CUSTOM)) ==
            (ASCIICHAT_OK));
    REQUIRE((options_set_string("palette_custom", palette)) == (ASCIICHAT_OK));
    char *rain = session_display_convert_to_ascii_reuse(display, image);
    asciichat_error_context_t error{};
    const bool has_error = errno_has(&error);
    INFO("palette=\"" << palette << "\" has_error=" << has_error
                      << " code=" << static_cast<int>(error.code) << " msg=\""
                      << error.context_message << "\"");
    REQUIRE((rain) != nullptr);
    session_display_release_ascii(display, rain);
  }
  REQUIRE((options_set_int("render_mode", RENDER_MODE_HALF_BLOCK)) ==
          (ASCIICHAT_OK));
  char *half = session_display_convert_to_ascii_reuse(display, image);
  asciichat_error_context_t error{};
  const bool has_error = errno_has(&error);
  INFO("half-block matrix has_error="
       << has_error << " code=" << static_cast<int>(error.code) << " msg=\""
       << error.context_message << "\"");
  REQUIRE((half) != nullptr);
  session_display_release_ascii(display, half);
}
