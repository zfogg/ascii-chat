/**
 * @file
 * @ingroup util
 * @brief 🔑 Password prompting utilities with secure input and formatting
 */

#include <ascii-chat/common.h>
#include <ascii-chat/common/buffer_sizes.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/password.h>
#include <ascii-chat/util/utf8.h>
#include <libplatform/filesystem.h>
#include <libplatform/question.h>
#include <libplatform/system.h>

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <utf8proc.h>

bool password_has_valid_composition(bool upper, bool lower, bool digit,
                                    bool special, bool only_digits_and_special,
                                    size_t distinct_digits,
                                    size_t distinct_special) {
  const int classes = (int)upper + (int)lower + (int)digit + (int)special;
  return classes >= 3 ||
         (classes == 2 && digit && special && only_digits_and_special &&
          distinct_digits >= 4 && distinct_special >= 4);
}

static void record_distinct(utf8proc_int32_t set[4], size_t *count,
                            utf8proc_int32_t cp) {
  if (*count == 4)
    return;
  for (size_t i = 0; i < *count; ++i) {
    if (set[i] == cp)
      return;
  }
  set[(*count)++] = cp;
}

password_policy_result_t password_validate(const char *password,
                                           size_t length) {
  if (!password)
    return PASSWORD_POLICY_UTF8;
  if (length > PASSWORD_POLICY_MAX_BYTES)
    return PASSWORD_POLICY_LENGTH;

  bool upper = false, lower = false, only_digits_and_special = true;
  utf8proc_int32_t digits[4], specials[4];
  size_t codepoints = 0, digit_count = 0, special_count = 0;
  for (size_t offset = 0; offset < length; ++codepoints) {
    utf8proc_int32_t cp;
    utf8proc_ssize_t size =
        utf8proc_iterate((const utf8proc_uint8_t *)password + offset,
                         (utf8proc_ssize_t)(length - offset), &cp);
    if (size <= 0)
      return PASSWORD_POLICY_UTF8;
    offset += (size_t)size;
    const utf8proc_category_t category = utf8proc_category(cp);
    if (category == UTF8PROC_CATEGORY_CC || category == UTF8PROC_CATEGORY_CF ||
        (category >= UTF8PROC_CATEGORY_ZS && category <= UTF8PROC_CATEGORY_ZP))
      return PASSWORD_POLICY_FORBIDDEN;
    const bool digit = category == UTF8PROC_CATEGORY_ND;
    const bool special =
        category >= UTF8PROC_CATEGORY_PC && category <= UTF8PROC_CATEGORY_SO;
    upper = upper || category == UTF8PROC_CATEGORY_LU;
    lower = lower || category == UTF8PROC_CATEGORY_LL;
    only_digits_and_special = only_digits_and_special && (digit || special);
    if (digit)
      record_distinct(digits, &digit_count, cp);
    if (special)
      record_distinct(specials, &special_count, cp);
  }
  const bool composition = password_has_valid_composition(
      upper, lower, digit_count > 0, special_count > 0, only_digits_and_special,
      digit_count, special_count);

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
    return "Password must use at least three of uppercase letters, lowercase "
           "letters, decimal digits, and punctuation or symbols. A "
           "digits-and-symbols-only password needs four distinct digits and "
           "four distinct punctuation characters or symbols";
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

  return result == 0 ? 0 : -1;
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

  return result == 0 ? 0 : -1;
}

/**
 * Validate password (8-256 characters, no null bytes)
 * Returns 0 on success, -1 on error
 */
int validate_opt_password(const char *value_str, char *error_msg,
                          size_t error_msg_size) {
  if (!value_str) {
    if (error_msg) {
      SAFE_SNPRINTF(error_msg, error_msg_size, "Password value is required");
    }
    return -1;
  }

  size_t len = strlen(value_str);
  if (len < 8) {
    if (error_msg) {
      SAFE_SNPRINTF(
          error_msg, error_msg_size,
          "Password too short (%zu chars). Must be at least 8 characters.",
          len);
    }
    return -1;
  }
  if (len > PASSWORD_MAX_BYTES) {
    if (error_msg) {
      SAFE_SNPRINTF(
          error_msg, error_msg_size,
          "Password too long (%zu chars). Must be at most 256 characters.",
          len);
    }
    return -1;
  }

  if (!utf8_is_valid(value_str)) {
    if (error_msg)
      SAFE_SNPRINTF(error_msg, error_msg_size, "Password must be valid UTF-8");
    return -1;
  }

  return 0;
}

asciichat_error_t secret_resolve_value(const char *input, char *output,
                                       size_t capacity, bool password_policy) {
  if (!input || !output || !capacity)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing secret storage");
  struct stat info;
  char contents[PASSWORD_MAX_LEN] = {0};
  const char *candidate = input;
  asciichat_error_t result = ASCIICHAT_OK;

  if (stat(input, &info) == 0) {
    FILE *file = S_ISREG(info.st_mode)
                     ? platform_fopen("secret_file", input, "rb")
                     : NULL;
    if (!file)
      return SET_ERRNO(ERROR_CONFIG, "Cannot open secret file for reading");
    size_t length = fread(contents, 1, sizeof(contents), file);
    const bool valid = !ferror(file) && length < sizeof(contents) &&
                       !memchr(contents, '\0', length);
    fclose(file);
    if (!valid) {
      result = SET_ERRNO(ERROR_CONFIG,
                         "Secret file must contain a short text value");
      goto cleanup;
    }
    if (length && contents[length - 1] == '\n') {
      --length;
      if (length && contents[length - 1] == '\r')
        --length;
    }
    contents[length] = '\0';
    candidate = contents;
  } else if (errno == EACCES || errno == EPERM) {
    return SET_ERRNO(ERROR_CONFIG, "Cannot access secret file");
  }

  char error[BUFFER_SIZE_SMALL] = {0};
  size_t length = strlen(candidate);
  if (password_policy &&
      validate_opt_password(candidate, error, sizeof(error)) != 0)
    result = SET_ERRNO(ERROR_CONFIG, "%s", error);
  else if (!length || !utf8_is_valid(candidate))
    result = SET_ERRNO(ERROR_CONFIG, "Secret must be nonempty UTF-8 text");
  else if (length >= capacity)
    result = SET_ERRNO(ERROR_CONFIG, "Secret exceeds the supported length");
  else if (candidate != output)
    memcpy(output, candidate, length + 1);

cleanup:
  platform_memset(contents, sizeof(contents), 0, sizeof(contents));
  return result;
}
