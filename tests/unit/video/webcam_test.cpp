#include <ascii-chat/media/source.h>
#include <ascii-chat/video/anim/test_pattern.h>
#include <ascii-chat/video/terminal/ansi.h>
#include <catch2/catch_test_macros.hpp>
#include <math.h>
#include <string.h>
TEST_CASE("webcam/test_pattern_deterministic_and_independent",
          "[webcam] [unit]") {
  test_pattern_t *a = NULL, *b = NULL;
  CLEAR_ERRNO();
  REQUIRE((test_pattern_create(320, 240, &a)) == (ASCIICHAT_OK));
  REQUIRE((GET_ERRNO()) == (ASCIICHAT_OK));
  REQUIRE((test_pattern_create(320, 240, &b)) == (ASCIICHAT_OK));
  for (int index = 0; index < 2; index++) {
    REQUIRE((test_pattern_render(a, index, 2000, false)) == (ASCIICHAT_OK));
    REQUIRE((test_pattern_render(b, index, 2000, false)) == (ASCIICHAT_OK));
    image_t *ia = test_pattern_image(a), *ib = test_pattern_image(b);
    REQUIRE((ia->pixels) != (ib->pixels));
    REQUIRE((memcmp(ia->pixels, ib->pixels, 320 * 240 * sizeof(rgb_pixel_t))) ==
            (0));
    REQUIRE((test_pattern_render(b, index, 2500, false)) == (ASCIICHAT_OK));
    REQUIRE((memcmp(ia->pixels, ib->pixels, 320 * 240 * sizeof(rgb_pixel_t))) !=
            (0));
  }
  test_pattern_destroy(a);
  test_pattern_destroy(b);
}

TEST_CASE("webcam/test_pattern_resize_and_invalid_input", "[webcam] [unit]") {
  test_pattern_t *p = NULL;
  REQUIRE((test_pattern_create(1, 1, &p)) == (ASCIICHAT_OK));
  for (int index = 0; index < 2; index++)
    REQUIRE((test_pattern_render(p, index, 0, false)) == (ASCIICHAT_OK));
  REQUIRE((test_pattern_resize(p, 80, 48)) == (ASCIICHAT_OK));
  image_t *image = test_pattern_image(p);
  REQUIRE((test_pattern_resize(p, 80, 48)) == (ASCIICHAT_OK));
  REQUIRE((test_pattern_image(p)) == (image));
  REQUIRE((test_pattern_render(p, 2, 0, false)) != (ASCIICHAT_OK));
  REQUIRE((test_pattern_render(p, 0, NAN, false)) != (ASCIICHAT_OK));
  REQUIRE((test_pattern_render(p, 0, -1, false)) != (ASCIICHAT_OK));
  REQUIRE((test_pattern_resize(p, 0, 48)) != (ASCIICHAT_OK));
  test_pattern_destroy(p);
  test_pattern_destroy(NULL);
}

TEST_CASE("webcam/test_pattern_circle_wraps_and_cadence_is_opt_in",
          "[webcam] [unit]") {
  test_pattern_t *p = NULL;
  REQUIRE((test_pattern_create(800, 400, &p)) == (ASCIICHAT_OK));
  REQUIRE((test_pattern_render(p, 1, 2000, false)) == (ASCIICHAT_OK));
  image_t *image = test_pattern_image(p);
  rgb_pixel_t center = image->pixels[200 * 800 + 400];
  REQUIRE((center.r) == (255));
  REQUIRE((center.g) == (255));
  REQUIRE((center.b) == (255));
  REQUIRE((test_pattern_render(p, 1, 0, false)) == (ASCIICHAT_OK));
  rgb_pixel_t edge = image->pixels[200 * 800 + 799];
  REQUIRE((edge.r != 255 || edge.g != 255 || edge.b != 255));
  REQUIRE((test_pattern_render(p, 1, 0, true)) == (ASCIICHAT_OK));
  int marker = 400 / 16;
  int marker_left = (800 - marker) / 2;
  int marker_top = (400 - marker) / 2;
  for (int y = marker_top; y < marker_top + marker; y++)
    for (int x = marker_left; x < marker_left + marker; x++) {
      rgb_pixel_t px = image->pixels[y * 800 + x];
      REQUIRE((px.r) == (0));
      REQUIRE((px.g) == (0));
      REQUIRE((px.b) == (0));
    }
  REQUIRE((test_pattern_render(p, 1, 1000.0 / 60.0, true)) == (ASCIICHAT_OK));
  rgb_pixel_t bit0 = image->pixels[marker_top * 800 + marker_left];
  REQUIRE((bit0.r) == (255));
  REQUIRE((bit0.g) == (255));
  REQUIRE((bit0.b) == (255));
  test_pattern_destroy(p);
}

TEST_CASE("webcam/palette_round_trip_and_endpoints", "[webcam] [unit]") {
  for (int i = 16; i < 256; i++) {
    uint8_t r, g, b, rr, gg, bb;
    get_256color_rgb((uint8_t)i, &r, &g, &b);
    get_256color_rgb(rgb_to_256color(r, g, b), &rr, &gg, &bb);
    REQUIRE((r) == (rr));
    REQUIRE((g) == (gg));
    REQUIRE((b) == (bb));
  }
  REQUIRE((rgb_to_256color(0, 0, 0)) == (16));
  REQUIRE((rgb_to_256color(255, 255, 255)) == (231));
  for (int i = 0; i < 16; i++) {
    uint8_t r, g, b;
    get_16color_rgb((uint8_t)i, &r, &g, &b);
    REQUIRE((rgb_to_16color(r, g, b)) == (i));
  }
}
