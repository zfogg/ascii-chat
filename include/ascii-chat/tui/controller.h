/**
 * @weakgroup tui
 * @{
 */

/**
 * @file
 * @ingroup tui
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/video/anim/controller.h>
#include <libplatform/terminal.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Maximum complete frame size accepted by the presenter, including cursor
 * controls. */
#define UI_CONTROLLER_MAX_FRAME_BYTES (16 * 1024 * 1024)

/** Rendering priority, from background to modal. */
typedef enum {
  UI_SCREEN_STATUS,
  UI_SCREEN_MEDIA,
  UI_SCREEN_SPLASH,
  UI_SCREEN_RECONNECT,
  UI_SCREEN_RENDER_PROGRESS,
  UI_SCREEN_LOGS,
  UI_SCREEN_ERRNO,
  UI_SCREEN_HELP,
  UI_SCREEN_STATS,
  UI_SCREEN_SYNC,
  UI_SCREEN_MDNS,
  UI_SCREEN_UPDATE,
  UI_SCREEN_NOTICE,
  UI_SCREEN_PROMPT,
  UI_SCREEN_ERROR, // Virtual notification layer; rendered above screens and
                   // below help.
  UI_SCREEN_COUNT
} ui_screen_t;

typedef void (*ui_render_fn)(terminal_size_t size, const void *snapshot);

/** Copies snapshot before returning. Interactive callbacks run on the
 * presentation thread; batch output renders synchronously. Pointer members must
 * remain valid until ui_controller_remove() returns. Callbacks may remove
 * themselves. Callbacks run without the controller mutex. External removal
 * waits for an in-flight callback to finish, so producers must not hold locks
 * needed by that callback while removing its screen.
 */
asciichat_error_t ui_controller_submit(ui_screen_t screen, int fd,
                                       terminal_size_t minimum,
                                       ui_render_fn render,
                                       const void *snapshot, size_t bytes);
ASCIICHAT_API void ui_controller_remove(ui_screen_t screen);
/** Retire a modal and atomically restore its previous interactive owner if
 * still live. Does not steal focus from a screen selected after the modal
 * opened. */
void ui_controller_dismiss(ui_screen_t screen, int previous);
ASCIICHAT_API void ui_controller_shutdown(void);
/** Start interactive title presentation. Producer events never write to the
 * terminal. */
ASCIICHAT_API asciichat_error_t ui_controller_title_start(const char *mode,
                                                          int fd);
typedef enum {
  UI_TITLE_IDLE,
  UI_TITLE_RENDERING,
  UI_TITLE_FINALIZING,
  UI_TITLE_FAILED
} ui_title_render_t;
void ui_controller_title_render(ui_title_render_t phase);
ASCIICHAT_API void ui_controller_title_ready(void);
typedef enum {
  UI_TITLE_ACTIVITY_IDLE,
  UI_TITLE_LOADING_URL,
  UI_TITLE_CONNECTING,
  UI_TITLE_RECONNECTING,
  UI_TITLE_HANDSHAKE,
  UI_TITLE_NEGOTIATING,
  UI_TITLE_RECEIVING,
  UI_TITLE_CREATING_SESSION,
  UI_TITLE_JOINING_SESSION,
  UI_TITLE_WAITING_PEERS
} ui_title_activity_t;
ASCIICHAT_API void ui_controller_title_activity(ui_title_activity_t activity);
/** Current connection or session activity published by the host. */
ui_title_activity_t ui_controller_get_title_activity(void);
void ui_controller_title_discovery(bool has_session, bool joining);
/** Keep a complete terminal protocol packet and its flush separate from title
 * updates. Call outside presentation callbacks; application shutdown must
 * follow packet completion. */
void ui_controller_packet_begin(void);
void ui_controller_packet_end(void);
/** Stop presentation and restore cursor visibility on an interactive terminal.
 */
ASCIICHAT_API void ui_controller_restore_terminal(void);
/** Restore terminal output without acquiring controller/UI locks. */
ASCIICHAT_API void ui_controller_restore_terminal_output(void);
/** Return true if shutdown detected a blocked terminal output writer. */
ASCIICHAT_API bool ui_controller_output_blocked(void);
ASCIICHAT_API void ui_controller_redraw(void);

/** Invalidate a media snapshot already queued for presentation. */
void ui_controller_invalidate_media(void);
/** Show volume feedback for 1.5 seconds after a volume or mute control is used.
 */
void ui_controller_show_volume(void);
void ui_controller_toggle_logs(void);
void ui_controller_hide_logs(void);
/** Atomic query, safe for interrupt handling. */
bool ui_controller_is_blocked(void);
/** Lock-free query for console logging, including logs from rendering
 * callbacks. */
bool ui_controller_is_presenting(void);
bool ui_controller_is_owner(void);
terminal_size_t ui_controller_size(void);
/** Read-only presentation state. Input policy belongs to tui/input.h. */
typedef struct {
  int screen;
  bool covered;
} ui_presentation_state_t;
ui_presentation_state_t ui_controller_state(void);
/** Last published screen priority; does not acquire application locks. */
int ui_controller_current_screen(void);
/** Output descriptor owned by the active screen, or stdout when none is active.
 */
int ui_controller_active_fd(void);
/** One interactive screen replaces the previous one; sync can switch without
 * application locks. */
int ui_controller_interactive_screen(void);
void ui_controller_select_interactive(int screen);

/** Final output sink. Live screen writes must originate in a presentation
 * callback. Other terminal text is suppressed while a screen owns the terminal;
 * non-TTY output remains synchronous.
 */
ASCIICHAT_API asciichat_error_t ui_controller_write(int fd, const char *data,
                                                    size_t len);

/** Return the largest prefix of a chunk that does not end in a UTF-8
 * continuation byte. */
size_t ui_controller_trim_utf8_chunk(const char *data, size_t length);
/** Retire live screens and synchronously render final text before the caller
 * exits. */
ASCIICHAT_API void ui_controller_finish(int fd, const char *data, size_t len);

/** Publish an owned copy of an already rendered frame. */
ASCIICHAT_API asciichat_error_t ui_controller_present(ui_screen_t screen,
                                                      int fd,
                                                      terminal_size_t minimum,
                                                      const char *data,
                                                      size_t len);

asciichat_error_t ui_controller_printf(int fd, const char *format, ...);

/** Animation sample owned by the common runtime during a presentation callback.
 */
const animation_sample_t *ui_controller_animation_sample(void);

/** Redraw retained media without treating it as a newly acquired frame for FPS.
 */
asciichat_error_t ui_controller_present_retained(ui_screen_t screen, int fd,
                                                 terminal_size_t minimum,
                                                 const char *data, size_t len);

/** Carry the acquisition start time with the next media snapshot on this
 * producer thread. */
void ui_controller_frame_acquired_at(uint64_t started_ns);
/** Set the target FPS displayed by the media overlay. */
void ui_controller_set_effective_fps(unsigned int fps);

/** Start terminal interaction without publishing a background screen. */
asciichat_error_t ui_controller_start_terminal(int fd);
bool ui_controller_screen_live(ui_screen_t screen);
/** Handle input for a first-use notice, retaining its snapshot while it is
 * used. */
bool ui_controller_first_use_key(int key);

#ifdef __cplusplus
}
#endif

/** @} */
