/**
 * @file
 * @ingroup tui
 */

/**
 * @weakgroup tui
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define TUI_SESSION_STATUS_STATUS_LINE_BUFFER_SIZE 512
#define TUI_SESSION_STATUS_STATUS_LINE_TRUNCATED_BUFFER_SIZE 512
#define TUI_SESSION_STATUS_STATUS_LINE_COLORED_BUFFER_SIZE 600
#define TUI_SESSION_STATUS_UPTIME_BUFFER_SIZE 12
#define TUI_SESSION_STATUS_ADDR_LINE_BUFFER_SIZE 512
#define TUI_SESSION_STATUS_ADDR_LINE_TRUNCATED_BUFFER_SIZE 512
#define TUI_SESSION_STATUS_IPV4_ONLY_BUFFER_SIZE 64
#define TUI_SESSION_STATUS_IPV6_ONLY_BUFFER_SIZE 64
#define TUI_SESSION_STATUS_TEXT_BUFFER_SIZE 2048
#define TUI_SESSION_STATUS_FOOTER_BUFFER_SIZE 128
#define TUI_SESSION_STATUS_KEYS_BUFFER_SIZE 96

#include <ascii-chat/ui/help_menu.h>
#include <ascii-chat/ui/scrollbar.h>
/** Server status presentation shared by native and browser sessions. */
#include <ascii-chat/log/grep.h>
#include <ascii-chat/log/search.h>
#include <ascii-chat/session/log_buffer.h>
#include <ascii-chat/tui/status.h>
#include <ascii-chat/tui/terminal_screen.h>
#include <ascii-chat/ui/popup.h>
#include <ascii-chat/util/display.h>
#include <ascii-chat/util/ip.h>
#include <ascii-chat/util/string.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/util/utf8.h>
#include <libplatform/mutex.h>
#include <options/options.h>
#include <stdio.h>
#include <string.h>

