/**
 * @weakgroup platform
 * @{
 */

/**
 * @file
 * @ingroup platform
 * @brief Application-level callbacks for library code
 *
 * Allows lib/ code to call application-level functions without direct
 * dependency.
 */

#ifndef APP_CALLBACKS_H
#define APP_CALLBACKS_H

#include <ascii-chat/api.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*app_debug_write_fn)(const char *text, void *context);

typedef struct {
  // Exit signals
  bool (*should_exit)(void);
  void (*signal_exit)(void);

  // Platform timing / wait helpers
  uint64_t (*platform_get_monotonic_time_us)(void);
  void (*platform_sleep_ms)(unsigned int ms);
  void (*platform_pump_events)(void);

  // Audio
  void (*audio_stop_thread)(void);
  void (*captions_submit)(const float *samples, size_t count);
  void (*captions_finish)(void);
  void (*captions_reset)(void);
  void (*captions_media_text)(const char *cue);
  bool (*captions_toggle)(void);
  bool (*captions_snapshot)(char *text, size_t capacity);

  app_debug_write_fn write_sync_state;
  app_debug_write_fn write_memory_report;
  app_debug_write_fn write_backtrace;
  void *debug_context;
  /**
   */
} app_callbacks_t;

/**
 * @brief Callbacks and operations used by app callbacks.
 * Register application callbacks
 */
ASCIICHAT_API void app_callbacks_register(const app_callbacks_t *callbacks);

/**
 * Get registered callbacks (returns NULL if not registered)
 */
ASCIICHAT_API const app_callbacks_t *app_callbacks_get(void);

/** Offer decoded PCM to the application's optional live caption worker. */
static inline void app_caption_audio(const float *samples, size_t count) {
  const app_callbacks_t *callbacks = app_callbacks_get();
  if (callbacks && callbacks->captions_submit)
    callbacks->captions_submit(samples, count);
}

/* ============================================================================
 * Convenience Macros for Safe Callback Invocation
 * ============================================================================
 */

/**
 * Call a void(void) callback safely
 * Usage: APP_CALLBACK_VOID(audio_stop_thread)
 */
#define APP_CALLBACK_VOID(callback_name)                                       \
  do {                                                                         \
    const app_callbacks_t *__cb = app_callbacks_get();                         \
    if (__cb && __cb->callback_name) {                                         \
      __cb->callback_name();                                                   \
    }                                                                          \
  } while (0)

/**
 * Call a void(void) callback and return bool
 * Usage: bool result = APP_CALLBACK_BOOL(should_exit)
 */
#if defined(_MSC_VER)
static inline bool app_callback_bool(bool (*callback)(void)) {
  return callback ? callback() : false;
}

static inline uint64_t app_callback_uint64(uint64_t (*callback)(void)) {
  return callback ? callback() : 0ULL;
}

#define APP_CALLBACK_BOOL(callback_name)                                       \
  app_callback_bool(app_callbacks_get() ? app_callbacks_get()->callback_name   \
                                        : NULL)

#define APP_CALLBACK_UINT64(callback_name)                                     \
  app_callback_uint64(app_callbacks_get() ? app_callbacks_get()->callback_name \
                                          : NULL)
#else
#define APP_CALLBACK_BOOL(callback_name)                                       \
  ({                                                                           \
    const app_callbacks_t *__cb = app_callbacks_get();                         \
    (__cb && __cb->callback_name) ? __cb->callback_name() : false;             \
  })

/**
 * Call a uint64_t(void) callback
 * Usage: uint64_t now = APP_CALLBACK_UINT64(platform_get_monotonic_time_us)
 */
#define APP_CALLBACK_UINT64(callback_name)                                     \
  ({                                                                           \
    const app_callbacks_t *__cb = app_callbacks_get();                         \
    (__cb && __cb->callback_name) ? __cb->callback_name() : 0ULL;              \
  })
#endif

/**
 * Call a void(unsigned int) callback
 * Usage: APP_CALLBACK_VOID_UINT(platform_sleep_ms, ms)
 */
#define APP_CALLBACK_VOID_UINT(callback_name, value)                           \
  do {                                                                         \
    const app_callbacks_t *__cb = app_callbacks_get();                         \
    if (__cb && __cb->callback_name) {                                         \
      __cb->callback_name(value);                                              \
    }                                                                          \
  } while (0)

#endif

#ifdef __cplusplus
}
#endif

/** @} */
