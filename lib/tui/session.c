/**
 * @file
 * @ingroup tui
 */

/**
 * @weakgroup tui
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define TUI_SESSION_DETAIL_BUFFER_SIZE 256
#define TUI_SESSION_OFFSET_TEXT_BUFFER_SIZE 32

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define PRESENTATION_TIME_HISTORY_COUNT 120

#include <ascii-chat/common.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/log/search.h>
#include <ascii-chat/session/log_buffer.h>
#include <ascii-chat/tui/invitation.h>
#include <ascii-chat/tui/session.h>
#include <ascii-chat/tui/status.h>
#include <ascii-chat/tui/terminal_screen.h>
#include <ascii-chat/tui/too_small.h>
#include <ascii-chat/util/string.h>
#include <libplatform/terminal.h>
#include <options/options.h>
#include <stdio.h>
#include <string.h>

/**
 * @brief This is the handoff point for ui session. Callers fill `size`,
 * `frame`, `media`, `logs` before passing it on; consumers read the values
 * during the operation and return ownership only where the member contract
 * explicitly says they do.
 */
struct ui_session {
  terminal_size_t size;
  frame_buffer_t *frame;
  frame_buffer_t *media;
  session_log_buffer_t *logs;
  animation_t animation;
  ui_splash_view_t splash;
  ui_reconnect_view_t reconnect;
  char reconnect_target[UI_RECONNECT_TARGET_BUFFER_SIZE];
  char reconnect_transport[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  char reconnect_encryption[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  char reconnect_handshake[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  char reconnect_protocol[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  char reconnect_error[UI_RECONNECT_DETAIL_BUFFER_SIZE];
  bool loading, reconnecting, help, show_logs, dirty, owns_logs;
  time_t started;
  int active;
  bool covered;
  terminal_size_t presented_size, minimum;
  uint64_t last_render_ns;
  double saved_volume;
  uint64_t presentation_times[PRESENTATION_TIME_HISTORY_COUNT];
  unsigned presentation_index;
};

ui_session_t *ui_session_create(void) {
  ui_session_t *s = SAFE_CALLOC(1, sizeof(*s), ui_session_t *);
  if (!s)
    return NULL;
  s->frame = frame_buffer_create(24, 80);
  s->media = frame_buffer_create(24, 80);
  s->logs = log_get_history_buffer();
  s->owns_logs = !s->logs;
  if (s->owns_logs)
    s->logs = session_log_buffer_create();
  if (!s->frame || !s->media || !s->logs) {
    ui_session_destroy(s);
    return NULL;
  }
  s->started = time(NULL);
  log_search_init();
  s->size = (terminal_size_t){.cols = 80, .rows = 24};
  s->active = -1;
  s->saved_volume = 1;
  s->dirty = true;
  s->splash.use_colors = true;
  animation_init(&s->animation, "session_splash",
                 (animation_config_t){.type = ANIMATION_SPLASH_RAINBOW,
                                      .fps = 60,
                                      .speed = 1,
                                      .hidden_policy = ANIMATION_HIDDEN_PAUSE});
  return s;
}

void ui_session_destroy(ui_session_t *s) {
  if (!s)
    return;
  if (log_get_session_log_buffer() == s->logs)
    log_clear_session_log_buffer();
  animation_destroy(&s->animation);
  frame_buffer_destroy(s->frame);
  frame_buffer_destroy(s->media);
  if (s->owns_logs)
    session_log_buffer_destroy(s->logs);
  SAFE_FREE(s);
}

void ui_session_resize(ui_session_t *s, int cols, int rows) {
  if (!s || cols < 1 || rows < 1 || cols > 4096 || rows > 4096) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid TUI session or terminal dimensions");
    return;
  }
  if (cols != s->size.cols || rows != s->size.rows) {
    s->size = (terminal_size_t){.cols = cols, .rows = rows};
    s->dirty = true;
  }
}

void ui_session_loading(ui_session_t *s, bool loading, const char *message) {
  if (!s)
    return;
  if (loading != s->loading) {
    s->loading = loading;
    animation_reset(&s->animation);
    s->dirty = true;
  }
  if (message && strcmp(message, s->splash.connection_target)) {
    SAFE_STRNCPY(s->splash.connection_target, message,
                 sizeof(s->splash.connection_target));
    s->dirty = true;
  }
}

void ui_session_reconnecting(ui_session_t *s, bool reconnecting,
                             const ui_reconnect_view_t *view) {
  if (!s)
    return;
  s->reconnecting = reconnecting;
  if (view) {
    SAFE_STRNCPY(s->reconnect_target, view->target ? view->target : "server",
                 sizeof(s->reconnect_target));
    SAFE_STRNCPY(s->reconnect_transport,
                 view->transport ? view->transport : "LOST",
                 sizeof(s->reconnect_transport));
    SAFE_STRNCPY(s->reconnect_encryption,
                 view->encryption ? view->encryption : "WAITING",
                 sizeof(s->reconnect_encryption));
    SAFE_STRNCPY(s->reconnect_handshake,
                 view->handshake ? view->handshake : "WAITING",
                 sizeof(s->reconnect_handshake));
    SAFE_STRNCPY(s->reconnect_protocol,
                 view->protocol ? view->protocol : "WAITING",
                 sizeof(s->reconnect_protocol));
    SAFE_STRNCPY(s->reconnect_error,
                 view->last_error ? view->last_error : "connection closed",
                 sizeof(s->reconnect_error));
    s->reconnect = *view;
    s->reconnect.target = s->reconnect_target;
    s->reconnect.transport = s->reconnect_transport;
    s->reconnect.encryption = s->reconnect_encryption;
    s->reconnect.handshake = s->reconnect_handshake;
    s->reconnect.protocol = s->reconnect_protocol;
    s->reconnect.last_error = s->reconnect_error;
  }
  s->dirty = true;
}

void ui_session_log(ui_session_t *s, const char *message) {
  if (s && message) {
    session_log_buffer_append(s->logs, message);
    s->dirty = true;
  }
}

asciichat_error_t ui_session_media(ui_session_t *s, const char *data,
                                   size_t length) {
  if (!s || !data || length > UI_CONTROLLER_MAX_FRAME_BYTES)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid session media frame");
  frame_buffer_reset(s->media);
  frame_buffer_append(s->media, data, length);
  s->dirty = true;
  return ASCIICHAT_OK;
}

static bool ui_session_logs_key_sized(keyboard_key_t key, terminal_size_t size);

ui_session_action_t ui_session_input(ui_session_t *s, keyboard_key_t key) {
  if (!s)
    return UI_ACTION_NONE;
  if (s->show_logs && ui_session_logs_key_sized(key, s->size)) {
    s->dirty = true;
    return UI_ACTION_LOGS;
  }
  bool retry = s->active == UI_SCREEN_RECONNECT && s->reconnect.can_retry &&
               (key == 'r' || key == 'R');
  ui_session_action_t action =
      retry ? UI_ACTION_RETRY : ui_session_key(key, &s->saved_volume);
  if (action == UI_ACTION_HELP) {
    s->help = !s->help;
    s->show_logs = false;
  } else if (action == UI_ACTION_LOGS) {
    s->show_logs = !s->show_logs;
    s->help = false;
  } else if (action == UI_ACTION_CLOSE && s->show_logs) {
    s->show_logs = false;
    action = UI_ACTION_LOGS;
  } else if (action == UI_ACTION_CLOSE && s->help) {
    s->help = false;
    action = UI_ACTION_HELP;
  }
  s->dirty = s->dirty || action != UI_ACTION_NONE;
  return action;
}

int ui_session_select_screen(uint32_t visible_screens) {
  for (int screen = UI_SCREEN_COUNT - 1; screen >= 0; --screen)
    if (visible_screens & (1u << (unsigned int)screen))
      return screen;
  return -1;
}

bool ui_session_is_covered(const ui_session_t *s) { return s && s->covered; }

bool ui_session_overlay_active(const ui_session_t *s) {
  return s && (s->loading || s->reconnecting || s->help || s->show_logs ||
               s->covered);
}

size_t ui_session_frame_length(const ui_session_t *s) {
  size_t length = s ? frame_buffer_get_length(s->frame) : 0;
  return length ? length - 1 : 0;
}

uint64_t ui_session_next_frame_ns(const ui_session_t *s) {
  return s && s->animation.started ? s->splash.animation.next_frame_ns
                                   : UINT64_MAX;
}

void ui_session_draw_help_logo(frame_buffer_t *output, terminal_size_t size,
                               int help_rows, double animation_seconds) {
  const int top = (size.rows - help_rows) / 2;
  const terminal_color_mode_t mode = GET_OPTION(color_mode);
  bool colors =
      mode != TERM_COLOR_NONE && GET_OPTION(color) != COLOR_SETTING_FALSE &&
      !GET_OPTION(strip_ansi) &&
      (mode != TERM_COLOR_AUTO ||
       detect_terminal_capabilities(options_terminal_settings()).color_level !=
           TERM_COLOR_NONE);
  frame_buffer_printf(output, "\033[%d;1H", top + 2);
  invitation_render_logo(output, size.cols, (int)(animation_seconds * 60),
                         colors, false);
}

const char *ui_session_render(ui_session_t *s, const ui_session_view_t *view,
                              uint64_t now_ns) {
  if (!s || !view)
    return NULL;
  bool changed = s->active != view->screen;
  s->active = view->screen;
  bool covered = view->screen >= 0 && ui_too_small(s->size, view->minimum);
  bool transition = changed || covered != s->covered ||
                    s->size.cols != s->presented_size.cols ||
                    s->size.rows != s->presented_size.rows ||
                    view->minimum.cols != s->minimum.cols ||
                    view->minimum.rows != s->minimum.rows;
  s->covered = covered;
  bool visible =
      (view->screen == UI_SCREEN_SPLASH ||
       view->screen == UI_SCREEN_RECONNECT || view->screen == UI_SCREEN_HELP ||
       view->screen == UI_SCREEN_MDNS) &&
      !covered;
  if (visible != s->animation.visible) {
    // Account for the elapsed interval under the old visibility before changing
    // it, so resuming after an idle modal does not advance a paused animation.
    if (animation_update(&s->animation, now_ns, &s->splash.animation) !=
        ASCIICHAT_OK)
      return NULL;
    animation_set_visible(&s->animation, visible);
  }
  if (animation_update(&s->animation, now_ns, &s->splash.animation) !=
      ASCIICHAT_OK)
    return NULL;
  if (view->screen < 0 || !view->draw)
    return NULL;
  bool animated = visible && s->splash.animation.changed;
  bool refresh =
      view->refresh_ns && now_ns - s->last_render_ns >= view->refresh_ns;
  if (covered ? !(transition || s->dirty)
              : !(transition || s->dirty || view->dirty || animated || refresh))
    return NULL;
  s->dirty = false;
  s->presented_size = s->size;
  s->minimum = view->minimum;
  s->last_render_ns = now_ns;
  frame_buffer_reset(s->frame);
  if (transition || view->clear) {
    frame_buffer_append(s->frame, "\033[0m", 4);
    frame_buffer_clear_screen(s->frame);
  }
  if (covered)
    ui_too_small_render(s->frame, s->size, view->minimum);
  else {
    // Hide the cursor in the submitted media frame, before moving it to draw
    // the art. A separate stdout write can be reordered against presentation,
    // and cached visibility becomes stale when another screen shows the cursor.
    if (view->screen == UI_SCREEN_MEDIA)
      frame_buffer_append(s->frame, "\033[?25l", 6);
    if (view->screen == UI_SCREEN_HELP && !view->host_draws_help_logo)
      ui_session_draw_help_logo(s->frame, s->size, view->minimum.rows,
                                s->splash.animation.seconds);
    view->draw(s->frame, s->size, &s->splash.animation, view->context);
  }
  frame_buffer_append(s->frame, "\0", 1);
  return frame_buffer_get_content(s->frame);
}

static void draw_help(frame_buffer_t *output, terminal_size_t size,
                      const animation_sample_t *animation, void *context) {
  (void)size;
  (void)animation;
  const char *text = context;
  frame_buffer_append(output, text, strlen(text));
}

static void draw_splash(frame_buffer_t *output, terminal_size_t size,
                        const animation_sample_t *animation, void *context) {
  ui_session_t *s = context;
  s->splash.animation = *animation;
  ui_session_splash_render(output, size, &s->splash);
}

static void draw_reconnect(frame_buffer_t *output, terminal_size_t size,
                           const animation_sample_t *animation, void *context) {
  ui_session_t *s = context;
  asciichat_error_t result = ui_reconnect_render(
      output, size, &s->reconnect, (uint64_t)(animation->seconds * 60.0));
  if (result != ASCIICHAT_OK)
    SET_ERRNO(result, "Cannot render reconnect view");
}

void ui_session_logs_render(frame_buffer_t *output, terminal_size_t size,
                            ui_session_t *s) {
  char detail[TUI_SESSION_DETAIL_BUFFER_SIZE];
  size_t offset = terminal_screen_logs_offset();
  char offset_text[TUI_SESSION_OFFSET_TEXT_BUFFER_SIZE];
  snprintf(offset_text, sizeof(offset_text), "%zu", offset);
  const char *colored_offset = colored_string(LOG_COLOR_FATAL, offset_text);
  snprintf(detail, sizeof(detail), "%s | %s rows from tail",
           ui_status_log_controls(), colored_offset);
  ui_status_t status = {
      .mode_name = "", .start_time = s->started, .detail = detail};
  terminal_screen_config_t config = {.fixed_header_lines = 4,
                                     .render_header = ui_status_render_header,
                                     .user_data = &status,
                                     .show_logs = true};
  terminal_screen_compose(output, size, &config, s->logs);
}

static bool ui_session_logs_key_sized(keyboard_key_t key,
                                      terminal_size_t size) {
  if (key == KEY_ESCAPE && log_search_is_active()) {
    log_search_exit_mode(false);
    return true;
  }
  if (log_search_should_handle(key)) {
    log_search_handle_key(key);
    return true;
  }
  if (terminal_screen_logs_handle_key_sized(key, size))
    return true;
  // Client-like log screens own these keys while the renderer is hidden.
  // Search and log navigation take precedence over rendering shortcuts.
  switch ((int)key) {
  case 'c':
  case 'C':
  case 'r':
  case 'R':
  case 'S':
  case 'f':
  case 'F':
  case 'x':
  case 'X':
  case 'y':
  case 'Y':
  case '1':
  case '2':
  case '3':
  case 'w':
  case 'W':
  case 'z':
  case 'Z':
  case '-':
    return true;
  default:
    break;
  }
  return false;
}

bool ui_session_logs_key(keyboard_key_t key) {
  return ui_session_logs_key_sized(key, ui_controller_size());
}

static void draw_logs(frame_buffer_t *output, terminal_size_t size,
                      const animation_sample_t *animation, void *context) {
  (void)animation;
  ui_session_logs_render(output, size, context);
}

static void draw_media(frame_buffer_t *output, terminal_size_t size,
                       const animation_sample_t *animation, void *context) {
  (void)size;
  (void)animation;
  ui_session_t *s = context;
  frame_buffer_append(output, frame_buffer_get_content(s->media),
                      frame_buffer_get_length(s->media));
}

const char *ui_session_tick(ui_session_t *s, uint64_t now_ns) {
  if (!s)
    return NULL;
  if (!s->dirty && !s->show_logs && !s->help && !s->loading &&
      !s->reconnecting && s->active == UI_SCREEN_MEDIA)
    return NULL;
  uint32_t visible = 1u << (unsigned int)UI_SCREEN_MEDIA;
  if (s->loading)
    visible |= 1u << (unsigned int)UI_SCREEN_SPLASH;
  if (s->reconnecting)
    visible |= 1u << (unsigned int)UI_SCREEN_RECONNECT;
  if (s->show_logs)
    visible |= 1u << (unsigned int)UI_SCREEN_LOGS;
  if (s->help)
    visible |= 1u << (unsigned int)UI_SCREEN_HELP;
  ui_session_view_t view = {.screen = ui_session_select_screen(visible),
                            .minimum = {1, 1},
                            .clear = !s->help,
                            .context = s};
  char *help = NULL;
  if (view.screen == UI_SCREEN_HELP) {
    help = ui_session_help_render(s->size, true, true, &view.minimum);
    if (!help)
      return NULL;
    view.draw = draw_help;
    view.context = help;
  } else if (view.screen == UI_SCREEN_LOGS) {
    view.minimum = (terminal_size_t){.cols = 40, .rows = 6};
    view.refresh_ns = 100000000;
    view.draw = draw_logs;
  } else if (view.screen == UI_SCREEN_SPLASH) {
    view.minimum = (terminal_size_t){.cols = 52, .rows = 10};
    view.draw = draw_splash;
  } else if (view.screen == UI_SCREEN_RECONNECT) {
    view.minimum = ui_reconnect_minimum();
    view.refresh_ns = 125000000;
    view.draw = draw_reconnect;
  } else {
    view.draw = draw_media;
    if (s->dirty && frame_buffer_get_length(s->media))
      s->presentation_times[s->presentation_index++ % 120] = now_ns;
  }
  const char *frame = ui_session_render(s, &view, now_ns);
  ui_session_help_free(help);
  return frame;
}

void ui_session_clear(ui_session_t *s) {
  if (s) {
    frame_buffer_reset(s->media);
    s->help = false;
    s->show_logs = false;
    s->dirty = true;
  }
}

terminal_size_t ui_session_size(const ui_session_t *s) {
  return s ? s->size : (terminal_size_t){.cols = 80, .rows = 24};
}

void ui_session_redraw(ui_session_t *s) {
  if (s)
    s->dirty = true;
}

void ui_session_capture_logs(ui_session_t *s) {
  if (s)
    log_set_session_log_buffer(s->logs);
}

/** @} */