void ui_status_render_header(frame_buffer_t *buf, terminal_size_t term_size,
                             void *user_data) {
  const ui_status_t *status = (const ui_status_t *)user_data;
  if (!status) {
    return;
  }

  // Calculate uptime
  time_t now = time(NULL);
  time_t uptime_secs = now - status->start_time;
  if (uptime_secs < 0)
    uptime_secs = 0;
  int uptime_hours = (int)(uptime_secs / SEC_PER_HOUR);
  int uptime_mins = (int)((uptime_secs % SEC_PER_HOUR) / SEC_PER_MIN);
  int uptime_secs_rem = (int)(uptime_secs % 60);

  // Line 1: Top border
  bool unicode = terminal_should_use_utf8(GET_OPTION(force_utf8));
  bool colors =
      !GET_OPTION(strip_ansi) &&
      terminal_should_color_output(frame_buffer_get_screen_output_fd(),
                                   options_terminal_settings());
  frame_buffer_render_divider(buf, term_size.cols - 1, unicode, colors);

  // The bundled browser font does not contain the emoji used in native status
  // titles.
#ifdef __EMSCRIPTEN__
  bool status_icons = false;
#else
  bool status_icons = unicode;
#endif

  // Line 2: Title + Stats (centered)
  char status_line[TUI_SESSION_STATUS_STATUS_LINE_BUFFER_SIZE];
  char status_line_truncated
      [TUI_SESSION_STATUS_STATUS_LINE_TRUNCATED_BUFFER_SIZE];
  char status_line_colored[TUI_SESSION_STATUS_STATUS_LINE_COLORED_BUFFER_SIZE];
  char uptime_str[TUI_SESSION_STATUS_UPTIME_BUFFER_SIZE] = "00:00:00";
  format_uptime_hms(uptime_hours, uptime_mins, uptime_secs_rem, uptime_str,
                    sizeof(uptime_str));
  bool has_mode = status->mode_name && status->mode_name[0] != '\0';
  bool is_log_controls =
      status->detail && strstr(status->detail, "keyboard controls") != NULL;
  bool generic_log_header = !has_mode && is_log_controls;
  if (generic_log_header)
    snprintf(status_line, sizeof(status_line),
             status_icons ? "ascii-chat | ⏱️ %s" : "ascii-chat | uptime %s",
             uptime_str);
  else if (status->detail && !is_log_controls)
    snprintf(status_line, sizeof(status_line),
             status_icons ? "ascii-chat %s | ⏱️ %s"
                          : "ascii-chat %s | uptime %s",
             status->mode_name, uptime_str);
  else
    snprintf(status_line, sizeof(status_line),
             status_icons ? "ascii-chat %s | 👥 %zu | ⏱️ %s"
                          : "ascii-chat %s | clients %zu | uptime %s",
             status->mode_name, status->connected_count, uptime_str);

  // Truncate if needed (ANSI-aware)
  truncate_with_ellipsis(status_line, status_line_truncated,
                         sizeof(status_line_truncated), term_size.cols - 2);
  snprintf(status_line_colored, sizeof(status_line_colored), "\033[1m%s\033[0m",
           colored_string(LOG_COLOR_DEBUG, status_line_truncated));

  int padding =
      display_center_horizontal(status_line_truncated, term_size.cols);
  for (int i = 0; i < padding; i++) {
    frame_buffer_printf(buf, " ");
  }
  frame_buffer_printf(buf, "%s\n", status_line_colored);

  // Line 3: Session + Addresses (centered)
  char addr_line[TUI_SESSION_STATUS_ADDR_LINE_BUFFER_SIZE] = {0};
  char addr_line_truncated[TUI_SESSION_STATUS_ADDR_LINE_TRUNCATED_BUFFER_SIZE];
  int pos = 0;
  if (status->session_string[0] != '\0') {
    pos += snprintf(addr_line + pos, sizeof(addr_line) - pos,
                    unicode ? "🔗 %s" : "Session %s", status->session_string);
  }
  if (status->ipv4_bound && pos < (int)sizeof(addr_line) - 30) {
    if (pos > 0) {
      pos += snprintf(addr_line + pos, sizeof(addr_line) - pos, " | ");
    }
    // Extract IP and get type
    char ipv4_only[TUI_SESSION_STATUS_IPV4_ONLY_BUFFER_SIZE];
    if (extract_ip_from_address(status->ipv4_address, ipv4_only,
                                sizeof(ipv4_only)) == 0) {
      const char *type = get_ip_type_string(ipv4_only);
      pos += snprintf(addr_line + pos, sizeof(addr_line) - pos, "%s (%s)",
                      status->ipv4_address, type);
    } else {
      pos += snprintf(addr_line + pos, sizeof(addr_line) - pos, "%s",
                      status->ipv4_address);
    }
  }
  if (status->ipv6_bound && pos < (int)sizeof(addr_line) - 30) {
    if (pos > 0) {
      pos += snprintf(addr_line + pos, sizeof(addr_line) - pos, " | ");
    }
    // Extract IP and get type
    char ipv6_only[TUI_SESSION_STATUS_IPV6_ONLY_BUFFER_SIZE];
    if (extract_ip_from_address(status->ipv6_address, ipv6_only,
                                sizeof(ipv6_only)) == 0) {
      const char *type = get_ip_type_string(ipv6_only);
      snprintf(addr_line + pos, sizeof(addr_line) - pos, "%s (%s)",
               status->ipv6_address, type);
    } else {
      snprintf(addr_line + pos, sizeof(addr_line) - pos, "%s",
               status->ipv6_address);
    }
  }

  if (status->detail)
    SAFE_STRNCPY(addr_line, status->detail, sizeof(addr_line));
  else if (status->show_log_controls)
    SAFE_STRNCPY(addr_line, ui_status_log_controls(), sizeof(addr_line));

  // Truncate if needed (ANSI-aware)
  truncate_with_ellipsis(addr_line, addr_line_truncated,
                         sizeof(addr_line_truncated), term_size.cols - 2);

  int addr_padding =
      display_center_horizontal(addr_line_truncated, term_size.cols);
  for (int i = 0; i < addr_padding; i++) {
    frame_buffer_printf(buf, " ");
  }
  frame_buffer_printf(buf, "%s\n", addr_line_truncated);

  // Line 4: Bottom border
  frame_buffer_render_divider(buf, term_size.cols - 1, unicode, colors);
}

