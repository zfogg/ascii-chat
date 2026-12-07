/**
 * @weakgroup tui
 * @{
 */

/**
 * @file
 * @ingroup tui
 * @brief Reusable "fixed header + scrolling logs" terminal screen abstraction
 *
 * Provides a common pattern for rendering terminal screens with:
 * - Fixed header area (caller-defined via callback)
 * - Scrolling log feed below header (automatically managed)
 * - Physical terminal dimensions supplied by the UI controller
 * - ANSI-aware line wrapping using display_width()
 * - Latest log at bottom (standard terminal behavior)
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/ui/frame_buffer.h>
#include <libplatform/terminal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declaration of session_log_buffer_t */
typedef struct session_log_buffer session_log_buffer_t;

/**
 * @brief Configuration for terminal screen rendering
 * @brief Callback to render the fixed header portion of the screen
 *
 * @param buf Frame buffer to write header content into (via
 * frame_buffer_printf, etc.)
 * @param term_size Current physical terminal dimensions
 * @param user_data Caller-provided context data
 *
 * The callback should:
 * - Append exactly the number of lines specified in
 * terminal_screen_config_t.fixed_header_lines
 * - Use display_width() to ensure lines don't exceed term_size.cols
 * - Write to buf parameter (frame_buffer_printf, frame_buffer_append)
 * - NOT clear the screen (terminal_screen_render does that)
 * - NOT print the final newline if it would be line N+1 (causes scroll)
 */
typedef void (*terminal_screen_header_fn)(frame_buffer_t *buf,
                                          terminal_size_t term_size,
                                          void *user_data);

/**
 * @brief Configuration for terminal screen rendering
 */
typedef struct {
  ui_screen_t screen;
  int output_fd;
  size_t user_data_size;
  int minimum_cols;
  int fixed_header_lines; ///< How many lines the header takes (e.g., 4 for
                          ///< status, 8 for splash)
  terminal_screen_header_fn render_header; ///< Callback to draw header content
  void *user_data;                         ///< Passed to render_header callback
  bool hide_cursor; ///< Hide cursor while this screen owns the terminal
  bool show_logs;   ///< Whether to show log feed below header
} terminal_screen_config_t;

/**
 * @brief Render a terminal screen with fixed header and scrolling logs
 *
 * Renders a screen following the pattern:
 * 1. Clear screen and move cursor to home (both stdout and stderr)
 * 2. Call render_header() callback to draw fixed header
 * 3. Calculate log area: rows - fixed_header_lines - 1 (prevent scroll)
 * 4. Fetch recent logs from session_log_buffer
 * 5. Calculate which logs fit (working backwards, accounting for wrapping)
 * 6. Display logs chronologically (oldest to newest, latest at bottom)
 * 7. Fill remaining lines to prevent terminal scroll
 * 8. Flush stdout
 *
 * @param config Screen configuration (header callback, line count, etc.)
 *
 * Copies the header data and submits it to the UI controller. The controller
 * owns size checks, terminal writes, and resize refreshes.
 */
ASCIICHAT_API void terminal_screen_render(const terminal_screen_config_t *config);
/** Compose the existing status/splash UI without terminal I/O. */
ASCIICHAT_API void terminal_screen_compose(frame_buffer_t *output, terminal_size_t size,
                             const terminal_screen_config_t *config,
                             session_log_buffer_t *logs);

/**
 * @brief Clean up terminal screen resources
 *
 * Destroys the internal static frame buffer allocated by
 * terminal_screen_render(). Call at program exit or when terminal screen
 * rendering is no longer needed. If a render is active, destruction is deferred
 * until that render returns; cleanup never waits for blocked terminal output.
 */
ASCIICHAT_API void terminal_screen_cleanup(void);

/**
 * @brief Initialize session log buffer for terminal screens
 *
 * Creates a new session log buffer owned by this module.
 * Splash and status screens use this buffer to display logs.
 *
 * @return Pointer to created buffer, or NULL on failure
 */
session_log_buffer_t *terminal_screen_log_init(void);

/**
 * @brief Standard log cleanup for terminal screens
 *
 * Destroys the session log buffer after screens are done rendering.
 */
void terminal_screen_log_destroy(void);

/**
 * @brief Clear buffered logs for terminal screens
 *
 * Clears all previously captured log entries from the buffer.
 * Useful when transitioning between screens to start fresh.
 */
void terminal_screen_log_clear(void);

/**
 * @brief Get the current session log buffer
 *
 * Returns the log buffer owned by this module, or NULL if not initialized.
 * Used by splash/status screens to register with the logger.
 *
 * @return Pointer to log buffer, or NULL
 */
session_log_buffer_t *terminal_screen_get_log_buffer(void);

/**
 * @brief Set output file descriptor for terminal screens (splash/status)
 *
 * @param fd File descriptor (STDOUT_FILENO for TTY, STDERR_FILENO for piped)
 *
 * Configures where splash and status screens write their output.
 * Should be called before terminal_screen_render() to control output
 * destination.
 */
void terminal_screen_set_output_fd(int fd);

/** Handle a key while the live log viewer owns the terminal. */
bool terminal_screen_logs_handle_key(int key);
/** Browser/embedded sessions supply their own viewport instead of a native
 * controller. */
bool terminal_screen_logs_handle_key_sized(int key, terminal_size_t size);
/** Reset the retained log-viewer position when the viewer is closed. */
void terminal_screen_logs_reset(void);
/** Number of rendered rows currently held above the live tail. */
size_t terminal_screen_logs_offset(void);
/** Clamp the retained position after the available history changes. */
void terminal_screen_logs_set_offset(size_t rows);
/** Retain the selected history row while new entries arrive, then clamp it. */
size_t terminal_screen_logs_retain_position(uint64_t tail_sequence,
                                            size_t appended_rows,
                                            size_t maximum_offset);
/** Sequence number at the live tail from the previous composition. */
uint64_t terminal_screen_logs_last_tail_sequence(void);
/** True while the log-viewer's own shortcut dialog is displayed. */
bool terminal_screen_logs_help_open(void);
/** True when help was requested but the current terminal cannot display it. */
bool terminal_screen_logs_help_too_small(void);

/** Recompose log-viewer help above modal error notifications. */
void terminal_screen_logs_render_help(frame_buffer_t *output,
                                      terminal_size_t size);

#ifdef __cplusplus
}
#endif

/** @} */
