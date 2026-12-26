#include <ascii-chat/common.h>
#include <ascii-chat/font.h>
#include <ascii-chat/media/render/renderer.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/video/ascii/zalgo.h>
#include <catch2/catch_test_macros.hpp>
#include <string.h>
#include <string>

TEST_CASE("zalgo/respects_output_budget", "[zalgo] [unit]") {
  char *output = NULL;
  REQUIRE((zalgo_apply("@", 1, 10, SIZE_MAX, &output)) == (ASCIICHAT_OK));
  size_t exact_size = strlen(output);
  SAFE_FREE(output);
  REQUIRE((zalgo_apply("@", 1, 10, exact_size, &output)) == (ASCIICHAT_OK));
  SAFE_FREE(output);
  REQUIRE((zalgo_apply("@", 1, 10, exact_size - 1, &output)) != (ASCIICHAT_OK));
  REQUIRE((output) == nullptr);
  REQUIRE((zalgo_apply("abc", 3, 1, 2, &output)) != (ASCIICHAT_OK));
  REQUIRE((output) == nullptr);
}

TEST_CASE("zalgo/rejects_dense_frame_exceeding_presenter_budget",
          "[zalgo] [unit]") {
  size_t length = 1024 * 1024 - 1;
  char *input = SAFE_MALLOC(length + 1, char *);
  memset(input, '@', length);
  input[length] = '\0';
  char *output = NULL;
  REQUIRE((zalgo_apply(input, length, 10, UI_CONTROLLER_MAX_FRAME_BYTES - 7,
                       &output)) != (ASCIICHAT_OK));
  REQUIRE((output) == nullptr);
  SAFE_FREE(input);
}

TEST_CASE("zalgo/preserves_whitespace_unicode_and_controls", "[zalgo] [unit]") {
  const char *source = " \t\r\n\xc3\xa9\x1b[31m\x1b]0;title\a\x1b[0m";
  char *output = NULL;
  REQUIRE((zalgo_apply(source, strlen(source), 10, SIZE_MAX, &output)) ==
          (ASCIICHAT_OK));
  REQUIRE(std::strcmp((output), (source)) == 0);
  SAFE_FREE(output);
}

TEST_CASE("zalgo/expands_rep_before_decoration", "[zalgo] [unit]") {
  char *compressed = NULL, *plain = NULL;
  const char *source = "A\x1b[19b\n";
  const char *expanded = "AAAAAAAAAAAAAAAAAAAA\n";
  REQUIRE((zalgo_apply(source, strlen(source), 10, SIZE_MAX, &compressed)) ==
          (ASCIICHAT_OK));
  REQUIRE((zalgo_apply(expanded, strlen(expanded), 10, SIZE_MAX, &plain)) ==
          (ASCIICHAT_OK));
  REQUIRE(std::strcmp((compressed), (plain)) == 0);
  SAFE_FREE(compressed);
  SAFE_FREE(plain);
}

TEST_CASE("zalgo/rejects_invalid_levels", "[zalgo] [unit]") {
  char *output = NULL;
  REQUIRE((zalgo_apply("abc", 3, 0, SIZE_MAX, &output)) != (ASCIICHAT_OK));
  REQUIRE((output) == nullptr);
  REQUIRE((zalgo_apply("abc", 3, 11, SIZE_MAX, &output)) != (ASCIICHAT_OK));
  REQUIRE((output) == nullptr);
}

TEST_CASE("zalgo/rejects_unbounded_rep", "[zalgo] [unit]") {
  const char *source = "A\x1b[4294967295b";
  char *output = NULL;
  REQUIRE((zalgo_apply(source, strlen(source), 10, SIZE_MAX, &output)) !=
          (ASCIICHAT_OK));
  REQUIRE((output) == nullptr);
  source = "A\x1b[999999999999999999999b";
  REQUIRE((zalgo_apply(source, strlen(source), 10, SIZE_MAX, &output)) !=
          (ASCIICHAT_OK));
  REQUIRE((output) == nullptr);
}

TEST_CASE("zalgo/deterministic_bounded_and_increasing", "[zalgo] [unit]") {
  char input[1001];
  memset(input, '@', 1000);
  input[1000] = '\0';
  size_t previous = 1000;
  for (int level = 1; level <= 10; level++) {
    char *first = NULL, *second = NULL;
    REQUIRE((zalgo_apply(input, 1000, level, SIZE_MAX, &first)) ==
            (ASCIICHAT_OK));
    REQUIRE((zalgo_apply(input, 1000, level, SIZE_MAX, &second)) ==
            (ASCIICHAT_OK));
    REQUIRE(std::strcmp((first), (second)) == 0);
    size_t length = strlen(first);
    REQUIRE((length) >= (previous));
    REQUIRE((length) <= (21000));
    previous = length;
    size_t bases = 0, marks = 0;
    for (size_t i = 0; i < length; i++) {
      if (first[i] == '@') {
        REQUIRE((marks) <= (10));
        bases++;
        marks = 0;
      } else {
        REQUIRE(((unsigned char)first[i]) == (0xcc));
        REQUIRE((++i) < (length));
        REQUIRE(((unsigned char)first[i]) >= (0x80));
        REQUIRE(((unsigned char)first[i]) <= (0xbf));
        marks++;
      }
    }
    REQUIRE((bases) == (1000));
    REQUIRE((marks) <= (10));
    SAFE_FREE(first);
    SAFE_FREE(second);
  }
}

