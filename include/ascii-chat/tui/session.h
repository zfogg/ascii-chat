/**
 * @weakgroup tui
 * @{
 */

/**
 * @file
 * @ingroup tui
 */

#pragma once

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define TUI_SESSION_SESSION_STRING_BUFFER_SIZE 256
#define TUI_SESSION_UPDATE_NOTIFICATION_BUFFER_SIZE 1024
#define TUI_SESSION_CONNECTION_TARGET_BUFFER_SIZE 512

#include <ascii-chat/api.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/tui/reconnect.h>
#include <ascii-chat/ui/frame_buffer.h>
#include <ascii-chat/video/anim/controller.h>
#include <libplatform/keyboard.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 */
/** Host-independent session views. Hosts own scheduling, input and side
 * effects. */
typedef struct {
  bool enabled;
  bool joining;
  char session_string[TUI_SESSION_SESSION_STRING_BUFFER_SIZE];
} ui_discovery_view_t;

typedef struct {
  ui_discovery_view_t discovery;
  animation_sample_t animation;
  bool use_colors;
  char update_notification[TUI_SESSION_UPDATE_NOTIFICATION_BUFFER_SIZE];
  char connection_target[TUI_SESSION_CONNECTION_TARGET_BUFFER_SIZE];
} ui_splash_view_t;

void ui_session_splash_render(frame_buffer_t *buf, terminal_size_t size,
                              void *view);
/** Returns owned ANSI text, released with SAFE_FREE. */
ASCIICHAT_API char *ui_session_help_render(terminal_size_t size, bool has_media,
                                           bool browser,
                                           terminal_size_t *minimum);
/** Release rendered help with the same allocator that created it. */
ASCIICHAT_API void ui_session_help_free(char *text);
char *ui_session_context_help_render(terminal_size_t size, ui_screen_t screen,
                                     terminal_size_t *minimum);

typedef enum {
  UI_ACTION_NONE,
  UI_ACTION_SETTINGS,
  UI_ACTION_HELP,
  UI_ACTION_CLOSE,
  UI_ACTION_SEEK_BACK,
  UI_ACTION_SEEK_FORWARD,
  UI_ACTION_PAUSE,
  UI_ACTION_VOLUME,
  UI_ACTION_DEBUG,
  UI_ACTION_LOGS,
  UI_ACTION_TOGGLE_MEDIA,
  UI_ACTION_QUIT,
  UI_ACTION_FORCE_QUIT,
  UI_ACTION_RETRY,
  UI_ACTION_CAPTIONS
} ui_session_action_t;

/** Mutates shared options for settings keys; returns an action for the host. */
ui_session_action_t ui_session_key(keyboard_key_t key, double *saved_volume);

typedef struct ui_session ui_session_t;
terminal_size_t ui_session_size(const ui_session_t *session);
/** A borrowed view, valid for the duration of ui_session_render(). Hosts retain
 * @brief The useful part of ui session view is in `screen`, `minimum`, `dirty`,
 * `clear`: together they describe what is pending, who owns it, and how much
 * data is valid. Keep the object with its parent operation and use the parent
 * cleanup path.
 * @brief The useful part of ui session view is in `screen`, `minimum`, `dirty`,
 * `clear`: together they describe what is pending, who owns it, and how much
 * data is valid. Keep the object with its parent operation and use the parent
 * cleanup path. snapshots and serialize access to a session; callbacks must not
 * recurse into its renderer. The runtime owns selection policy, transitions and
 * animation.
 */
typedef void (*ui_session_draw_fn)(frame_buffer_t *output, terminal_size_t size,
                                   const animation_sample_t *animation,
                                   void *context);
typedef struct {
  int screen;
  terminal_size_t minimum;
  bool dirty;
  bool clear;
  bool host_draws_help_logo;
  uint64_t refresh_ns;
  ui_session_draw_fn draw;
  void *context;
} ui_session_view_t;

/** Highest visible screen from the common priority order, or -1. */
int ui_session_select_screen(uint32_t visible_screens);
/** Present a host view through the same compositor used by ui_session_tick().
 * A screen of -1 hides presentation. NULL means no redraw is required.
 */
const char *ui_session_render(ui_session_t *session,
                              const ui_session_view_t *view, uint64_t now_ns);
void ui_session_draw_help_logo(frame_buffer_t *output, terminal_size_t size,
                               int help_rows, double animation_seconds);
bool ui_session_is_covered(const ui_session_t *session);
ASCIICHAT_API bool ui_session_overlay_active(const ui_session_t *session);
ASCIICHAT_API size_t ui_session_frame_length(const ui_session_t *session);
/** Next visible animation deadline, or UINT64_MAX while animation is
 * paused/hidden. */
ASCIICHAT_API uint64_t ui_session_next_frame_ns(const ui_session_t *session);
ASCIICHAT_API ui_session_t *ui_session_create(void);
ASCIICHAT_API void ui_session_destroy(ui_session_t *session);
ASCIICHAT_API void ui_session_resize(ui_session_t *session, int cols, int rows);
ASCIICHAT_API void ui_session_loading(ui_session_t *session, bool loading,
                                      const char *message);
/** Show the independent reconnect view while the host continues retrying. */
ASCIICHAT_API void ui_session_reconnecting(ui_session_t *session,
                                           bool reconnecting,
                                           const ui_reconnect_view_t *view);
ASCIICHAT_API void ui_session_log(ui_session_t *session, const char *message);
ASCIICHAT_API asciichat_error_t ui_session_media(ui_session_t *session,
                                                 const char *data,
                                                 size_t length);
ASCIICHAT_API ui_session_action_t ui_session_input(ui_session_t *session,
                                                   keyboard_key_t key);
/** No sleeps or I/O. Returned frame remains valid until the next call. NULL
 * means unchanged. */
ASCIICHAT_API const char *ui_session_tick(ui_session_t *session,
                                          uint64_t now_ns);
ASCIICHAT_API void ui_session_clear(ui_session_t *session);
ASCIICHAT_API void ui_session_redraw(ui_session_t *session);
/** Shared live log view, used by the native adapter and browser compositor. */
void ui_session_logs_render(frame_buffer_t *output, terminal_size_t size,
                            ui_session_t *session);
/** Existing server log-search controls; true when consumed. */
bool ui_session_logs_key(keyboard_key_t key);
/** Attach this instance to the module's existing C logger. Detaches on
 * destruction. */
ASCIICHAT_API void ui_session_capture_logs(ui_session_t *session);

#ifdef __cplusplus
}
#endif

/** @} */
