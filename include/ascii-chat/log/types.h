/**
 * @weakgroup logging
 * @{
 */

/**
 * @file
 * @ingroup logging
 * @brief Log level types and constants
 *
 * Lightweight header containing only log level definitions.
 * This header has NO dependencies to avoid circular inclusion issues.
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Logging bit conversion
 * @ingroup logging
 *
 * Converts a log level to a bit flag.
 * Used to pack multiple log levels in the same number (array of flags).
 */
#define LOG_BIT(n) (1ULL << (unsigned)(n))

/**
 * @brief Logging levels enumeration
 * @ingroup logging
 *
 * Defines the severity levels for log messages.
 * Used throughout the logging system without circular dependencies.
 */

typedef enum {
  ASCIICHAT_LOG_DEV = 0, /**< Development messages (most verbose) */
  ASCIICHAT_LOG_DEBUG,   /**< Debug messages */
  ASCIICHAT_LOG_INFO,    /**< Informational messages */
  ASCIICHAT_LOG_WARN,    /**< Warning messages */
  ASCIICHAT_LOG_ERROR,   /**< Error messages */
  ASCIICHAT_LOG_FATAL    /**< Fatal error messages (most severe) */
} log_level_t;

#define LOG_DEV ASCIICHAT_LOG_DEV
#define LOG_DEBUG ASCIICHAT_LOG_DEBUG
#define LOG_INFO ASCIICHAT_LOG_INFO
#define LOG_WARN ASCIICHAT_LOG_WARN
#define LOG_ERROR ASCIICHAT_LOG_ERROR
#define LOG_FATAL ASCIICHAT_LOG_FATAL

#ifdef __cplusplus
}
#endif

/** @} */
