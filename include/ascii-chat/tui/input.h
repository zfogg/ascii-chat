/**
 * @weakgroup tui
 * @{
 */

/**
 * @file
 * @ingroup tui
 */

#pragma once

/** Poll debug controls without waiting for another input reader. */
void ui_input_poll_sync(void);

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define TUI_INPUT_PASTE_BUFFER_SIZE 8192

#include <ascii-chat/api.h>
#include <ascii-chat/tui/controller.h>
#include <libplatform/keyboard.h>
#include <libplatform/question.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Input policy is separate from presentation. Covered controls are consumed
 * and discarded. */
ASCIICHAT_API keyboard_key_t ui_input_read_key(ui_screen_t screen);
keyboard_key_t ui_input_wait_key(ui_screen_t screen, unsigned timeout_ms);
ASCIICHAT_API void ui_input_shutdown(void);

/** Absolute monotonic deadline; user activity never extends it. */
ASCIICHAT_API uint64_t ui_input_deadline(unsigned seconds);
bool ui_input_expired(uint64_t deadline);
void ui_input_timeout_report(unsigned seconds, const char *consequence);

ASCIICHAT_API asciichat_error_t ui_input_prompt(const char *prompt,
                                                char *buffer, size_t max_len,
                                                prompt_opts_t opts);

/** Copy a complete paste event. Invalid/oversized payloads fail without
 * truncation. */
asciichat_error_t ui_input_take_paste(char *buffer, size_t capacity);
/** Editable prompt initialized with buffer contents. */
asciichat_error_t ui_input_prompt_prefilled(const char *prompt, char *buffer,
                                            size_t max_len, prompt_opts_t opts);

/** Begin media text entry without blocking capture or network processing. */
asciichat_error_t ui_input_media_begin(const char *text);
/** Consume the value signaled by KEY_MEDIA_SUBMIT. */
asciichat_error_t ui_input_media_take(char *output, size_t capacity);

/** Server password dialog; cancellation requests normal application shutdown.
 */
asciichat_error_t ui_input_password(const char *target, char *buffer,
                                    size_t capacity, bool incorrect);

/** Caller-serialized collection state; payloads never outlive this object. */
typedef struct {
  bool pasting, invalid, ready;
  char paste[TUI_INPUT_PASTE_BUFFER_SIZE];
  size_t length, head, count;
  keyboard_key_t keys[8192];
} tui_input_events_t;

/** Collect paste boundaries and optional application-classified text bursts.
 * Once ready, the caller consumes/clears paste before reading another event. */
keyboard_key_t tui_input_events_read(tui_input_events_t *state,
                                     keyboard_key_t (*read_key)(void),
                                     bool (*classify_paste)(const char *));

#ifdef __cplusplus
}
#endif

/** @} */