TEST_CASE("zalgo/animated_field_changes_on_a_static_truecolor_frame",
          "[zalgo] [unit]") {
  std::string plain;
  const std::string row =
      "\x1b[38;2;70;210;180m@" + std::string(79, '@') + "\x1b[0m\r\n";
  for (unsigned i = 0; i < 24; i++)
    plain += row;

  char *first = nullptr, *nearby = nullptr, *later = nullptr;
  REQUIRE(zalgo_apply_animated(plain.data(), plain.size(), 8, SIZE_MAX, 0,
                               &first) == ASCIICHAT_OK);
  REQUIRE(zalgo_apply_animated(plain.data(), plain.size(), 8, SIZE_MAX,
                               20'000'000, &nearby) == ASCIICHAT_OK);
  REQUIRE(zalgo_apply_animated(plain.data(), plain.size(), 8, SIZE_MAX,
                               2'000'000'000, &later) == ASCIICHAT_OK);
  CHECK(std::strcmp(first, later) != 0);

  // Removing marks byte-for-byte recovers the exact colors, glyphs and layout.
  for (const char *frame : {first, nearby, later}) {
    std::string undecorated;
    for (size_t i = 0; frame[i]; i++) {
      if ((unsigned char)frame[i] == 0xcc)
        i++;
      else
        undecorated += frame[i];
    }
    CHECK(undecorated == plain);
  }

  // Compare the full mark sequences at each cell, independent of byte position.
  auto changed_cells = [](const char *a, const char *b) {
    unsigned changed = 0;
    for (; *a && *b; a++, b++) {
      if (*a != '@')
        continue;
      std::string marks_a, marks_b;
      while ((unsigned char)a[1] == 0xcc) {
        marks_a.append(a + 1, 2);
        a += 2;
      }
      while ((unsigned char)b[1] == 0xcc) {
        marks_b.append(b + 1, 2);
        b += 2;
      }
      changed += marks_a != marks_b;
    }
    return changed;
  };
  CHECK(changed_cells(first, nearby) < changed_cells(first, later));
  SAFE_FREE(first);
  SAFE_FREE(nearby);
  SAFE_FREE(later);
}

TEST_CASE("zalgo/raster_levels_are_distinct_and_disable_restores_frame",
          "[zalgo] [unit]") {
  term_renderer_config_t cfg = {.cols = 80,
                                .rows = 24,
                                .font_size_pt = 12.0,
                                .theme = TERM_RENDERER_THEME_DARK,
                                .font_data = g_font_default,
                                .font_data_size = g_font_default_size};
  terminal_renderer_t *renderer = NULL;
  REQUIRE((term_renderer_create(&cfg, &renderer)) == (ASCIICHAT_OK));
  std::string frame = "\x1b[0m\x1b[H\x1b[38;2;200;150;250m";
  for (unsigned i = 0; i < 24; i++) {
    if (i)
      frame += "\r\n";
    frame += std::string(80, '@');
  }
  REQUIRE(term_renderer_feed(renderer, frame.data(), frame.size()) ==
          ASCIICHAT_OK);
  size_t bytes =
      (size_t)term_renderer_pitch(renderer) * term_renderer_height_px(renderer);
  uint8_t *baseline = SAFE_MALLOC(bytes, uint8_t *);
  uint8_t *previous = SAFE_MALLOC(bytes, uint8_t *);
  memcpy(baseline, term_renderer_pixels(renderer), bytes);
  memcpy(previous, baseline, bytes);
  for (int level = 1; level <= 10; level++) {
    REQUIRE((term_renderer_set_zalgo(renderer, level)) == (ASCIICHAT_OK));
    REQUIRE((term_renderer_feed(renderer, frame.data(), frame.size())) ==
            (ASCIICHAT_OK));
    REQUIRE((memcmp(previous, term_renderer_pixels(renderer), bytes)) != (0));
    memcpy(previous, term_renderer_pixels(renderer), bytes);
  }
  REQUIRE((term_renderer_set_zalgo(renderer, 11)) != (ASCIICHAT_OK));
  REQUIRE((term_renderer_set_zalgo(renderer, 0)) == (ASCIICHAT_OK));
  REQUIRE((term_renderer_feed(renderer, frame.data(), frame.size())) ==
          (ASCIICHAT_OK));
  REQUIRE((memcmp(baseline, term_renderer_pixels(renderer), bytes)) == (0));
  term_renderer_destroy(renderer);
  SAFE_FREE(baseline);
  SAFE_FREE(previous);
}
