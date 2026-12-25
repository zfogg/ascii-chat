/**
 * @weakgroup session
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup session
 * @brief Thread-safe circular log buffer for session screens (status, splash)
 *
 * Provides a reusable log capture mechanism for session screens that need to
 * display logs alongside fixed header content without terminal scrolling.
 *
 * Thread-safe for concurrent append operations. Designed for use by:
 * - Server status screen (live log feed under status header)
 * - Splash screen (logs under animated ASCII art)
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date February 2026
 */

#include <ascii-chat/api.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Configuration
/*
 * Keep roughly 16 MiB of formatted logs in the interactive history.  The
 * former 8 MiB ring was exhausted by a few seconds of verbose transport logs,
 * making the log viewer appear to scroll while silently losing the requested
 * history.
 */
#define SESSION_LOG_BUFFER_SIZE 16384
#define SESSION_LOG_LINE_MAX 1024

/**
 * @brief One formatted session log line and its monotonic history sequence.
 *
 * `message` contains the display-ready text, including any ANSI color codes;
 * `sequence` lets readers order entries after the circular buffer wraps.
 */
typedef struct {
  char message[SESSION_LOG_LINE_MAX]; ///< Formatted log message (may include
                                      ///< ANSI colors)
  uint64_t sequence; ///< Sequence number (monotonic, for ordering)
} session_log_entry_t;

/**
 * @brief Opaque handle to log buffer instance
 */
typedef struct session_log_buffer session_log_buffer_t;

/**
 * @brief Create a new session log buffer instance
 *
 * Allocates and initializes a circular buffer for log capture.
 * Caller is responsible for calling session_log_buffer_destroy() when done.
 *
 * @return Pointer to new buffer instance, or NULL on allocation failure
 */
ASCIICHAT_API session_log_buffer_t *session_log_buffer_create(void);

/**
 * @brief Cleanup session log buffer instance
 *
 * Frees the buffer and all internal resources. Safe to call with NULL.
 *
 * @param buf Buffer instance to destroy (can be NULL)
 */
ASCIICHAT_API void session_log_buffer_destroy(session_log_buffer_t *buf);

/**
 * @brief Clear all log entries from buffer
 *
 * Thread-safe. Resets buffer to empty state, discarding all captured logs.
 * Useful for clearing initialization logs before screen starts rendering.
 *
 * @param buf Buffer instance (must not be NULL)
 */
void session_log_buffer_clear(session_log_buffer_t *buf);

/**
 * @brief Append a log message to the buffer
 *
 * Thread-safe. Called from logging system to capture messages.
 * Message is copied into circular buffer (oldest entry overwritten if full).
 *
 * @param buf Buffer instance (must not be NULL)
 * @param message Log message text (already formatted with colors)
 */
ASCIICHAT_API void session_log_buffer_append(session_log_buffer_t *buf,
                                             const char *message);

/**
 * @brief Get recent log entries from buffer
 *
 * Thread-safe. Copies up to max_count recent entries into out_entries.
 * Entries are returned in chronological order (oldest first).
 *
 * @param buf Buffer instance (must not be NULL)
 * @param out_entries Output array to fill with log entries
 * @param max_count Maximum number of entries to return
 * @return Number of entries actually copied (may be less than max_count)
 */
ASCIICHAT_API size_t session_log_buffer_get_recent(
    session_log_buffer_t *buf, session_log_entry_t *out_entries,
    size_t max_count);

/**
 * @brief Borrow a reusable snapshot of the complete history.
 *
 * The returned entries are writable and remain valid until
 * session_log_buffer_snapshot_release() is called. Only one snapshot can be
 * borrowed from a buffer at a time. Appending logs remains safe while a
 * snapshot is borrowed. The caller must release the snapshot before destroying
 * the buffer.
 *
 * @param buf Buffer to snapshot.
 * @param out_entries Receives the buffer-owned entries, or NULL on failure.
 * @param out_count Receives the number of copied entries.
 * @return true when the snapshot was acquired.
 */
ASCIICHAT_API bool
session_log_buffer_snapshot_acquire(session_log_buffer_t *buf,
                                    session_log_entry_t **out_entries,
                                    size_t *out_count);

/** Release a snapshot acquired from this buffer. */
ASCIICHAT_API void
session_log_buffer_snapshot_release(session_log_buffer_t *buf);

#ifdef __cplusplus
}
#endif

/** @} */
