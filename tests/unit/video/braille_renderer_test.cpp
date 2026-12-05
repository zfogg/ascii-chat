#include <catch2/catch_test_macros.hpp>
#include <ascii-chat/common.h>
#include <ascii-chat/options/parsers.h>
#include <ascii-chat/options/runtime.h>
#include <ascii-chat/options/validation.h>
#include <initializer_list>
#include <ascii-chat/video/ascii/ascii.h>
#include <ascii-chat/video/ascii/palette.h>
#include <ascii-chat/video/ascii/render/render.h>
#include <ascii-chat/video/ascii/zalgo.h>
#include <bit>
#include <string.h>

TEST_CASE("Braille maps all 256 pixel masks to their Unicode codepoints", "[unit][braille]") {
  const palette_def_t *palette = get_builtin_palette(PALETTE_BRAILLE);
  REQUIRE(palette != nullptr);
  REQUIRE(palette->requires_utf8);
  REQUIRE(palette->length == 256);
  REQUIRE(strlen(palette->chars) == 768);

  constexpr unsigned dot_bits[] = {0, 3, 1, 4, 2, 5, 6, 7};
  rgb_pixel_t samples[8] = {};
  image_t image = {.w = 2, .h = 4, .pixels = samples};
  ascii_render_options_t options = {.kind = ASCII_RENDERER_BRAILLE, .color = ASCII_COLOR_NONE};
  for (unsigned mask = 0; mask < 256; ++mask) {
    CAPTURE(mask);
    for (size_t i = 0; i < 8; ++i) {
      const uint8_t value = (mask & (1u << dot_bits[i])) ? 255 : 0;
      samples[i] = {value, value, value};
    }
    const unsigned char expected[] = {0xe2, (unsigned char)(0xa0 | (mask >> 6)), (unsigned char)(0x80 | (mask & 63))};
    REQUIRE(memcmp(palette->chars + mask * 3, expected, sizeof(expected)) == 0);
    char *text = ascii_render_image(&image, &options);
    REQUIRE(text != nullptr);
    CHECK(strlen(text) == sizeof(expected));
    CHECK(memcmp(text, expected, sizeof(expected)) == 0);
    SAFE_FREE(text);
  }
}

TEST_CASE("Braille preserves the same dot geometry across styles and color depths", "[unit][braille]") {
  rgb_pixel_t samples[8] = {{255, 255, 255}, {}, {}, {255, 255, 255}, {}, {}, {}, {255, 255, 255}};
  image_t image = {.w = 2, .h = 4, .pixels = samples};

  for (auto color : {ASCII_COLOR_NONE, ASCII_COLOR_16, ASCII_COLOR_256, ASCII_COLOR_TRUE}) {
    for (auto mode : {RENDER_MODE_FOREGROUND, RENDER_MODE_BACKGROUND, RENDER_MODE_HALF_BLOCK}) {
      CAPTURE(color, mode);
      const ascii_render_options_t options = {.kind = ASCII_RENDERER_BRAILLE, .color = color, .background = mode == RENDER_MODE_BACKGROUND, .half_block = mode == RENDER_MODE_HALF_BLOCK};
      char *text = ascii_render_image(&image, &options);
      REQUIRE(text != nullptr);
      CHECK(strstr(text, "⢑") != nullptr);
      CHECK((strstr(text, "\x1b[") != nullptr) == (color != ASCII_COLOR_NONE));
      if (color == ASCII_COLOR_TRUE)
        CHECK((strstr(text, "\x1b[48;2;") != nullptr) == (mode != RENDER_MODE_FOREGROUND));
      SAFE_FREE(text);
    }
  }

  char *decorated = nullptr;
  REQUIRE(zalgo_apply("⢑", strlen("⢑"), 10, 128, &decorated) == ASCIICHAT_OK);
  REQUIRE(decorated != nullptr);
  CHECK(strncmp(decorated, "⢑", 3) == 0);
  CHECK(strlen(decorated) > 3);
  SAFE_FREE(decorated);
}

