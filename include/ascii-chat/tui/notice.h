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
#include <ascii-chat/log/log.h>
#include <ascii-chat/ui/frame_buffer.h>
#include <libplatform/question.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  UI_NOTICE_INFO,
  UI_NOTICE_WARNING,
  UI_NOTICE_DANGER,
  UI_NOTICE_FATAL,
  UI_NOTICE_SUCCESS
} ui_notice_severity_t;

/** Append a complete box, or measure it when buffer is NULL. Returns its row
 * count. Text is plain UTF-8. Terminal control characters are made visible,
 * never executed.
 */
ASCIICHAT_API int ui_notice_render(frame_buffer_t *buffer, const char *text,
                                   ui_notice_severity_t severity, int cols,
                                   bool unicode, bool color);

/** Present a notice without changing authentication or input policy. */
ASCIICHAT_API asciichat_error_t ui_notice_present(ui_notice_severity_t severity,
                                                  const char *text);

/** Show a first-use notice until the user dismisses it. */
asciichat_error_t ui_notice_present_first_use(const char *title,
                                              const char *text,
                                              const char *marker_path);
/** Record which first-use page reached the terminal after a successful frame.
 */
void ui_notice_frame_presented(const void *snapshot);
bool ui_notice_is_first_use(const void *snapshot);
typedef enum {
  UI_NOTICE_KEY_ORDINARY,
  UI_NOTICE_KEY_HANDLED,
  UI_NOTICE_KEY_HELP,
  UI_NOTICE_KEY_DISMISS,
  UI_NOTICE_KEY_COMPLETE
} ui_notice_key_result_t;
ui_notice_key_result_t ui_notice_first_use_key(const void *snapshot, int key);
void ui_notice_first_use_complete(const void *snapshot);

/** Explicitly styled yes/no prompt; default remains No. */
#ifdef EMSCRIPTEN_BUILD
#include <libplatform/question.h>
static inline bool ui_notice_confirm(ui_notice_severity_t severity,
                                     const char *text,
                                     unsigned timeout_seconds) {
  (void)severity;
  return platform_prompt_yes_no_timeout(text, false, timeout_seconds);
}
#else
ASCIICHAT_API bool ui_notice_confirm(ui_notice_severity_t severity,
                                     const char *text,
                                     unsigned timeout_seconds);
#endif
#ifdef EMSCRIPTEN_BUILD
static inline bool ui_notice_confirm_kind(ui_prompt_kind_t kind,
                                          ui_notice_severity_t severity,
                                          const char *text,
                                          unsigned timeout_seconds) {
  (void)kind;
  return ui_notice_confirm(severity, text, timeout_seconds);
}
#else
ASCIICHAT_API bool ui_notice_confirm_kind(ui_prompt_kind_t kind,
                                          ui_notice_severity_t severity,
                                          const char *text,
                                          unsigned timeout_seconds);
#endif
ASCIICHAT_API ui_prompt_kind_t ui_notice_prompt_kind(void);
ui_notice_severity_t ui_notice_prompt_severity(void);
ASCIICHAT_API void ui_notice_dismiss(void);
const char *ui_notice_title(const void *snapshot);

/** File/JSON logging stays undecorated; terminal presentation uses the notice
 * renderer. */
ASCIICHAT_API void ui_notice_log(ui_notice_severity_t severity,
                                 const char *file, int line, const char *func,
                                 const char *title, const char *format, ...)
    __attribute__((format(printf, 6, 7)));
#define NOTICE(severity, title, ...)                                           \
  ui_notice_log(UI_NOTICE_##severity, __FILE__, __LINE__, __func__, title,     \
                __VA_ARGS__)

/** Informational user output independent of log level; quiet, grep and JSON
 * still apply. */
ASCIICHAT_API void ui_notice_announce(const char *file, int line,
                                      const char *func, const char *title,
                                      const char *format, ...)
    __attribute__((format(printf, 5, 6)));
#define NOTICE_ANNOUNCE(title, ...)                                            \
  ui_notice_announce(__FILE__, __LINE__, __func__, title, __VA_ARGS__)

/** Controller teardown writes pending notices to scrollback before releasing
 * them. */
void ui_notice_flush_snapshot(int fd, const void *snapshot);

#ifdef __cplusplus
}
#endif

/** @} */
