#include <ascii-chat/common.h>
#include <ascii-chat/options/parsers.h>
#include <ascii-chat/options/validation.h>
#include <ascii-chat/video/ascii/palette.h>
#include <ascii-chat/video/ascii/render/render.h>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <initializer_list>
#include <string.h>

TEST_CASE("Braille has a nine-tone ramp and a separate glyph palette",
          "[unit][braille]") {
  const palette_def_t *palette = get_builtin_palette(PALETTE_BRAILLE);
  REQUIRE(palette != nullptr);
  CHECK(palette->requires_utf8);
  REQUIRE(palette->length == 9);
  REQUIRE(strlen(palette->chars) == 27);
  const auto *bytes = reinterpret_cast<const unsigned char *>(palette->chars);
  for (unsigned i = 0; i <= 8; ++i) {
    const auto *glyph = bytes + 3 * i;
    CHECK(glyph[0] == 0xe2);
    const unsigned mask = ((glyph[1] & 3u) << 6) | (glyph[2] & 63u);
    CHECK(std::popcount(mask) == static_cast<int>(i));
  }
  CHECK(strlen(PALETTE_CHARS_BRAILLE_GLYPH) == 249);
  CHECK(ascii_render_palette_supported(ASCII_RENDERER_GLYPH,
                                       PALETTE_CHARS_BRAILLE_GLYPH));
  CHECK(ascii_render_palette_supported(ASCII_RENDERER_GLYPH, "⢀"));
}

TEST_CASE("Both renderers accept the named Braille palette and require UTF-8",
          "[unit][braille]") {
  palette_type_t palette = PALETTE_UNSET;
  REQUIRE(parse_palette_type("5", &palette, nullptr));
  CHECK(palette == PALETTE_BRAILLE);
  REQUIRE(parse_palette_type("6", &palette, nullptr));
  CHECK(palette == PALETTE_CUSTOM);
  for (const auto renderer : {ASCII_RENDERER_GLYPH, ASCII_RENDERER_LUMINANCE}) {
    options_t options = options_t_new();
    options.palette_type = PALETTE_BRAILLE;
    options.palette_explicit = true;
    options.renderer = renderer;
    CHECK(validate_glyph_palette(&options) == ASCIICHAT_OK);
    options.force_utf8 = UTF8_SETTING_FALSE;
    CHECK(validate_glyph_palette(&options) == ERROR_USAGE);
  }
}

TEST_CASE("Glyph shape matching distinguishes the two Braille dot columns",
          "[unit][braille]") {
  rgb_pixel_t pixels[64] = {};
  image_t image = {.w = 8, .h = 8, .pixels = pixels};
  auto render_side = [&](unsigned side) {
    for (unsigned i = 0; i < 64; ++i) {
      const uint8_t value = (i % 8) / 4 == side ? 255 : 0;
      pixels[i] = {value, value, value};
    }
    const ascii_render_options_t options = {
        .kind = ASCII_RENDERER_GLYPH,
        .color = ASCII_COLOR_NONE,
        .palette = PALETTE_CHARS_BRAILLE_GLYPH,
        .backend = &simd_cells_scalar,
        .background = false,
        .dither = false,
    };
    return ascii_render_image(&image, &options);
  };
  char *left = render_side(0);
  char *right = render_side(1);
  REQUIRE(left != nullptr);
  REQUIRE(right != nullptr);
  CHECK(strlen(left) == 3);
  CHECK(strlen(right) == 3);
  CHECK(strcmp(left, right) != 0);
  SAFE_FREE(left);
  SAFE_FREE(right);
}