TEST_CASE("Braille selection resolves both names and requires UTF-8", "[unit][braille]") {
  palette_type_t palette = PALETTE_UNSET;
  REQUIRE(parse_palette_type("5", &palette, nullptr));
  CHECK(palette == PALETTE_BRAILLE);
  REQUIRE(parse_palette_type("6", &palette, nullptr));
  CHECK(palette == PALETTE_CUSTOM);

  options_t options = options_t_new();
  options.palette_type = PALETTE_BRAILLE;
  REQUIRE(resolve_render_palette(&options, false, true) == ASCIICHAT_OK);
  CHECK(options.renderer == ASCII_RENDERER_BRAILLE);
  options.force_utf8 = UTF8_SETTING_FALSE;
  CHECK(validate_glyph_palette(&options) == ERROR_USAGE);

  options.renderer = ASCII_RENDERER_LUMINANCE;
  options.renderer_explicit = true;
  CHECK(resolve_render_palette(&options, true, true) == ERROR_USAGE);

  options = options_t_new();
  options.renderer = ASCII_RENDERER_BRAILLE;
  options.renderer_explicit = true;
  REQUIRE(resolve_render_palette(&options, true, false) == ASCIICHAT_OK);
  CHECK(options.palette_type == PALETTE_BRAILLE);

  rgb_pixel_t pixels[8] = {};
  image_t image = {.w = 2, .h = 4, .pixels = pixels};
  terminal_capabilities_t caps = {};
  caps.palette_type = PALETTE_BRAILLE;
  CHECK(ascii_convert_with_buffers(&image, 1, 1, &caps, false, false, PALETTE_BRAILLE_CONTRACT, false, nullptr, nullptr) == nullptr);
}

TEST_CASE("Runtime Braille palette changes restore only automatic renderers", "[unit][braille]") {
  options_t current = options_t_new();
  options_t next = {};
  options_edit_t edit = {.name = "palette_type", .type = OPTIONS_VALUE_INT, .operation = OPTIONS_ASSIGN, .value = {.integer = PALETTE_BRAILLE}};
  const options_patch_t patch = {.edits = &edit, .count = 1, .expected_revision = OPTIONS_REVISION_ANY, .origin = OPTIONS_ORIGIN_LOCAL};

  for (ascii_renderer_t renderer : {ASCII_RENDERER_GLYPH, ASCII_RENDERER_LUMINANCE}) {
    CAPTURE(renderer);
    current = options_t_new();
    current.renderer = renderer;
    edit.value.integer = PALETTE_BRAILLE;
    REQUIRE(options_prepare_patch(&current, &patch, &next, false) == ASCIICHAT_OK);
    CHECK(next.renderer == ASCII_RENDERER_BRAILLE);
    CHECK_FALSE(next.renderer_explicit);

    current = next;
    edit.value.integer = PALETTE_STANDARD;
    REQUIRE(options_prepare_patch(&current, &patch, &next, false) == ASCIICHAT_OK);
    CHECK(next.renderer == renderer);
    CHECK_FALSE(next.renderer_explicit);
  }

  // Even selecting the default renderer explicitly gives it priority.
  current = options_t_new();
  edit.name = "renderer";
  edit.value.integer = ASCII_RENDERER_GLYPH;
  REQUIRE(options_prepare_patch(&current, &patch, &next, false) == ASCIICHAT_OK);
  REQUIRE(next.renderer_explicit);
  current = next;
  edit.name = "palette_type";
  edit.value.integer = PALETTE_BRAILLE;
  CHECK(options_prepare_patch(&current, &patch, &next, false) == ERROR_USAGE);

  // A renderer edit can supersede a previous automatic selection.
  current = options_t_new();
  REQUIRE(options_prepare_patch(&current, &patch, &next, false) == ASCIICHAT_OK);
  current = next;
  edit.name = "renderer";
  edit.value.integer = ASCII_RENDERER_LUMINANCE;
  REQUIRE(options_prepare_patch(&current, &patch, &next, false) == ASCIICHAT_OK);
  CHECK(next.renderer == ASCII_RENDERER_LUMINANCE);
  CHECK(next.palette_type == PALETTE_STANDARD);
  REQUIRE(next.renderer_explicit);

  current = next;
  edit.value.integer = ASCII_RENDERER_BRAILLE;
  REQUIRE(options_prepare_patch(&current, &patch, &next, false) == ASCIICHAT_OK);
  current = next;
  edit.name = "palette_type";
  edit.value.integer = PALETTE_STANDARD;
  CHECK(options_prepare_patch(&current, &patch, &next, false) == ERROR_USAGE);
}

