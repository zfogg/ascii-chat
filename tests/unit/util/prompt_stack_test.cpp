#include <catch2/catch_test_macros.hpp>

#include <ascii-chat/log/log.h>
#include <ascii-chat/util/env.h>
#include <libplatform/system.h>
#include <string.h>

namespace {
struct PromptStackFixture {
  PromptStackFixture() {
    log_init(NULL, LOG_ERROR, false, false);
    platform_unsetenv("ASCII_CHAT_QUESTION_PROMPT_RESPONSE");
  }
  ~PromptStackFixture() {
    platform_unsetenv("ASCII_CHAT_QUESTION_PROMPT_RESPONSE");
    log_destroy();
  }
};
} // namespace

TEST_CASE_METHOD(
    PromptStackFixture,
    "prompt_stack/escaped_delimiters_and_backslashes_survive_fifo_consumption",
    "[prompt_stack] [unit]") {
  REQUIRE(platform_setenv("ASCII_CHAT_QUESTION_PROMPT_RESPONSE",
                          "pass\\;word;path\\\\file;yes;") == 0);
  REQUIRE(env_validate_prompt_response_format());
  char response[256];
  const char *expected[] = {"pass;word", "path\\file", "yes"};
  for (size_t i = 0; i < 3; ++i) {
    REQUIRE(env_has_prompt_response());
    REQUIRE(env_pop_prompt_response(response, sizeof(response)));
    REQUIRE(strcmp(response, expected[i]) == 0);
  }
  REQUIRE_FALSE(env_has_prompt_response());
  REQUIRE_FALSE(env_pop_prompt_response(response, sizeof(response)));
  REQUIRE(env_validate_prompt_response_format());
}

TEST_CASE_METHOD(
    PromptStackFixture,
    "prompt_stack/short_buffers_leave_the_response_available_for_retry",
    "[prompt_stack] [unit]") {
  char response[256] = "unchanged";
  const char *values[] = {"long-response", "long-response;next"};
  for (size_t i = 0; i < 2; ++i) {
    REQUIRE(platform_setenv("ASCII_CHAT_QUESTION_PROMPT_RESPONSE", values[i]) ==
            0);
    REQUIRE_FALSE(env_pop_prompt_response(NULL, sizeof(response)));
    REQUIRE_FALSE(env_pop_prompt_response(response, 1));
    REQUIRE_FALSE(env_pop_prompt_response(response, 4));
    REQUIRE(strcmp(response, "unchanged") == 0);
    REQUIRE(strcmp(SAFE_GETENV("ASCII_CHAT_QUESTION_PROMPT_RESPONSE"),
                   values[i]) == 0);
    REQUIRE(env_pop_prompt_response(response, sizeof(response)));
    REQUIRE(strcmp(response, "long-response") == 0);
    strcpy(response, "unchanged");
  }
}

TEST_CASE_METHOD(
    PromptStackFixture,
    "prompt_stack/format_validation_rejects_empty_segments_and_accepts_literal_"
    "escapes",
    "[prompt_stack] [unit]") {
  const char *invalid[] = {";", ";yes", "yes;;no", ";;"};
  for (size_t i = 0; i < 4; ++i) {
    INFO(invalid[i]);
    REQUIRE(platform_setenv("ASCII_CHAT_QUESTION_PROMPT_RESPONSE",
                            invalid[i]) == 0);
    REQUIRE_FALSE(env_validate_prompt_response_format());
  }
  char response[32];
  REQUIRE_FALSE(env_has_prompt_response());
  REQUIRE_FALSE(env_pop_prompt_response(response, sizeof(response)));
  const char *valid[] = {"",       "yes",          "yes;no",    "yes;",
                         "\\;;no", "path\\\\file", "trailing\\"};
  for (size_t i = 0; i < 7; ++i) {
    INFO(valid[i]);
    REQUIRE(platform_setenv("ASCII_CHAT_QUESTION_PROMPT_RESPONSE", valid[i]) ==
            0);
    REQUIRE(env_validate_prompt_response_format());
  }
  REQUIRE(env_pop_prompt_response(response, sizeof(response)));
  REQUIRE(strcmp(response, "trailing\\") == 0);
}
