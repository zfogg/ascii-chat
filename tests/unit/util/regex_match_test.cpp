#include <ascii-chat/util/pcre2.h>
#include <catch2/catch_test_macros.hpp>

namespace {
struct RegexMatchFixture {
  pcre2_code *pattern = nullptr;
  pcre2_match_data *matches = nullptr;

  RegexMatchFixture() {
    try {
      int error = 0;
      PCRE2_SIZE offset = 0;
      pattern = pcre2_compile((PCRE2_SPTR) "(tone)", PCRE2_ZERO_TERMINATED, 0,
                              &error, &offset, NULL);
      REQUIRE((pattern) != nullptr);
      int result = pcre2_jit_compile(pattern, PCRE2_JIT_COMPLETE);
      REQUIRE((result == 0 || result == PCRE2_ERROR_JIT_BADOPTION));
      matches = pcre2_match_data_create_from_pattern(pattern, NULL);
      REQUIRE((matches) != nullptr);
    } catch (...) {
      release();
      throw;
    }
  }

  ~RegexMatchFixture() { release(); }

  void release() {
    pcre2_match_data_free(matches);
    pcre2_code_free(pattern);
  }
};
} // namespace

TEST_CASE_METHOD(
    RegexMatchFixture,
    "regex_match/successful_match_retains_capture_count_and_offsets",
    "[regex_match] [unit]") {
  REQUIRE((asciichat_pcre2_match(pattern, (PCRE2_SPTR) "tone", 4, 0, 0, matches,
                                 NULL)) == (2));
  PCRE2_SIZE *offsets = pcre2_get_ovector_pointer(matches);
  REQUIRE((offsets[0]) == (0));
  REQUIRE((offsets[1]) == (4));
  REQUIRE((offsets[2]) == (0));
  REQUIRE((offsets[3]) == (4));
}

TEST_CASE_METHOD(RegexMatchFixture, "regex_match/no_match_retains_native_error",
                 "[regex_match] [unit]") {
  REQUIRE((asciichat_pcre2_match(pattern, (PCRE2_SPTR) "silence", 7, 0, 0,
                                 matches, NULL)) == (PCRE2_ERROR_NOMATCH));
}

TEST_CASE_METHOD(RegexMatchFixture,
                 "regex_match/partial_mode_falls_back_when_not_jit_compiled",
                 "[regex_match] [unit]") {
  REQUIRE((asciichat_pcre2_match(pattern, (PCRE2_SPTR) "to", 2, 0,
                                 PCRE2_PARTIAL_HARD, matches, NULL)) ==
          (PCRE2_ERROR_PARTIAL));
}

TEST_CASE_METHOD(RegexMatchFixture,
                 "regex_match/nonzero_start_offset_is_forwarded",
                 "[regex_match] [unit]") {
  REQUIRE((asciichat_pcre2_match(pattern, (PCRE2_SPTR) "tone tone", 9, 5, 0,
                                 matches, NULL)) == (2));
  PCRE2_SIZE *offsets = pcre2_get_ovector_pointer(matches);
  REQUIRE((offsets[0]) == (5));
  REQUIRE((offsets[1]) == (9));
}
