/**
 * @file
 * @ingroup wasm_platform
 * @brief Terminal abstraction for WASM/Emscripten via EM_JS bridge web
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define PLATFORM_WASM_TERMINAL_BUF_BUFFER_SIZE 32

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common/limits.h>
#include <ascii-chat/terminal/fd/reader.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/tui/input.h>
#include <ascii-chat/tui/notice.h>
#include <emscripten.h>
#include <libplatform/terminal.h>
#include <options/options.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// ============================================================================
// Terminal Bridge Functions
// ============================================================================

static int js_get_terminal_cols(void) { return OPT_WEB_TERMINAL_WIDTH_DEFAULT; }

static int js_get_terminal_rows(void) {
  return OPT_WEB_TERMINAL_HEIGHT_DEFAULT;
}

static void js_terminal_write(const char *data, int len) {
  (void)data;
  (void)len;
}

// ============================================================================
// Platform API Implementation
// ============================================================================

void terminal_get_default_foreground_color(int theme, uint8_t *r, uint8_t *g,
                                           uint8_t *b) {
  uint8_t value = theme == 1 ? TERMINAL_COLOR_THEME_LIGHT_FG_R
                             : TERMINAL_COLOR_THEME_DARK_FG_R;
  if (r)
    *r = value;
  if (g)
    *g = value;
  if (b)
    *b = value;
}

void terminal_get_default_background_color(int theme, uint8_t *r, uint8_t *g,
                                           uint8_t *b) {
  uint8_t value = theme == 1 ? TERMINAL_COLOR_THEME_LIGHT_BG_R
                             : TERMINAL_COLOR_THEME_DARK_BG_R;
  if (r)
    *r = value;
  if (g)
    *g = value;
  if (b)
    *b = value;
}

int platform_get_terminal_size(int *cols, int *rows) {
  if (!cols || !rows) {
    return -1;
  }
  *cols = js_get_terminal_cols();
  *rows = js_get_terminal_rows();
  return 0;
}

int terminal_get_size_fd(int fd, terminal_size_t *size) {
  (void)fd;
  return terminal_get_size(size);
}

int terminal_get_size(terminal_size_t *size) {
  (void)size;
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Terminal operations not supported in WASM");
}

int terminal_cursor_hide(void) { return ASCIICHAT_OK; }

int terminal_cursor_show(void) { return ASCIICHAT_OK; }

unsigned short int terminal_get_effective_width(int width_option,
                                                unsigned short fallback_width) {
  (void)fallback_width;
  if (width_option > 0) {
    return (unsigned short int)width_option;
  }
  int width = GET_OPTION(width);
  if (width > 0) {
    return (unsigned short int)width;
  }
  return OPT_WIDTH_DEFAULT;
}

unsigned short int
terminal_get_effective_height(int height_option,
                              unsigned short fallback_height) {
  (void)fallback_height;
  if (height_option > 0) {
    return (unsigned short int)height_option;
  }
  int height = GET_OPTION(height);
  if (height > 0) {
    return (unsigned short int)height;
  }
  return OPT_HEIGHT_DEFAULT;
}

// Color mode detection - not needed for WASM mirror mode
// Terminal capabilities are managed via JavaScript

int platform_write_terminal(const char *data, size_t len) {
  js_terminal_write(data, (int)len);
  return (int)len;
}

// Stub implementations (not needed for mirror mode)
int platform_set_terminal_raw_mode(bool enable) {
  (void)enable;
  return 0;
}

int platform_read_keyboard(char *buffer, size_t len) {
  (void)buffer;
  (void)len;
  return -1; // Not supported: use JavaScript event listeners
}

bool platform_is_terminal(int fd) {
  (void)fd;
  return true; // Always true for WASM terminal
}

int platform_get_cursor_position(int *row, int *col) {
  (void)row;
  (void)col;
  return -1; // Not supported in WASM
}

int platform_set_cursor_position(int row, int col) {
  (void)row;
  (void)col;
  return -1; // Not supported in WASM
}

// get_terminal_size wrapper
int get_terminal_size(unsigned short int *width, unsigned short int *height) {
  if (!width || !height) {
    return ERROR_INVALID_PARAM;
  }
  int cols, rows;
  if (platform_get_terminal_size(&cols, &rows) != 0) {
    return ERROR_PLATFORM_INIT;
  }
  *width = (unsigned short int)cols;
  *height = (unsigned short int)rows;
  return ASCIICHAT_OK;
}

// Terminal UTF-8 support detection
bool terminal_should_use_utf8(terminal_utf8_setting_t user_setting) {
  (void)user_setting;
  return GET_OPTION(force_utf8) != UTF8_SETTING_FALSE;
}

bool terminal_supports_utf8(void) { return true; }

// Piped output detection
bool terminal_is_piped_output(void) {
  return false; // WASM mirror mode is not piped
}

// Color output detection
bool terminal_should_color_output(int fd, const terminal_options_t *options) {
  (void)options;
  (void)fd;
  return true; // WASM mirror mode supports color
}

terminal_color_mode_t
terminal_get_effective_color_mode(const terminal_options_t *options) {
  (void)options;
  // Browser output supports color; retain the explicit option or AUTO so the
  // caller can resolve it using the JavaScript-managed terminal capabilities.
  return GET_OPTION(color_mode);
}

// TTY detection stubs
bool terminal_is_stdin_tty(void) {
  return false; // No stdin in WASM
}

bool terminal_is_stdout_tty(void) { return true; }

bool terminal_is_stderr_tty(void) { return true; }

bool terminal_is_interactive(void) {
  return false; // WASM mirror mode is not interactive
}

bool terminal_should_force_stderr(void) {
  return false; // Don't force stderr in WASM
}

bool terminal_can_prompt_user(bool user_setting) {
  (void)user_setting;
  return false; // Cannot prompt in WASM
}

// Terminal background detection
bool terminal_has_dark_background(void) {
  return true; // Default to dark background for terminals
}

// Terminal flush stub
int terminal_flush(int fd) {
  (void)fd;
  return ASCIICHAT_OK;
}

// Terminal capabilities detection stub
terminal_capabilities_t
detect_terminal_capabilities(const terminal_options_t *options) {
  (void)options;
  terminal_capabilities_t caps = {0};
  caps.color_level = TERM_COLOR_TRUECOLOR;
  caps.capabilities = 0;
  caps.color_count = 16777216;
  caps.utf8_support = true;
  caps.detection_reliable = true;
  caps.render_mode = RENDER_MODE_FOREGROUND; // Default to foreground mode
  platform_strlcpy(caps.term_type, "xterm-256color", sizeof(caps.term_type));
  platform_strlcpy(caps.colorterm, "truecolor", sizeof(caps.colorterm));
  caps.wants_background = true;
  caps.palette_type = 0; // Default palette
  // Browser rendering uses requestAnimationFrame and supports the same
  // 60 FPS default as the native terminal paths.
  caps.desired_fps = DEFAULT_MAX_FPS;
  caps.color_filter = COLOR_FILTER_NONE;
  return caps;
}

// Terminal background color query stub
bool terminal_query_background_color(uint8_t *bg_r, uint8_t *bg_g,
                                     uint8_t *bg_b) {
  // Return dark background (black)
  if (bg_r)
    *bg_r = 0;
  if (bg_g)
    *bg_g = 0;
  if (bg_b)
    *bg_b = 0;
  return true;
}

// ============================================================================
// Terminal Control Implementation (ANSI escape sequences)
// ============================================================================

#include <stdio.h>
#include <unistd.h>

void detect_terminal_capabilities_into(const terminal_options_t *options,
                                       terminal_capabilities_t *out) {
  if (out)
    *out = detect_terminal_capabilities(options);
}

void apply_color_mode_override_into(const terminal_capabilities_t *caps,
                                    const terminal_options_t *options,
                                    terminal_capabilities_t *out) {
  if (caps && out)
    *out = apply_color_mode_override(*caps, options);
}

int terminal_set_echo(bool enabled) {
  // Send ANSI escape sequence for echo control (xterm ignores but passes
  // through)
  if (!enabled) {
    write(STDOUT_FILENO, "\033[?25l", 6); // Hide cursor
  } else {
    write(STDOUT_FILENO, "\033[?25h", 6); // Show cursor
  }
  return ASCIICHAT_OK;
}

bool terminal_should_use_control_sequences(int fd, bool user_setting) {
  (void)fd;
  (void)user_setting;
  return true; // Always use ANSI sequences in browser
}

int terminal_clear_screen(void) {
  // Send ANSI clear screen escape sequence
  write(STDOUT_FILENO, "\033[2J", 4);
  return ASCIICHAT_OK;
}

int terminal_cursor_home(int fd) {
  (void)fd;
  // Send ANSI cursor home escape sequence
  write(STDOUT_FILENO, "\033[H", 3);
  return ASCIICHAT_OK;
}

int terminal_move_cursor_relative(int offset) {
  if (offset == 0) {
    return ASCIICHAT_OK;
  }

  if (offset > 0) {
    // Move right: \x1b[<n>C
    char buf[PLATFORM_WASM_TERMINAL_BUF_BUFFER_SIZE];
    int len = snprintf(buf, sizeof(buf), "\033[%dC", offset);
    if (len > 0 && len < (int)sizeof(buf)) {
      write(STDOUT_FILENO, buf, len);
    }
  } else {
    // Move left: \x1b[<n>D
    char buf[PLATFORM_WASM_TERMINAL_BUF_BUFFER_SIZE];
    int len = snprintf(buf, sizeof(buf), "\033[%dD", -offset);
    if (len > 0 && len < (int)sizeof(buf)) {
      write(STDOUT_FILENO, buf, len);
    }
  }

  return ASCIICHAT_OK;
}

asciichat_error_t terminal_fd_reader_create(int fd, int frame_height,
                                            terminal_fd_reader_t **out) {
  (void)fd;
  (void)frame_height;
  if (out)
    *out = NULL;
  return ASCIICHAT_OK;
}

void terminal_fd_reader_destroy(terminal_fd_reader_t *reader) { (void)reader; }

asciichat_error_t terminal_fd_reader_next(terminal_fd_reader_t *reader,
                                          char **out_frame) {
  (void)reader;
  if (out_frame)
    *out_frame = NULL;
  return ASCIICHAT_OK;
}

bool ui_controller_is_presenting(void) { return false; }

bool ui_controller_is_owner(void) { return false; }

asciichat_error_t ui_controller_write(int fd, const char *data, size_t len) {
  if (!data || !len)
    return ASCIICHAT_OK;
  if (platform_write_all(fd, data, len) != len)
    return SET_ERRNO(ERROR_FILE_OPERATION,
                     "Failed to write browser log output");
  return ASCIICHAT_OK;
}

void ui_controller_title_ready(void) {}
void ui_controller_title_activity(ui_title_activity_t activity) {
  (void)activity;
}

static ui_prompt_kind_t g_wasm_prompt_kind = UI_PROMPT_INPUT;

// clang-format off
EM_JS(int, js_browser_input_prompt,
      (const char *prompt_ptr, char *buffer, size_t max_len), {
        if (typeof window === 'undefined' ||
            typeof window.prompt !== 'function') {
          return -2;
        }
        var message = prompt_ptr ? UTF8ToString(prompt_ptr) : '';
        var answer = window.prompt(message);
        if (answer === null) {
          return -1;
        }
        stringToUTF8(answer, buffer, max_len);
        return 0;
      });
// clang-format on

ui_prompt_kind_t ui_notice_prompt_kind(void) { return g_wasm_prompt_kind; }

asciichat_error_t ui_input_prompt(const char *prompt, char *buffer,
                                  size_t max_len, prompt_opts_t opts) {
  if (!buffer || max_len == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid prompt output buffer");
  }
  buffer[0] = '\0';
  ui_prompt_kind_t previous_kind = g_wasm_prompt_kind;
  g_wasm_prompt_kind = opts.kind;
  int rc = js_browser_input_prompt(prompt ? prompt : "", buffer, max_len);
  g_wasm_prompt_kind = previous_kind;
  if (rc == 0) {
    return ASCIICHAT_OK;
  }
  if (rc == -1) {
    return SET_ERRNO(ERROR_GENERAL, "Browser prompt cancelled by user");
  }
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Browser window.prompt() is unavailable in this context");
}

/** @} */
