#include <ascii-chat/ui/input.h>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/keyboard.h>
#include <locale.h>
#include <string.h>

#define ui_input_edit_key(buffer, capacity, length, cursor, key)               \
  ::ui_input_edit_key((buffer), (capacity), (length), (cursor),                \
                      static_cast<keyboard_key_t>(key))

TEST_CASE("text_edit/insertion_is_atomic_and_keeps_valid_utf8",
          "[text_edit] [unit]") {
  char text[16] = "a界b";
  size_t length = strlen(text), cursor = 1;
  REQUIRE((ui_input_insert(text, sizeof(text), &length, &cursor, "é😀")) ==
          (ASCIICHAT_OK));
  REQUIRE(std::strcmp((text), ("aé😀界b")) == 0);
  REQUIRE((cursor) == (7));
  REQUIRE((length) == (11));
  const char *bad[] = {"\x80", "\xc3", "\xc0\xaf", "\xed\xa0\x80",
                       "\xf4\x90\x80\x80"};
  for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
    REQUIRE((ui_input_insert(text, sizeof(text), &length, &cursor, bad[i])) ==
            (ERROR_INVALID_PARAM));
    REQUIRE(std::strcmp((text), ("aé😀界b")) == 0);
    REQUIRE((length) == (11));
    REQUIRE((cursor) == (7));
  }
  REQUIRE((ui_input_insert(text, 12, &length, &cursor, "é")) ==
          (ERROR_BUFFER_OVERFLOW));
  REQUIRE(std::strcmp((text), ("aé😀界b")) == 0);
  REQUIRE((ui_input_insert(text, sizeof(text), &length, &cursor, "")) ==
          (ASCIICHAT_OK));
}

TEST_CASE("text_edit/invalid_storage_and_mid_character_cursors_are_rejected",
          "[text_edit] [unit]") {
  char text[8] = "é";
  size_t length = 2, cursor = 1;
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_DELETE);
  REQUIRE(std::strcmp((text), ("é")) == 0);
  REQUIRE((ui_input_insert(text, sizeof(text), &length, &cursor, "x")) ==
          (ERROR_INVALID_PARAM));
  cursor = 2;
  REQUIRE((ui_input_insert(NULL, sizeof(text), &length, &cursor, "x")) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((ui_input_insert(text, sizeof(text), NULL, &cursor, "x")) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((ui_input_insert(text, sizeof(text), &length, NULL, "x")) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((ui_input_insert(text, sizeof(text), &length, &cursor, NULL)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((ui_input_insert(text, 2, &length, &cursor, "x")) ==
          (ERROR_INVALID_PARAM));
  cursor = 3;
  REQUIRE((ui_input_insert(text, sizeof(text), &length, &cursor, "x")) ==
          (ERROR_INVALID_PARAM));
  cursor = 0;
  length = 1;
  REQUIRE((ui_input_insert(text, sizeof(text), &length, &cursor, "x")) ==
          (ERROR_INVALID_PARAM));
  length = 2;
  text[0] = (char)0xc0;
  REQUIRE((ui_input_insert(text, sizeof(text), &length, &cursor, "x")) ==
          (ERROR_INVALID_PARAM));
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 'x');
  text[0] = (char)0xc3;
  ui_input_edit_key(NULL, sizeof(text), &length, &cursor, 'x');
  ui_input_edit_key(text, 0, &length, &cursor, 'x');
  ui_input_edit_key(text, sizeof(text), NULL, &cursor, 'x');
  ui_input_edit_key(text, sizeof(text), &length, NULL, 'x');
  ui_input_edit_key(text, 2, &length, &cursor, 'x');
  cursor = 3;
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 'x');
  cursor = 0;
  length = 1;
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 'x');
  REQUIRE(std::strcmp((text), ("é")) == 0);
}

TEST_CASE("text_edit/boundaries_word_operations_and_ignored_keys",
          "[text_edit] [unit]") {
  char text[64] = "é  界 😀";
  size_t length = strlen(text), cursor = length;
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_LEFT);
  REQUIRE((cursor) == (8));
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_RIGHT);
  REQUIRE((cursor) == (length));
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_RIGHT);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_DELETE);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_HOME);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_LEFT);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 8);
  REQUIRE((cursor) == (0));
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 23);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_CTRL_DELETE);
  REQUIRE(std::strcmp((text), ("界 😀")) == 0);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_END);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_CTRL_DELETE);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 23);
  REQUIRE(std::strcmp((text), ("界 ")) == 0);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 23);
  REQUIRE(std::strcmp((text), ("")) == 0);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_DELETE);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_RIGHT);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_UP);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 127);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 1);
  ui_input_edit_key(text, sizeof(text), &length, &cursor,
                    (keyboard_key_t)0x110000);
  ui_input_edit_key(text, sizeof(text), &length, &cursor,
                    (keyboard_key_t)(0x1f600));
  REQUIRE(std::strcmp((text), ("😀")) == 0);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, '\t');
  REQUIRE(std::strcmp((text), ("😀\t")) == 0);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 8);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 127);
  REQUIRE(std::strcmp((text), ("")) == 0);
}

TEST_CASE("text_edit/"
          "combining_marks_and_emoji_sequences_preserve_codepoint_boundaries",
          "[text_edit] [unit]") {
  char text[64] = "e\xcc\x81👩‍💻";
  size_t length = strlen(text), cursor = length;
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 127);
  REQUIRE(std::strcmp((text), ("e\xcc\x81👩‍")) == 0);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 127);
  REQUIRE(std::strcmp((text), ("e\xcc\x81👩")) == 0);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 127);
  ui_input_edit_key(text, sizeof(text), &length, &cursor, 127);
  REQUIRE(std::strcmp((text), ("e")) == 0);
}

TEST_CASE(
    "text_edit/word_deletion_uses_ascii_delimiters_in_every_available_locale",
    "[text_edit] [unit]") {
  const char *locales[] = {"C", "C.UTF-8", "en_US.ISO8859-1",
                           "fr_FR.ISO8859-1"};
  char original[128];
  SAFE_STRNCPY(original, setlocale(LC_CTYPE, NULL), sizeof(original));
  for (size_t i = 0; i < sizeof(locales) / sizeof(*locales); ++i) {
    if (!setlocale(LC_CTYPE, locales[i]))
      continue;
    char text[64] = "abcàdef tail";
    size_t length = strlen(text), cursor = length;
    ui_input_edit_key(text, sizeof(text), &length, &cursor, 23);
    REQUIRE(std::strcmp((text), ("abcàdef ")) == 0);
    ui_input_edit_key(text, sizeof(text), &length, &cursor, 23);
    REQUIRE(std::strcmp((text), ("")) == 0);
    REQUIRE((ui_input_insert(text, sizeof(text), &length, &cursor,
                             "abcàdef\t\n\r\v\f tail")) == (ASCIICHAT_OK));
    cursor = 0;
    ui_input_edit_key(text, sizeof(text), &length, &cursor, KEY_CTRL_DELETE);
    REQUIRE(std::strcmp((text), ("tail")) == 0);
    REQUIRE((cursor) == (0));
  }
  REQUIRE((setlocale(LC_CTYPE, original)) != nullptr);
}
