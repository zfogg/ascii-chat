/**
 * @weakgroup logging
 * @{
 */

/**
 * @file
 * @ingroup logging
 * @brief 📝 Log format parser - tokenize and compile custom log format strings
 *
 * Internal header for log format parsing. This module handles parsing of format
 * strings like "[%time(%H:%M:%S)] [%level_aligned] %message" into a compiled
 * format that can be efficiently rendered at log time.
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/log/log.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ============================================================================
 * Format Specifier Types
 * ============================================================================
 */

/**
 * @brief One literal or conversion token in a compiled log format
 * @brief Compiled log format ready for use in log_template_apply()
 * @brief Types of format specifiers that can appear in a format string
 */
typedef enum {
  LOG_FORMAT_LITERAL,        /* Plain text (no % prefix) */
  LOG_FORMAT_TIME,           /* %time(fmt) - custom time format */
  LOG_FORMAT_LEVEL,          /* %level - log level as string */
  LOG_FORMAT_LEVEL_ALIGNED,  /* %level_aligned - log level padded */
  LOG_FORMAT_FILE,           /* %file - file path */
  LOG_FORMAT_FILE_RELATIVE,  /* %file_relative - file path relative to project
                                root */
  LOG_FORMAT_LINE,           /* %line - line number */
  LOG_FORMAT_FUNC,           /* %func - function name */
  LOG_FORMAT_TID,            /* %tid - thread ID */
  LOG_FORMAT_TNAME,          /* %tname - thread name (from debug registry) */
  LOG_FORMAT_MESSAGE,        /* %message - log message */
  LOG_FORMAT_COLORLOG_LEVEL, /* %colorlog_level_string_to_color - color code */
  LOG_FORMAT_COLOR, /* %color(LEVEL, content) - colorize content using LEVEL's
                       color */
  LOG_FORMAT_COLORED_MESSAGE, /* %colored_message - message with things like
                                 filenames and 0x numbers colored */
  LOG_FORMAT_MICROSECONDS,    /* %ms - microseconds component of current time
                                 (000000-999999) */
  LOG_FORMAT_NANOSECONDS,     /* %ns - nanoseconds component of current time
                                 (000000000-999999999) */
  LOG_FORMAT_STRFTIME_CODE, /* %H, %M, %S, %A, %B, etc. - strftime format codes
                             */
  LOG_FORMAT_NEWLINE,       /* Platform-aware newline (\n) */
} log_template_type_t;

/* ============================================================================
 * Parsed Format Specifier
 * ============================================================================
 */

/**
 * @brief One literal or conversion token in a compiled log format
 *
 * `type` tells the formatter which runtime value to insert. Literal and time
 * tokens use the heap-owned `literal` text and its byte length; the containing
 * compiled format releases those strings with the specifier array.
 */
typedef struct {
  log_template_type_t type; /* Type of specifier */
  char *literal; /* For LOG_FORMAT_LITERAL, the text; for LOG_FORMAT_TIME, the
                    format string */
  size_t literal_len; /* Length of literal text */
} log_format_spec_t;

/* ============================================================================
 * Compiled Log Format
 * ============================================================================
 */

/**
 * @brief Compiled log format ready for use in log_template_apply()
 */
typedef struct {
  log_format_spec_t *specs; /* Array of parsed specifiers */
  size_t spec_count;        /* Number of specifiers */
  char *original;           /* Original format string (for debugging) */
  bool console_only;        /* If true, apply only to console (not file) */
} log_template_t;

/* ============================================================================
 * Public API
 * ============================================================================
 */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Parse a format string into compiled format structure
 * @param format_str Format string (e.g., "[%time(%H:%M:%S)] [%level_aligned]
 * %message")
 * @param console_only If true, format applies only to console (not file)
 * @return Compiled format, or NULL on parse error
 *
 * Parses format string and compiles it into efficient specifier array.
 * Format string must be valid UTF-8. Returns NULL on:
 * - Invalid UTF-8 in format string
 * - Invalid format specifiers
 * - Malformed %time(format) syntax
 * - Memory allocation failure
 *
 * @note Errors are logged with details about what failed
 * @ingroup logging
 */
ASCIICHAT_API log_template_t *log_template_parse(const char *format_str,
                                                 bool console_only);

/**
 * @brief Free compiled format structure
 * @param format Pointer to format to free (safe to call with NULL)
 * @ingroup logging
 */
ASCIICHAT_API void log_template_free(log_template_t *format);

/**
 * @brief Apply format to a log entry and write result to buffer
 * @param format Compiled format (from log_template_parse)
 * @param buf Output buffer
 * @param buf_size Output buffer size
 * @param level Log level
 * @param timestamp Pre-formatted timestamp string
 * @param file Source file name (or NULL)
 * @param line Source line number (or 0)
 * @param func Function name (or NULL)
 * @param tid Thread ID
 * @param message Log message text
 * @param use_colors If true, apply ANSI color codes
 * @param time_nanoseconds Raw wall-clock time in nanoseconds (for %microseconds
 * and %nanoseconds)
 * @return Number of characters written (excluding null terminator), or -1 on
 * error
 *
 * Renders the compiled format using provided log entry values. Evaluates each
 * specifier and writes results to output buffer.
 *
 * **Example:**
 * ```c
 * log_template_t *fmt = log_template_parse("[%time(%H:%M:%S)] [%level]
 * %microseconds %message", false); char output[512]; uint64_t now =
 * time_get_realtime_ns(); int len = log_template_apply(fmt, output,
 * sizeof(output), LOG_INFO, "14:30:45", "test.c", 42, "main", 1234, "Test
 * message", false, now);
 * ```
 *
 * @ingroup logging
 */
ASCIICHAT_API int log_template_apply(const log_template_t *format, char *buf,
                                     size_t buf_size, log_level_t level,
                                     const char *timestamp, const char *file,
                                     int line, const char *func, uint64_t tid,
                                     const char *message, bool use_colors,
                                     uint64_t time_nanoseconds);

#ifdef __cplusplus
}
#endif

/** @} */

/** @} */
