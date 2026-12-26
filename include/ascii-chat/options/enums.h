/**
 * @weakgroup options
 * @{
 */

/**
 * @file
 * @ingroup options
 * @brief Option enum value definitions - single source of truth
 *
 * Defines all enum values for options in one place so they can be used by:
 * - Option parsers
 * - Help text generation
 * - Shell completions (bash/fish/zsh/powershell)
 * - Configuration file validation
 *
 * This ensures consistency across all parts of the application.
 */

#pragma once

#include <ascii-chat/api.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Enum value mapping with description for shell completions
 * @brief Enum value mapping for an option
 * @brief Enum value mapping with description for shell completions
 */
typedef struct {
  int enum_value;     ///< The numeric enum value
  const char *string; ///< The string representation of that enum value
  const char *desc;   ///< Description for shell completion
} enum_to_string_entry_t;

/**
 * @brief Enum value mapping for an option
 */
typedef struct {
  const char *option_name; ///< Long option name (e.g., "log-level")
  const char **values;     ///< Array of valid string values
  size_t value_count;      ///< Number of values in array
} enum_descriptor_t;

/**
 * @brief Get enum entries with descriptions for an option
 *
 * Returns entries containing both string values and descriptions for shell
 * completion.
 *
 * @param option_name Option long name (e.g., "log-level")
 * @param entry_count OUTPUT: Number of entries returned
 * @return Allocated array (caller uses SAFE_FREE), or NULL. Strings are
 * borrowed.
 */
const enum_to_string_entry_t *options_get_enum_entries(const char *option_name,
                                                       size_t *entry_count);

/**
 * @brief Get enum values for an option
 *
 * @param option_name Option long name (e.g., "log-level")
 * @param value_count OUTPUT: Number of values returned
 * @return Allocated NULL-terminated array (caller uses SAFE_FREE), or NULL.
 * Strings are borrowed.
 */
const char **options_get_enum_values(const char *option_name,
                                     size_t *value_count);

/**
 * @brief Check if an option has enum values
 *
 * @param option_name Option long name
 * @return true if option has enum values, false otherwise
 */
ASCIICHAT_API bool options_is_enum_option(const char *option_name);

/* ═══════════════════════════════════════════════════════════════════════════
 * Enum Value Constants - Used throughout the codebase
 * ═════════════════════════════════════════════════════════════════════════ */

#include <ascii-chat/options/value.h>

#ifdef __cplusplus
}
#endif

/** @} */
