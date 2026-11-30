#include <ascii-chat/tui/reconnect.h>
#include <ascii-chat/tui/invitation.h>
#include <ascii-chat/tui/too_small.h>
#include <ascii-chat/ui/popup.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/utf8.h>
#include <libplatform/terminal.h>
#include <options/options.h>
#include <stdio.h>
#include <string.h>

static const char *status_or(const char *value) {
  return value && value[0] ? value : "WAITING";
}

static const char *status_color(const char *status) {
  if (!status)
    return "\033[1;33m";
  if (!strcmp(status, "READY") || !strcmp(status, "CONNECTED") || !strcmp(status, "SECURE"))
    return "\033[1;32m";
  if (!strcmp(status, "LOST") || !strcmp(status, "FAILED"))
    return "\033[1;35m";
  return "\033[1;33m";
}

static void put_centered(frame_buffer_t *out, int row, int cols, const char *text) {
  int width = utf8_display_width(text);
  if (width < 0)
    width = (int)strlen(text);
  int left = (cols - width) / 2;
  if (left < 0)
    left = 0;
  frame_buffer_printf(out, "\033[%d;%dH%*s%s", row, left + 1, left, "", text);
}

static void put_status(frame_buffer_t *out, int row, int left, int label_width, const char *label, const char *value, bool colors) {
  const char *color = colors ? status_color(value) : "";
  const char *reset = colors ? "\033[0m" : "";
  frame_buffer_printf(out, "\033[%d;%dH%-*s %s%s%s", row, left + 1, label_width, label, color, status_or(value), reset);
}

asciichat_error_t ui_reconnect_render(frame_buffer_t *out, terminal_size_t size, const ui_reconnect_view_t *view, uint64_t animation_frame) {
  if (!out || !view)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Reconnect view requires an output buffer and view");
  terminal_size_t minimum = ui_reconnect_minimum();
  if (ui_too_small(size, minimum)) {
    ui_too_small_render(out, size, minimum);
    return ASCIICHAT_OK;
  }

  bool unicode = terminal_should_use_utf8(GET_OPTION(force_utf8));
  bool colors = view->use_colors && !GET_OPTION(strip_ansi) && GET_OPTION(color) != COLOR_SETTING_FALSE;
  int width = size.cols < 100 ? size.cols - 4 : 92;
  int height = 22;
  int top = (size.rows - height) / 2 + 1;
  int left = (size.cols - width) / 2 + 1;
  if (top < 1)
    top = 1;

  frame_buffer_append(out, "\033[?25l", 6);
  invitation_render_logo(out, size.cols - 1, (int)animation_frame, colors, false);
  ui_popup_frame(out, top, left, width, height, LOG_COLOR_RESET);

  const char *pink = colors ? "\033[1;35m" : "";
  const char *cyan = colors ? "\033[1;36m" : "";
  const char *yellow = colors ? "\033[1;33m" : "";
  const char *reset = colors ? "\033[0m" : "";
  char title[128];
  snprintf(title, sizeof(title), "%sCONNECTION LOST%s", pink, reset);
  put_centered(out, top + 2, size.cols, title);

  char target[UI_RECONNECT_TARGET_BUFFER_SIZE];
  snprintf(target, sizeof(target), "Reconnecting to %s%s%s", cyan, view->target && view->target[0] ? view->target : "server", reset);
  put_centered(out, top + 4, size.cols, target);

  static const char *const utf8_spinner[] = {"⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧", "⠇", "⠏"};
  static const char ascii_spinner[] = "|/-\\";
  const char *spinner = unicode ? utf8_spinner[animation_frame % 10] : (char[]){ascii_spinner[animation_frame % 4], '\0'};
  char retry[128];
  snprintf(retry, sizeof(retry), "%s%s%s  Attempt %s%u%s of %u   Retrying in %s%us%s", cyan, spinner, reset, yellow, view->attempt, reset, view->attempts, yellow, view->retry_seconds, reset);
  put_centered(out, top + 6, size.cols, retry);

  int line_left = left + 5;
  int line_right = left + width - 6;
  int line_width = line_right - line_left;
  const char *line = unicode ? "━" : "=";
  frame_buffer_printf(out, "\033[%d;%dH%s", top + 8, line_left + 1, cyan);
  for (int i = 0; i < line_width / (unicode ? 3 : 1); ++i)
    frame_buffer_append(out, line, strlen(line));
  frame_buffer_printf(out, "%s", reset);
  put_centered(out, top + 9, size.cols, "CONNECTED  ─  CONNECTION LOST  ─  RECONNECTING");

  int status_left = left + 5;
  put_status(out, top + 11, status_left, 12, "Transport", view->transport, colors);
  put_status(out, top + 12, status_left, 12, "Encryption", view->encryption, colors);
  put_status(out, top + 13, status_left, 12, "Handshake", view->handshake, colors);
  put_status(out, top + 14, status_left, 12, "Protocol", view->protocol, colors);

  char error[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  snprintf(error, sizeof(error), "Last error: %s%s%s", pink, view->last_error && view->last_error[0] ? view->last_error : "connection closed", reset);
  put_centered(out, top + 16, size.cols, error);

  frame_buffer_printf(out, "\033[%d;%dH", top + height - 3, left + 3);
  for (int i = 0; i < width - 4; ++i)
    frame_buffer_append(out, unicode ? "─" : "-", unicode ? strlen("─") : 1);
  frame_buffer_printf(out, "%s", reset);
  put_centered(out, top + height - 2, size.cols, "q  cancel    r  retry now");
  return ASCIICHAT_OK;
}

terminal_size_t ui_reconnect_minimum(void) {
  return (terminal_size_t){.cols = 64, .rows = 28};
}