TEST_CASE("Braille retains equi-luminant color edges on light and dark terminals", "[unit][braille]") {
  rgb_pixel_t samples[8];
  for (size_t i = 0; i < 8; ++i)
    samples[i] = i % 2 == 0 ? rgb_pixel_t{255, 0, 0} : rgb_pixel_t{0, 131, 0};
  image_t image = {.w = 2, .h = 4, .pixels = samples};
  ascii_render_options_t options = {.kind = ASCII_RENDERER_BRAILLE, .color = ASCII_COLOR_TRUE};
  for (bool light : {false, true}) {
    for (bool half_block : {false, true}) {
      CAPTURE(light, half_block);
      options.background = !half_block;
      options.half_block = half_block;
      options.light_terminal_background = light;
      char *text = ascii_render_image(&image, &options);
      REQUIRE(text != nullptr);
      CHECK(strstr(text, light ? "⢸" : "⡇") != nullptr);
      CHECK(strstr(text, light ? "\x1b[38;2;0;131;0m" : "\x1b[38;2;255;0;0m") != nullptr);
      CHECK(strstr(text, light ? "\x1b[48;2;255;0;0m" : "\x1b[48;2;0;131;0m") != nullptr);
      SAFE_FREE(text);
    }
  }
}

TEST_CASE("Braille monochrome inverts the same samples for a light terminal", "[unit][braille]") {
  rgb_pixel_t samples[8] = {{}, {255, 255, 255}, {255, 255, 255}, {255, 255, 255}, {255, 255, 255}, {255, 255, 255}, {255, 255, 255}, {255, 255, 255}};
  image_t image = {.w = 2, .h = 4, .pixels = samples};
  ascii_render_options_t options = {.kind = ASCII_RENDERER_BRAILLE, .color = ASCII_COLOR_NONE, .light_terminal_background = true};
  char *text = ascii_render_image(&image, &options);
  REQUIRE(text != nullptr);
  CHECK(strcmp(text, "⠁") == 0);
  SAFE_FREE(text);
  options.light_terminal_background = false;
  text = ascii_render_image(&image, &options);
  REQUIRE(text != nullptr);
  CHECK(strcmp(text, "⣾") == 0);
  SAFE_FREE(text);
}

TEST_CASE("Foreground Braille uses the full dot-density range for a grayscale ramp", "[unit][braille]") {
  constexpr unsigned columns = 72;
  rgb_pixel_t samples[columns * 8];
  for (unsigned row = 0; row < 4; ++row) {
    for (unsigned x = 0; x < columns * 2; ++x) {
      const uint8_t value = static_cast<uint8_t>((x / 2) * 255 / (columns - 1));
      samples[row * columns * 2 + x] = {value, value, value};
    }
  }
  image_t image = {.w = columns * 2, .h = 4, .pixels = samples};
  ascii_render_options_t options = {.kind = ASCII_RENDERER_BRAILLE, .color = ASCII_COLOR_TRUE};
  for (bool light : {false, true}) {
    CAPTURE(light);
    options.light_terminal_background = light;
    char *text = ascii_render_image(&image, &options);
    REQUIRE(text != nullptr);
    bool masks[256] = {};
    bool densities[9] = {};
    unsigned distinct = 0;
    for (const auto *bytes = reinterpret_cast<const unsigned char *>(text); *bytes; ++bytes) {
      if (*bytes != 0xe2 || bytes[1] < 0xa0 || bytes[1] > 0xa3)
        continue;
      const unsigned mask = ((bytes[1] & 3u) << 6) | (bytes[2] & 63u);
      distinct += !masks[mask];
      masks[mask] = true;
      densities[std::popcount(mask)] = true;
      bytes += 2;
    }
    SAFE_FREE(text);
    CHECK(distinct >= 22);
    for (unsigned i = 0; i < 9; ++i) {
      CAPTURE(i);
      CHECK(densities[i]);
    }
  }
}
