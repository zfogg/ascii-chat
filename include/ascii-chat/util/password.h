/**
 * @file
 * @ingroup util
 */

/**
 * @brief Password prompting utilities with secure input and formatting
 * @addtogroup util
 * @{
 *
 * Provides high-level password prompting functionality built on top of the
 * platform question API. Includes formatting with visual separators and
 * consistent user experience across the application.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date December 2025
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <libplatform/question.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Buffer size for password input
 *
 * Passwords are limited to 256 characters per validate_opt_password().
 * Adding space for null terminator and some margin.
 */
#define PASSWORD_MAX_BYTES 256
#define PASSWORD_MAX_LEN (PASSWORD_MAX_BYTES + 4)

/** Validate an 8–256 byte UTF-8 password, returning 0 on success. */
int validate_opt_password(const char *value, char *error, size_t error_size);

/** Resolve an existing file in place, or validate the value as a literal. */
asciichat_error_t secret_resolve_value(const char *input, char *output,
                                       size_t capacity, bool password_policy);

/** Maximum encoded size for a 256-code-point password. */
#define PASSWORD_POLICY_MAX_BYTES 1024

typedef enum {
  PASSWORD_POLICY_OK,
  PASSWORD_POLICY_UTF8,
  PASSWORD_POLICY_FORBIDDEN,
  PASSWORD_POLICY_LENGTH,
  PASSWORD_POLICY_COMPOSITION,
} password_policy_result_t;

/** Evaluate the four-class rule and the digit/symbol-only exception. */
ASCIICHAT_API bool password_has_valid_composition(bool upper, bool lower,
                                                  bool digit, bool special,
                                                  bool only_digits_and_special,
                                                  size_t distinct_digits,
                                                  size_t distinct_special);

/** Validate exactly length bytes of UTF-8 without modifying the input. */
ASCIICHAT_API password_policy_result_t password_validate(const char *password,
                                                         size_t length);

/** Return a fixed, secret-free diagnostic for a validation result. */
ASCIICHAT_API const char *
password_policy_message(password_policy_result_t result);

/**
 * @brief Prompt the user for a password with secure input
 * @param prompt The prompt message to display
 * @param password Buffer to store the entered password
 * @param max_len Maximum length of the password buffer (including null
 * terminator)
 * @return 0 on success, -1 on failure or user cancellation
 *
 * Displays a formatted password prompt with visual separators:
 * ```
 * ========================================
 * <prompt>
 * ========================================
 * > ********
 * ========================================
 * ```
 *
 * Input is masked with asterisks and echo is disabled for security.
 *
 * @note Returns -1 if stdin is not a TTY (non-interactive mode).
 * @note Acquires terminal lock during prompting.
 *
 * @ingroup util
 */
int prompt_password(const char *prompt, char *password, size_t max_len);

/**
 * @brief Prompt the user for a password with simple formatting
 * @param prompt The prompt message to display (shown inline)
 * @param password Buffer to store the entered password
 * @param max_len Maximum length of the password buffer (including null
 * terminator)
 * @return 0 on success, -1 on failure or user cancellation
 *
 * Displays a simple inline password prompt:
 * ```
 * <prompt>: ********
 * ```
 *
 * Use this for simpler prompts like SSH key passphrases.
 *
 * @note Returns -1 if stdin is not a TTY (non-interactive mode).
 * @note Acquires terminal lock during prompting.
 *
 * @ingroup util
 */
ASCIICHAT_API int prompt_password_simple(const char *prompt, char *password,
                                         size_t max_len);
int prompt_password_simple_kind(const char *prompt, char *password,
                                size_t max_len, ui_prompt_kind_t kind);

#ifdef __cplusplus
}
#endif

/** @} */