typedef struct {
  size_t entry;
  int row;
  /**
   * @brief When code needs to work with log row ref, it keeps `entry`, `row`
   * here instead of scattering it across globals. Initialization establishes
   * the handles and sizes; teardown must release any allocation, lock, thread,
   * or callback context recorded in those fields.
   */
} log_row_ref_t;

static const char *startup_log_summary(const char *message, char *buffer,
                                       size_t buffer_size) {
  if (!message || !buffer || !buffer_size)
    return message;

  char plain[SESSION_LOG_LINE_MAX];
  strip_ansi_codes(message, plain, sizeof(plain));
  const char *summary = strstr(plain, "(): ");
  if (summary)
    summary += 4;
  else {
    summary = strrchr(plain, ']');
    summary = summary ? summary + 1 : plain;
    while (*summary == ' ')
      ++summary;
  }

  snprintf(buffer, buffer_size, "[ * ] %s", summary);
  return buffer;
}

static int log_message_rows(const char *message, int width,
                            bool compact_startup) {
  char formatted[SESSION_LOG_LINE_MAX + 32];
  if (compact_startup)
    message = startup_log_summary(message, formatted, sizeof(formatted));
  int rows = display_height(message, width);
  return rows > 0 ? rows : 1;
}

static size_t utf8_byte_offset_for_char(const char *text,
                                        size_t character_offset) {
  const char *cursor = text;
  while (*cursor && character_offset) {
    uint32_t codepoint;
    int length = utf8_decode((const uint8_t *)cursor, &codepoint);
    cursor += length > 0 ? length : 1;
    --character_offset;
  }
  return (size_t)(cursor - text);
}

static void append_log_row(frame_buffer_t *body, const char *message, int row,
                           int width, bool compact_startup) {
  char formatted[SESSION_LOG_LINE_MAX + 32];
  if (compact_startup) {
    message = startup_log_summary(message, formatted, sizeof(formatted));
  }
  char plain[SESSION_LOG_LINE_MAX];
  strip_ansi_codes(message, plain, sizeof(plain));
  const char *start = plain;
  size_t remaining = strlen(plain);
  for (int i = 0; i < row && remaining; ++i) {
    size_t prefix = utf8_prefix_bytes_for_width(start, remaining, width);
    if (!prefix)
      break;
    start += prefix;
    remaining -= prefix;
  }
  if (!remaining) {
    frame_buffer_printf(body, "\n");
    return;
  }
  size_t length = utf8_prefix_bytes_for_width(start, remaining, width);
  if (!length) {
    frame_buffer_printf(body, "\n");
    return;
  }
  if (compact_startup) {
    char line[SESSION_LOG_LINE_MAX];
    memcpy(line, start, length);
    line[length] = '\0';
    bool startup_marker =
        compact_startup && row == 0 && strncmp(line, "[ * ] ", 6) == 0;
    const char *content = startup_marker ? line + 6 : line;
    size_t match_start = 0;
    size_t match_length = 0;
    const char *rendered = content;
    if (log_search_get_match_info(content, &match_start, &match_length)) {
      size_t start_byte = utf8_byte_offset_for_char(content, match_start);
      size_t end_byte =
          utf8_byte_offset_for_char(content, match_start + match_length);
      rendered = grep_highlight(content, start_byte, end_byte - start_byte);
    }
    if (startup_marker)
      frame_buffer_printf(body, "%s%s%s ",
                          colored_string(LOG_COLOR_WHITE, "[ "),
                          colored_string(LOG_COLOR_WARN, "*"),
                          colored_string(LOG_COLOR_WHITE, " ]"));
    frame_buffer_printf(body, "%s\033[0m\n", rendered);
    return;
  }
  size_t match_start = 0, match_length = 0;
  const char *rendered = message;
  if (log_search_get_match_info(plain, &match_start, &match_length)) {
    size_t start_byte = utf8_byte_offset_for_char(plain, match_start);
    size_t end_byte =
        utf8_byte_offset_for_char(plain, match_start + match_length);
    rendered = grep_highlight_colored(message, plain, start_byte,
                                      end_byte - start_byte);
  }
  // Replay preceding SGR sequences so wrapped rows retain their original style.
  size_t first = (size_t)(start - plain), last = first + length, offset = 0;
  for (const char *cursor = rendered; *cursor && offset < last;) {
    if (cursor[0] == '\033' && cursor[1] == '[') {
      const char *escape = cursor;
      cursor += 2;
      while (*cursor && !(*cursor >= '@' && *cursor <= '~'))
        ++cursor;
      if (*cursor) {
        if (*cursor++ == 'm')
          frame_buffer_append(body, escape, (size_t)(cursor - escape));
      }
    } else {
      if (offset >= first)
        frame_buffer_append(body, cursor, 1);
      ++cursor;
      ++offset;
    }
  }
  frame_buffer_printf(body, "\033[0m\n");
}

