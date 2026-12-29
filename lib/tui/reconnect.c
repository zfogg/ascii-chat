/**
 * @file
 * @ingroup tui
 */

/**
 * @weakgroup tui
 * @{
 */

#include <ascii-chat/common.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/tui/error_popup.h>
#include <ascii-chat/tui/invitation.h>
#include <ascii-chat/tui/reconnect.h>
#include <ascii-chat/tui/too_small.h>
#include <ascii-chat/ui/popup.h>
#include <ascii-chat/util/string.h>
#include <ascii-chat/util/utf8.h>
#include <libplatform/terminal.h>
#include <options/options.h>
#include <stdio.h>
#include <string.h>

typedef struct {
  char target[UI_RECONNECT_TARGET_BUFFER_SIZE];
  char transport[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  char encryption[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  char handshake[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  char protocol[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  char last_error[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  uint32_t attempt;
  uint32_t attempts;
  uint32_t retry_seconds;
  bool can_cancel;
  bool can_retry;
  bool connected_before;
  bool use_colors;
} ui_reconnect_snapshot_t;

static const char *status_or(const char *value) {
  return value && value[0] ? value : "WAITING";
}

static log_color_t status_color(const char *status) {
  if (!status)
    return LOG_COLOR_WARN;
  if (!strcmp(status, "READY") || !strcmp(status, "CONNECTED") ||
      !strcmp(status, "SECURE") || !strcmp(status, "COMPLETE"))
    return LOG_COLOR_INFO;
  if (!strcmp(status, "LOST") || !strcmp(status, "FAILED"))
    return LOG_COLOR_ERROR;
  return LOG_COLOR_WARN;
}

static void put_centered_colored(frame_buffer_t *out, int row, int cols,
                                 const char *text, log_color_t color,
                                 bool colors) {
  int width = utf8_display_width(text);
  if (width < 0)
    width = (int)strlen(text);
  int left = (cols - width) / 2;
  if (left < 0)
    left = 0;
  const char *rendered = colors ? colored_string(color, text) : text;
  frame_buffer_printf(out, "\033[%d;%dH%s", row, left + 1, rendered);
}

static void put_status(frame_buffer_t *out, int row, int left, int label_width,
                       int value_width, const char *label, const char *value,
                       bool colors) {
  const char *status = status_or(value);
  char clipped[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  truncate_with_ellipsis(status, clipped, sizeof(clipped), value_width);
  const char *colored =
      colors ? colored_string(status_color(value), clipped) : clipped;
  frame_buffer_printf(out, "\033[%d;%dH%-*s %s", row, left + 1, label_width,
                      label, colored);
}

static void put_shortcuts(frame_buffer_t *out, int row, int cols, bool colors,
                          const ui_reconnect_view_t *view) {
  const char *cancel = view->can_cancel ? "  cancel" : "";
  const char *retry = view->can_retry ? "  retry now" : "";
  const char *gap = view->can_cancel && view->can_retry ? "    " : "";
  int width = (int)(strlen(cancel) + strlen(retry) + strlen(gap)) +
              view->can_cancel + view->can_retry;
  int left = (cols - width) / 2;
  if (left < 0)
    left = 0;
  const char *q = !view->can_cancel ? ""
                  : colors          ? colored_string(LOG_COLOR_DEBUG, "q")
                                    : "q";
  const char *r = !view->can_retry ? ""
                  : colors         ? colored_string(LOG_COLOR_DEBUG, "r")
                                   : "r";
  frame_buffer_printf(out, "\033[%d;%dH%s%s%s%s%s", row, left + 1, q, cancel,
                      gap, r, retry);
}

static void put_connection_timeline(frame_buffer_t *out, int row, int left,
                                    int width, bool unicode, bool colors) {
  const char *node = unicode ? "●" : "o";
  const char *rule = unicode ? "━" : "=";
  const char *left_label = "Connected";
  const char *middle_label = "Connection Lost";
  const char *right_label = "Reconnecting...";
  int left_label_width = utf8_display_width(left_label);
  int right_label_width = utf8_display_width(right_label);
  int second = left + width / 2 - 1;
  int first = second - 28;
  int third = second + 28;
  int first_min = left + left_label_width / 2;
  int third_max =
      left + width - 2 - (right_label_width - right_label_width / 2);
  if (first < first_min)
    first = first_min;
  if (third > third_max)
    third = third_max;
  frame_buffer_printf(out, "\033[%d;%dH%s", row, first,
                      colors ? colored_string(LOG_COLOR_INFO, node) : node);
  for (int i = first + 1; i < second; ++i)
    frame_buffer_printf(out, "%s",
                        colors ? colored_string(LOG_COLOR_INFO, rule) : rule);
  frame_buffer_printf(out, "%s",
                      colors ? colored_string(LOG_COLOR_WARN, node) : node);
  for (int i = second + 1; i < third; ++i)
    frame_buffer_printf(out, "%s",
                        colors ? colored_string(LOG_COLOR_FATAL, rule) : rule);
  frame_buffer_printf(out, "%s",
                      colors ? colored_string(LOG_COLOR_FATAL, node) : node);
  frame_buffer_printf(
      out, "\033[%d;%dH%s", row + 1, first - left_label_width / 2 + 1,
      colors ? colored_string(LOG_COLOR_INFO, left_label) : left_label);
  frame_buffer_printf(out, "\033[%d;%dH%s", row + 1,
                      second - utf8_display_width(middle_label) / 2 + 1,
                      colors ? colored_string(LOG_COLOR_WARN, middle_label)
                             : middle_label);
  frame_buffer_printf(
      out, "\033[%d;%dH%s", row + 1, third - right_label_width / 2 + 1,
      colors ? colored_string(LOG_COLOR_FATAL, right_label) : right_label);
}

asciichat_error_t ui_reconnect_render(frame_buffer_t *out, terminal_size_t size,
                                      const ui_reconnect_view_t *view,
                                      uint64_t animation_frame) {
  if (!out || !view)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Reconnect view requires an output buffer and view");
  terminal_size_t minimum = ui_reconnect_minimum();
  if (ui_too_small(size, minimum)) {
    ui_too_small_render(out, size, minimum);
    return ASCIICHAT_OK;
  }

  bool unicode = terminal_should_use_utf8(GET_OPTION(force_utf8));
  bool colors = view->use_colors && !GET_OPTION(strip_ansi) &&
                GET_OPTION(color) != COLOR_SETTING_FALSE;
  int width = size.cols < 100 ? size.cols - 4 : 92;
  const int header_rows = 5; // 1 cloud row + 4 logo rows
  const int header_gap = 1;
  int height = 22;
  int left = (size.cols - width) / 2 + 1;
  int total_height = header_rows + header_gap + height;
  int header_top = (size.rows - total_height) / 2 + 1;
  if (header_top < 1)
    header_top = 1;
  int top = header_top + header_rows + header_gap;
  if (top < header_rows + 1)
    top = header_rows + 1;

  static const char clear[] = "\033[?25l\033[2J\033[H";
  frame_buffer_append(out, clear, sizeof(clear) - 1);
  frame_buffer_printf(out, "\033[%d;1H", header_top);
  invitation_render_rainbow_clouds(out, size.cols - 1, (int)animation_frame,
                                   colors, unicode);
  invitation_render_logo(out, size.cols - 1, (int)animation_frame, colors,
                         false);
  ui_popup_frame_with_encoding(out, top, left, width, height, LOG_COLOR_RESET,
                               unicode);

  bool transport_lost =
      view->transport && strncmp(view->transport, "LOST", 4) == 0;
  put_centered_colored(out, top + 2, size.cols,
                       transport_lost ? "CONNECTION LOST" : "RECONNECTING",
                       transport_lost ? LOG_COLOR_FATAL : LOG_COLOR_WARN,
                       colors);

  char target[UI_RECONNECT_TARGET_BUFFER_SIZE];
  char target_clipped[UI_RECONNECT_TARGET_BUFFER_SIZE];
  const char *target_name =
      view->target && view->target[0] ? view->target : "server";
  snprintf(target, sizeof(target), "Reconnecting to %s", target_name);
  truncate_with_ellipsis(target, target_clipped, sizeof(target_clipped),
                         width - 8);
  put_centered_colored(out, top + 4, size.cols, target_clipped, LOG_COLOR_DEBUG,
                       colors);

  static const char *const utf8_spinner[] = {"⠋", "⠙", "⠹", "⠸", "⠼",
                                             "⠴", "⠦", "⠧", "⠇", "⠏"};
  static const char ascii_spinner[] = "|/-\\";
  const char *spinner =
      unicode ? utf8_spinner[animation_frame % 10]
              : (char[]){ascii_spinner[animation_frame % 4], '\0'};
  char attempt[48] = "";
  if (view->attempts > 0)
    snprintf(attempt, sizeof(attempt), "Attempt %u of %u   ", view->attempt,
             view->attempts);
  else if (view->attempt > 0)
    snprintf(attempt, sizeof(attempt), "Attempt %u   ", view->attempt);
  char retry[128];
  if (view->retry_seconds > 0)
    snprintf(retry, sizeof(retry), "%s  %sRetrying in %us", spinner, attempt,
             view->retry_seconds);
  else
    snprintf(retry, sizeof(retry), "%s  %sReconnecting...", spinner, attempt);
  put_centered_colored(out, top + 6, size.cols, retry, LOG_COLOR_WARN, colors);

  put_connection_timeline(out, top + 8, left, width, unicode, colors);

  int status_left = left + 5;
  const int status_label_width = 12;
  int status_value_width = width - status_label_width - 8;
  put_status(out, top + 11, status_left, status_label_width, status_value_width,
             "Transport", view->transport, colors);
  put_status(out, top + 12, status_left, status_label_width, status_value_width,
             "Encryption", view->encryption, colors);
  put_status(out, top + 13, status_left, status_label_width, status_value_width,
             "Handshake", view->handshake, colors);
  put_status(out, top + 14, status_left, status_label_width, status_value_width,
             "Protocol", view->protocol, colors);

  char error[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  char error_clipped[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  const char *last_error = view->last_error && view->last_error[0]
                               ? view->last_error
                               : "connection closed";
  snprintf(error, sizeof(error), "Last error: %s", last_error);
  truncate_with_ellipsis(error, error_clipped, sizeof(error_clipped),
                         width - 8);
  put_centered_colored(out, top + 16, size.cols, error_clipped, LOG_COLOR_FATAL,
                       colors);

  frame_buffer_printf(out, "\033[%d;%dH", top + height - 3, left + 3);
  const char *divider =
      colors ? colored_string(LOG_COLOR_DEBUG, unicode ? "─" : "-")
             : (unicode ? "─" : "-");
  for (int i = 0; i < width - 4; ++i)
    frame_buffer_append(out, divider, strlen(divider));
  if (view->can_cancel || view->can_retry)
    put_shortcuts(out, top + height - 2, size.cols, colors, view);
  return ASCIICHAT_OK;
}

terminal_size_t ui_reconnect_minimum(void) {
  return (terminal_size_t){.cols = 64, .rows = 28};
}

#ifndef __EMSCRIPTEN__
static void ui_reconnect_controller_render(terminal_size_t size,
                                           const void *data) {
  if (!data) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Reconnect controller render requires a snapshot");
    return;
  }
  const ui_reconnect_snapshot_t *snapshot = data;
  ui_reconnect_view_t view = {.target = snapshot->target,
                              .transport = snapshot->transport,
                              .encryption = snapshot->encryption,
                              .handshake = snapshot->handshake,
                              .protocol = snapshot->protocol,
                              .last_error = snapshot->last_error,
                              .attempt = snapshot->attempt,
                              .attempts = snapshot->attempts,
                              .retry_seconds = snapshot->retry_seconds,
                              .can_cancel = snapshot->can_cancel,
                              .can_retry = snapshot->can_retry,
                              .connected_before = snapshot->connected_before,
                              .use_colors = snapshot->use_colors};
  if (view.retry_seconds == 0) {
    ui_title_activity_t activity = ui_controller_get_title_activity();
    bool transport_ready = activity == UI_TITLE_HANDSHAKE ||
                           activity == UI_TITLE_NEGOTIATING ||
                           activity == UI_TITLE_RECEIVING;
    if (transport_ready && strncmp(view.transport, "LOST / ", 7) == 0)
      view.transport += 7;
    if (activity == UI_TITLE_HANDSHAKE)
      view.handshake = "ACTIVE";
    if (activity == UI_TITLE_NEGOTIATING || activity == UI_TITLE_RECEIVING) {
      view.handshake = "COMPLETE";
      view.protocol = activity == UI_TITLE_RECEIVING ? "READY" : "NEGOTIATING";
    }
  }
  frame_buffer_t *output = frame_buffer_create(size.rows, size.cols);
  if (!output) {
    SET_ERRNO(ERROR_MEMORY, "Cannot allocate reconnect frame buffer");
    return;
  }
  asciichat_error_t render_result = ui_reconnect_render(
      output, size, &view, time_get_ns() / (NS_PER_SEC_INT / 60));
  if (render_result != ASCIICHAT_OK) {
    frame_buffer_destroy(output);
    return;
  }
  asciichat_error_t write_result = ui_controller_write(
      ui_controller_active_fd(), frame_buffer_get_content(output),
      frame_buffer_get_length(output));
  if (write_result != ASCIICHAT_OK)
    SET_ERRNO(write_result, "Cannot present reconnect view");
  frame_buffer_destroy(output);
}

asciichat_error_t ui_reconnect_controller_set(bool visible,
                                              const ui_reconnect_view_t *view) {
  if (!visible) {
    ui_controller_remove(UI_SCREEN_RECONNECT);
    return ASCIICHAT_OK;
  }
  if (!view)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Reconnect controller requires a view");
  ui_error_popup_reset();
  ui_reconnect_snapshot_t snapshot = {0};
  SAFE_STRNCPY(snapshot.target, view->target ? view->target : "server",
               sizeof(snapshot.target));
  SAFE_STRNCPY(snapshot.transport, view->transport ? view->transport : "LOST",
               sizeof(snapshot.transport));
  SAFE_STRNCPY(snapshot.encryption,
               view->encryption ? view->encryption : "WAITING",
               sizeof(snapshot.encryption));
  SAFE_STRNCPY(snapshot.handshake,
               view->handshake ? view->handshake : "WAITING",
               sizeof(snapshot.handshake));
  SAFE_STRNCPY(snapshot.protocol, view->protocol ? view->protocol : "WAITING",
               sizeof(snapshot.protocol));
  SAFE_STRNCPY(snapshot.last_error,
               view->last_error ? view->last_error : "connection closed",
               sizeof(snapshot.last_error));
  snapshot.attempt = view->attempt;
  snapshot.attempts = view->attempts;
  snapshot.retry_seconds = view->retry_seconds;
  snapshot.can_cancel = view->can_cancel;
  snapshot.can_retry = view->can_retry;
  snapshot.connected_before = view->connected_before;
  snapshot.use_colors = view->use_colors;
  return ui_controller_submit(
      UI_SCREEN_RECONNECT, STDERR_FILENO, ui_reconnect_minimum(),
      ui_reconnect_controller_render, &snapshot, sizeof(snapshot));
}
#endif

/** @} */
