/**
 * @weakgroup debug_util
 * @{
 */

#pragma once
/**
 * @file
 * @ingroup debug_util
 */
#include <ascii-chat/api.h>
#include <ascii-chat/common/error_codes.h>
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
ASCIICHAT_API void debug_stats_set_main_thread_id(void);
uint64_t debug_stats_get_main_thread_id(void);
ASCIICHAT_API asciichat_error_t debug_stats_init(void);
ASCIICHAT_API asciichat_error_t debug_stats_start_thread(void);
void debug_stats_cleanup_thread(void);
ASCIICHAT_API void debug_stats_destroy(void);
bool debug_stats_is_cleanup_in_progress(void);
ASCIICHAT_API void debug_stats_trigger_print(void);
/** Request a deferred memory report from the diagnostics worker.
 * Used by the native POSIX CLI signal handler in non-release builds.
 */
#if !defined(NDEBUG) && !defined(_WIN32) && !defined(__EMSCRIPTEN__)
ASCIICHAT_API
#endif
void debug_stats_trigger_memory_report(void);
void debug_stats_set_memory_report_interval(uint64_t interval_ns);
void debug_stats_print(void);
// Event-loop integration for single-threaded WASM builds.
void debug_stats_poll(void);
#ifdef __cplusplus
}
#endif

/** @} */
