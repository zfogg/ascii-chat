/**
 * @weakgroup logging
 * @{
 */

/**
 * @file
 * @ingroup logging
 * @brief Interactive search filtering for terminal screens
 *
 * Provides vim-style `/` search functionality for status and splash screens.
 * Users can press `/` to activate search mode, type a pattern with full
 * /pattern/flags syntax support, and see logs filter in real-time.
 *
 * Features:
 * - Press `/` to enter search mode
 * - Bottom line becomes search input: `/<pattern>█` or `/<pattern>/flags█`
 * - Supports full flag syntax: i, F, g, I, A<n>, B<n>, C<n>
 * - Live filtering as user types
 * - Enter accepts, Escape/Ctrl+C cancels
 * - Integrates with both status screen and splash screen
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date February 2026
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/session/log_buffer.h>
#include <libplatform/keyboard.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Search mode states
 */
typedef enum {
  LOG_SEARCH_MODE_INACTIVE, ///< Not in search mode
  LOG_SEARCH_MODE_ENTERING, ///< '/' pressed, typing pattern
  LOG_SEARCH_MODE_ACTIVE    ///< Pattern accepted and filtering
} log_search_mode_t;

/* ============================================================================
 * Lifecycle Functions
 * ========================================================================== */

/**
 * @brief Initialize interactive grep subsystem
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Must be called before using any other log_search functions.
 * Initializes state, mutex, and loads CLI --grep patterns if any.
 */
ASCIICHAT_API asciichat_error_t log_search_init(void);

/**
 * @brief Clean up interactive grep subsystem
 *
 * Frees all allocated resources. Safe to call multiple times.
 */
ASCIICHAT_API void log_search_destroy(void);

/* ============================================================================
 * Mode Management
 * ========================================================================== */

/**
 * @brief Enter search mode (user pressed '/')
 *
 * Saves current CLI --grep patterns, activates input mode,
 * and prepares for interactive pattern entry.
 */
ASCIICHAT_API void log_search_enter_mode(void);

/**
 * @brief Exit search mode
 * @param accept If true, compile and activate typed pattern; if false, restore
 * previous patterns
 *
 * If accepting: Parses pattern with /pattern/flags syntax, compiles with PCRE2,
 * and activates filtering. If canceling: Restores CLI --grep patterns.
 */
ASCIICHAT_API void log_search_exit_mode(bool accept);

/**
 * @brief Check if currently in input mode (typing pattern)
 * @return true if in GREP_MODE_ENTERING, false otherwise
 */
bool log_search_is_entering(void);

/**
 * @brief Check if filtering is active
 * @return true if in GREP_MODE_ENTERING or GREP_MODE_ACTIVE, false if INACTIVE
 */
bool log_search_is_active(void);

/* ============================================================================
 * Keyboard Handling
 * ========================================================================== */

/**
 * @brief Check if a key should be handled by grep module
 * @param key Keyboard key code
 * @return true if grep should handle this key, false to pass through
 *
 * Returns true for:
 * - '/' when not in input mode (to enter mode)
 * - All keys when in GREP_MODE_ENTERING (to edit pattern)
 */
bool log_search_should_handle(int key);

/**
 * @brief Process keyboard input for grep
 * @param key The keyboard key to process
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Uses keyboard_read_line_interactive() to handle text editing.
 * Supports backspace, delete, arrows, home, end, enter, escape, UTF-8.
 *
 * Pattern validation happens live via validator callback.
 * Enter compiles and activates pattern.
 * Escape cancels and restores previous patterns.
 */
ASCIICHAT_API asciichat_error_t log_search_handle_key(keyboard_key_t key);
/** Atomically insert UTF-8 paste into an active search; controls become spaces.
 */
asciichat_error_t log_search_insert_text(const char *text);

/** Apply a pending interactive-search action after its debounce interval. */
void log_search_process_pending(void);

/* ============================================================================
 * Log Filtering and Display
 * ========================================================================== */

/**
 * @brief Gather and filter logs for display
 * @param out_entries Output array of filtered log entries (caller must free
 * with SAFE_FREE)
 * @param out_count Output count of filtered entries
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Hybrid approach:
 * 1. If --log-file specified: tail last N KB, parse entries
 * 2. Fetch entries from in-memory session_log_buffer (up to 100 entries)
 * 3. Merge and deduplicate by timestamp
 * 4. Filter combined set with active PCRE2 patterns
 * 5. Return filtered entries (caller must free)
 *
 * If no log file or read error: Falls back to in-memory buffer only.
 */
