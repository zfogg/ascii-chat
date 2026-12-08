/**
 * @file
 * @ingroup util
 * @brief 🔑 Password prompting utilities with secure input and formatting
 */

#include <ascii-chat/common/buffer_sizes.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/password.h>
#include <ascii-chat/util/utf8.h>
#include <libplatform/question.h>

#include <string.h>
#include <utf8proc.h>

bool password_has_valid_composition(bool upper, bool lower, bool digit,
                                    bool special, bool only_digits_and_special,
                                    size_t distinct_digits, size_t distinct_special) {
  const int classes = (int)upper + (int)lower + (int)digit + (int)special;
  return classes >= 3 ||
         (classes == 2 && digit && special && only_digits_and_special &&
          distinct_digits >= 4 && distinct_special >= 4);
}

static void record_distinct(utf8proc_int32_t set[4], size_t *count, utf8proc_int32_t cp) {
  if (*count == 4)
    return;
  for (size_t i = 0; i < *count; ++i) {
    if (set[i] == cp)
      return;
  }
  set[(*count)++] = cp;
}

password_policy_result_t password_validate(const char *password, size_t length) {
  if (!password)
    return PASSWORD_POLICY_UTF8;
  if (length > PASSWORD_POLICY_MAX_BYTES)
    return PASSWORD_POLICY_LENGTH;

  bool upper = false, lower = false, only_digits_and_special = true;
  utf8proc_int32_t digits[4], specials[4];
  size_t codepoints = 0, digit_count = 0, special_count = 0;
  for (size_t offset = 0; offset < length; ++codepoints) {
    utf8proc_int32_t cp;
    utf8proc_ssize_t size = utf8proc_iterate(
        (const utf8proc_uint8_t *)password + offset,
        (utf8proc_ssize_t)(length - offset), &cp);
    if (size <= 0)
      return PASSWORD_POLICY_UTF8;
    offset += (size_t)size;
    const utf8proc_category_t category = utf8proc_category(cp);
    if (category == UTF8PROC_CATEGORY_CC || category == UTF8PROC_CATEGORY_CF ||
        (category >= UTF8PROC_CATEGORY_ZS && category <= UTF8PROC_CATEGORY_ZP))
      return PASSWORD_POLICY_FORBIDDEN;
    const bool digit = category == UTF8PROC_CATEGORY_ND;
    const bool special = category >= UTF8PROC_CATEGORY_PC && category <= UTF8PROC_CATEGORY_SO;
    upper |= category == UTF8PROC_CATEGORY_LU;
    lower |= category == UTF8PROC_CATEGORY_LL;
    only_digits_and_special &= digit || special;
    if (digit)
      record_distinct(digits, &digit_count, cp);
    if (special)
      record_distinct(specials, &special_count, cp);
  }
  const bool composition = password_has_valid_composition(
      upper, lower, digit_count > 0, special_count > 0, only_digits_and_special, digit_count, special_count);

  if (codepoints < 12 || codepoints > 256)
    return PASSWORD_POLICY_LENGTH;
  return composition ? PASSWORD_POLICY_OK : PASSWORD_POLICY_COMPOSITION;
}

const char *password_policy_message(password_policy_result_t result) {
  switch (result) {
  case PASSWORD_POLICY_OK:
    return "Password meets the policy";
  case PASSWORD_POLICY_UTF8:
    return "Password must be well-formed UTF-8";
  case PASSWORD_POLICY_FORBIDDEN:
    return "Password cannot contain NUL, control characters or whitespace";
  case PASSWORD_POLICY_LENGTH:
    return "Password must contain 12 to 256 Unicode code points";
  case PASSWORD_POLICY_COMPOSITION:
    return "Password must use at least three of uppercase letters, lowercase letters, decimal digits, and punctuation or symbols. A digits-and-symbols-only password needs four distinct digits and four distinct punctuation characters or symbols";
  }
  return "Invalid password";
}

int prompt_password(const char *prompt, char *password, size_t max_len) {
  if (!prompt || !password || max_len < 2) {
    return -1;
  }

  // The prompt renderer owns its header and masked input as one snapshot.
  int result =
      platform_prompt_question(prompt, password, max_len, PROMPT_OPTS_PASSWORD);

  // Validate password is valid UTF-8 (should always succeed since
  // platform_prompt_question handles it)
  if (result == 0 && !utf8_is_valid(password)) {
    log_warn(
        "Password contains invalid UTF-8 sequence, input may be corrupted");
  }

  return result;
}

int prompt_password_simple(const char *prompt, char *password, size_t max_len) {
  return prompt_password_simple_kind(prompt, password, max_len,
                                     UI_PROMPT_PASSWORD);
}

int prompt_password_simple_kind(const char *prompt, char *password,
                                size_t max_len, ui_prompt_kind_t kind) {
  if (!prompt || !password || max_len < 2) {
    return -1;
  }

  // Build prompt with colon suffix, using byte-length for memcpy
  char full_prompt[BUFFER_SIZE_SMALL];
  size_t prompt_byte_len = strlen(prompt);
  if (prompt_byte_len >= sizeof(full_prompt) - 2) {
    prompt_byte_len = sizeof(full_prompt) - 3;
  }
  memcpy(full_prompt, prompt, prompt_byte_len);
  full_prompt[prompt_byte_len] = ':';
  full_prompt[prompt_byte_len + 1] = '\0';

  // Prompt for password with asterisk masking, same line
  prompt_opts_t opts = PROMPT_OPTS_PASSWORD;
  opts.kind = kind;
  int result = platform_prompt_question(full_prompt, password, max_len, opts);

  // Validate password is valid UTF-8 (should always succeed since
  // platform_prompt_question handles it)
  if (result == 0 && !utf8_is_valid(password)) {
    log_warn(
        "Password contains invalid UTF-8 sequence, input may be corrupted");
  }

  return result;
}