void terminal_screen_compose(frame_buffer_t *output, terminal_size_t size,
                             const terminal_screen_config_t *config,
                             session_log_buffer_t *logs) {
  if (!output || !config || !config->render_header || size.cols < 1 ||
      size.rows < 1)
    return;
  if (config->show_logs)
    log_search_process_pending();
  frame_buffer_t *body = frame_buffer_create(size.rows, size.cols);
  if (!body)
    return;
  config->render_header(body, size, config->user_data);

  // Measure the actual header, including wrapped lines, as the native status UI
  // does.
  int header_rows = 0;
  const char *line = frame_buffer_get_content(body);
  const char *end = line + frame_buffer_get_length(body);
  for (const char *cursor = line; cursor < end; ++cursor) {
    if (*cursor == '\n') {
      char text[TUI_SESSION_STATUS_TEXT_BUFFER_SIZE];
      size_t length = (size_t)(cursor - line);
      if (length >= sizeof(text))
        length = sizeof(text) - 1;
      memcpy(text, line, length);
      text[length] = '\0';
      int height = display_height(text, size.cols);
      header_rows += height > 0 ? height : 1;
      line = cursor + 1;
    }
  }
  if (!header_rows)
    header_rows = config->fixed_header_lines;
  bool entering = config->show_logs && log_search_is_entering();
  // Search owns the final row for its prompt. Otherwise logs fill it.
  int available = size.rows - header_rows - (entering ? 1 : 0);
  bool compact_startup = config->screen == UI_SCREEN_SPLASH;
  session_log_entry_t *entries = NULL;
  size_t count = 0;
  size_t scroll_total = 0, scroll_offset = 0;
  bool snapshot_acquired =
      config->show_logs && available > 0 &&
      session_log_buffer_snapshot_acquire(logs, &entries, &count);
  if (config->show_logs && available > 0) {
    if (snapshot_acquired && log_search_is_active())
      log_search_filter_entries(entries, &count);
    log_row_ref_t *rows =
        SAFE_MALLOC((size_t)available * sizeof(*rows), log_row_ref_t *);
    if (rows) {
      size_t total_rows = 0;
      uint64_t previous_tail_sequence = 0;
      size_t appended_rows = 0;
      for (size_t entry = 0; entry < count; ++entry) {
        size_t height = (size_t)log_message_rows(entries[entry].message,
                                                 size.cols, compact_startup);
        if (SIZE_MAX - total_rows < height)
          total_rows = SIZE_MAX;
        else
          total_rows += height;
      }
      uint64_t tail_sequence = count ? entries[count - 1].sequence : 0;
      previous_tail_sequence = terminal_screen_logs_last_tail_sequence();
      if (previous_tail_sequence && tail_sequence > previous_tail_sequence) {
        for (size_t entry = 0; entry < count; ++entry) {
          if (entries[entry].sequence > previous_tail_sequence)
            appended_rows += (size_t)log_message_rows(
                entries[entry].message, size.cols, compact_startup);
        }
      }
      size_t max_offset = total_rows ? total_rows - 1 : 0;
      size_t skip = terminal_screen_logs_retain_position(
          tail_sequence, appended_rows, max_offset);
      scroll_total = total_rows;
      scroll_offset = total_rows > (size_t)available + skip
                          ? total_rows - (size_t)available - skip
                          : 0;
      size_t row_count = 0;
      for (size_t entry = count; entry && row_count < (size_t)available;
           --entry) {
        int height = log_message_rows(entries[entry - 1].message, size.cols,
                                      compact_startup);
        if (skip >= (size_t)height) {
          skip -= (size_t)height;
          continue;
        }
        int row = height - 1 - (int)skip;
        skip = 0;
        for (; row >= 0 && row_count < (size_t)available; --row)
          rows[row_count++] = (log_row_ref_t){.entry = entry - 1, .row = row};
      }
      for (size_t row = row_count; row; --row)
        append_log_row(body, entries[rows[row - 1].entry].message,
                       rows[row - 1].row, size.cols, compact_startup);
      while (row_count++ < (size_t)available)
        frame_buffer_printf(body, "\n");
      SAFE_FREE(rows);
    }
  }
  if (snapshot_acquired)
    session_log_buffer_snapshot_release(logs);

  // Preserve the existing repaint-in-place behavior, also supplying CR for
  // browser terminals.
  bool log_help_open = config->show_logs && terminal_screen_logs_help_open();
  bool hide_cursor = log_help_open ||
                     (!entering && (config->hide_cursor || config->show_logs));
  frame_buffer_printf(output, "\033[H%s",
                      hide_cursor ? "\033[?25l" : "\033[?25h");
  const char *content = frame_buffer_get_content(body);
  size_t length = frame_buffer_get_length(body);
  for (size_t i = 0; i < length; ++i) {
    // Normalize CRLF before erasing the line; erasing after CR removes its
    // text.
    if (content[i] == '\r' && i + 1 < length && content[i + 1] == '\n')
      continue;
    if (content[i] == '\n') {
      frame_buffer_printf(output, "\033[K\r");
      // Do not advance past the bottom row when the idle log view fills it.
      if (config->show_logs && !entering && i + 1 == length)
        continue;
    }
    frame_buffer_append(output, content + i, 1);
  }
  if (config->show_logs && available > 0 && scroll_total > (size_t)available)
    ui_scrollbar_render(output, header_rows + 1, size.cols, available,
                        scroll_total, (size_t)available, scroll_offset);
  if (entering) {
    mutex_t *mutex = log_search_get_mutex();
    mutex_lock(mutex);
    const char *pattern = log_search_get_input_buffer();
    int cursor = log_search_get_cursor_position();
    // Keep the edit cursor visible even when a pattern exceeds the viewport.
    int offset = cursor >= size.cols - 2 ? cursor - (size.cols - 3) : 0;
    frame_buffer_printf(output, "\033[%d;1H/%.*s\033[K\033[%d;%dH", size.rows,
                        size.cols - 2, pattern ? pattern + offset : "",
                        size.rows, cursor - offset + 2);
    mutex_unlock(mutex);
  }
  if (log_help_open) {
    terminal_screen_logs_render_help(output, size);
  } else if (config->show_logs && terminal_screen_logs_help_too_small()) {
    frame_buffer_printf(output, "\033[%d;1H%s", size.rows,
                        "Help needs at least 12 terminal rows");
  }
  frame_buffer_destroy(body);
}

void terminal_screen_logs_render_help(frame_buffer_t *output,
                                      terminal_size_t size) {
  const ui_help_entry_t entries[] = {
      {"Down", "newer log"},      {"Up", "older log"},
      {"PageDown", "newer page"}, {"PageUp", "older page"},
      {"End", "newest log"},      {"Home", "oldest log"},
      {"/", "search logs"},       {"q / Esc", "close viewer"}};
  char footer[TUI_SESSION_STATUS_FOOTER_BUFFER_SIZE],
      keys[TUI_SESSION_STATUS_KEYS_BUFFER_SIZE];
  ui_help_keys(keys, sizeof(keys), "? / Esc");
  snprintf(footer, sizeof(footer), "%s closes this help", keys);
  ui_help_menu_t menu = {.title = "Log Viewer Keyboard Controls",
                         .entries = entries,
                         .count = sizeof(entries) / sizeof(*entries),
                         .footer = footer};
  (void)ui_help_menu_render(output, size, &menu);
}

/** @} */