asciichat_error_t
log_search_gather_and_filter_logs(session_log_entry_t **out_entries,
                                  size_t *out_count);
asciichat_error_t log_search_filter_buffer(session_log_buffer_t *logs,
                                           session_log_entry_t **out_entries,
                                           size_t *out_count);

/** Filter a writable snapshot in place, preserving the order of matching
 * entries. */
void log_search_filter_entries(session_log_entry_t *entries, size_t *count);

/**
 * @brief Render grep input line at bottom of screen
 * @param width Terminal width in columns
 *
 * Renders: `/<pattern>/flags█` with cursor position indicated.
 * Cursor shown as block character or with background color.
 *
 * If pattern is invalid (validator returns false), shows red background.
 */
void log_search_render_input_line(int width);

/**
 * @brief Get match info for highlighting a log message
 * @param message Log message to check
 * @param out_match_start Output: start position of match in plain text
 * @param out_match_len Output: length of match
 * @return true if message matches current filter pattern, false otherwise
 *
 * Used by display code to apply highlighting to matching portions of logs.
 * Returns match position for use with log_filter_highlight().
 */
bool log_search_get_match_info(const char *message, size_t *out_match_start,
                               size_t *out_match_len);

/**
 * @brief Check if global highlighting (/g flag) is enabled in current pattern
 * @return true if interactive grep is active and /g flag is set, false
 * otherwise
 *
 * Used by filter highlighting code to determine if all matches should be
 * highlighted or just the first match. Returns false when interactive grep is
 * inactive.
 */
bool log_search_get_global_highlight(void);

/**
 * @brief Get the compiled regex pattern for interactive grep (internal use)
 * @return Owned PCRE2 code copy for the current pattern, or NULL if inactive/no
 * pattern
 *
 * Internal function used by filter highlighting code to enable global match
 * highlighting in interactive grep mode. Returns NULL when not in active mode
 * or if pattern is fixed string type (no regex compilation).
 */
void *log_search_copy_pattern(void);

/* ============================================================================
 * Signal-Safe Interface
 * ========================================================================== */

/**
 * @brief Check if grep is in entering mode (async-signal-safe)
 * @return true if in GREP_MODE_ENTERING
 *
 * Uses atomic load only (no mutex). Safe to call from signal handlers.
 */
ASCIICHAT_API bool log_search_is_entering_atomic(void);

/**
 * @brief Cancel grep mode from a signal handler (async-signal-safe)
 *
 * Sets an atomic flag that the status screen loop checks on its next
 * iteration. Does not use mutexes or allocate memory.
 */
ASCIICHAT_API void log_search_signal_cancel(void);

/**
 * @brief Check and clear the signal-cancel flag
 * @return true if grep was cancelled by a signal since last check
 *
 * Called by the status screen loop to detect signal-initiated cancellation.
 */
bool log_search_check_signal_cancel(void);

/* ============================================================================
 * Re-render Notification
 * ========================================================================== */

/**
 * @brief Check if screen needs immediate re-render
 * @return true if pattern changed and re-render needed, false otherwise
 *
 * Uses atomic flag for lock-free checking in render loops.
 * Automatically clears flag after returning true.
 */
bool log_search_needs_rerender(void);

/* ============================================================================
 * Internal Access (for atomic rendering)
 * ========================================================================== */

/**
 * @brief Get the mutex protecting grep state
 * @return Pointer to the grep state mutex (internal use only)
 *
 * Used by terminal rendering to perform atomic read of grep input
 * for consistent rendering without flicker.
 */
void *log_search_get_mutex(void);

/**
 * @brief Get current input buffer length (must hold mutex)
 * @return Length of the current grep input pattern
 *
 * Must be called while holding the mutex from log_search_get_mutex().
 */
int log_search_get_input_len(void);

/**
 * @brief Get current cursor position in input buffer (must hold mutex)
 * @return Cursor position (0-based index within input buffer)
 *
 * Must be called while holding the mutex from log_search_get_mutex().
 */
int log_search_get_cursor_position(void);

/**
 * @brief Get current input buffer content (must hold mutex)
 * @return Pointer to the input buffer (valid only while holding mutex)
 *
 * Must be called while holding the mutex from log_search_get_mutex().
 */
const char *log_search_get_input_buffer(void);

/**
 * @brief Check if case-insensitive flag is set (must hold mutex)
 * @return true if /i flag is set, false otherwise
 *
 * Must be called while holding the mutex from log_search_get_mutex().
 */
bool log_search_get_case_insensitive(void);

#ifdef __cplusplus
}
#endif

/** @} */
