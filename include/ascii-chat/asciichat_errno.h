/**
 * @weakgroup error
 * @{
 */

#pragma once
/**
 * @file
 * @ingroup error
 * @brief Synchronized per-thread pending error stacks and value snapshots.
 * SET_ERRNO pushes, CLEAR_ERRNO pops. Recovery scopes resolve one attempt's
 * errors. See docs/topics/errno.dox for ownership and capacity contracts.
 */

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define ASCIICHAT_ERROR_COUNTER_CAPACITY 256

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define ASCIICHAT_BACKTRACE_FRAME_CAPACITY 32

// The common utilities reference asciichat_error_t through this header.
#include "common/error_codes.h"
#include <ascii-chat/api.h>

#include "common.h"
#include "log/log.h"
#include <libplatform/debug/backtrace.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ASCIICHAT_ERRNO_MESSAGE_MAX 1024
#define ASCIICHAT_ERRNO_MAX_DEPTH 64
#define ASCIICHAT_ERRNO_MAX_THREADS 256
#define ASCIICHAT_ERRNO_MAX_FRAMES 1024
#define ASCIICHAT_ERRNO_HISTORY_SIZE 128

/** Format "message: description (code=N)"; NULL/empty message returns
 * only "description (code=N)". Allocation-free and thread-local;
 * the returned string survives the next seven calls on this thread. Copy it
 * for longer storage. Message text is limited to ASCIICHAT_ERRNO_MESSAGE_MAX-1
 * bytes; the code and meaning are retained. An existing matching suffix is not
 * duplicated. This is plain text: use SET_ERRNO(code, "%s", formatted), never
 * pass formatted text as the printf format. SET_ERRNO already logs code/meaning
 * automatically, so callers normally supply only their contextual message.
 */
ASCIICHAT_API const char *asciichat_error_format(const char *message,
                                                 asciichat_error_t code);

/** A self-contained value snapshot. Source locations refer to static compiler
 * strings; messages and raw addresses are copied. Printing symbolizes and frees
 * a private backtrace. Struct assignment is safe; no destroy call is needed.
 */
typedef struct {
  asciichat_error_t code;
  const char *file;
  int line;
  const char *function;
  char context_message[ASCIICHAT_ERRNO_MESSAGE_MAX];
  uint64_t timestamp;  ///< Microseconds since epoch, for logs.
  uint64_t created_ns; ///< Monotonic time, for age.
  uint64_t error_id;
  uint64_t cause_id;
  uint64_t thread_id;
  uint64_t generation;
  int system_errno;
  int wsa_error;
  backtrace_t backtrace;
  bool has_system_error;
  bool has_wsa_error;
  bool message_truncated;
  /**
   * @brief This is the handoff point for backtrace. Callers fill `symbols`,
   * `count`, `tried_symbolize` before passing it on; consumers read the values
   * during the operation and return ownership only where the member contract
   * explicitly says they do.
   * @brief asciichat error context is intentionally a small, concrete record.
   * Fields such as `code`, `file`, `line`, `function` give callers the identity
   * and current value they need. It is normally borrowed from, or owned by, the
   * surrounding subsystem—not independently managed.
   */
} asciichat_error_context_t;

typedef enum {
  ASCIICHAT_ERRNO_HANDLED,
  ASCIICHAT_ERRNO_DISMISSED,
  ASCIICHAT_ERRNO_THREAD_EXIT,
  ASCIICHAT_ERRNO_OVERFLOW,
} asciichat_errno_outcome_t;

typedef struct {
  asciichat_error_context_t context;
  uint64_t resolved_ns;
  asciichat_errno_outcome_t outcome;
  /**
   */
} asciichat_errno_history_t;

/** Checkpoints use IDs, not depths, so concurrent removals cannot invalidate
 * them. */
/**
 * @brief When code needs to work with asciichat errno snapshot, it keeps
 * `total`, `copied` here instead of scattering it across globals.
 * Initialization establishes the handles and sizes; teardown must release any
 * allocation, lock, thread, or callback context recorded in those fields.
 */
/**
 * @brief The useful part of asciichat errno scope is in `thread_id`,
 * `generation`, `after_id`, `previous_after_id`: together they describe what is
 * pending, who owns it, and how much data is valid. Keep the object with its
 * parent operation and use the parent cleanup path.
 */
typedef struct {
  uint64_t thread_id;
  uint64_t generation;
  uint64_t after_id;
  uint64_t previous_after_id;
} asciichat_errno_scope_t;

typedef struct {
  size_t total;
  size_t copied;
} asciichat_errno_snapshot_t;

typedef struct {
  uint64_t error_counts[ASCIICHAT_ERROR_COUNTER_CAPACITY];
  uint64_t total_errors;
  uint64_t last_error_time;
  asciichat_error_t last_error_code;
  uint64_t dropped_errors;
  uint64_t overwritten_history;
  size_t pending_errors;
  size_t registered_threads;
  /**
   * @brief This is the handoff point for asciichat errno history. Callers fill
   * `context`, `resolved_ns`, `outcome` before passing it on; consumers read
   * the values during the operation and return ownership only where the member
   * contract explicitly says they do.
   * @brief For asciichat error stats, this is the live record that ties
   * `total_errors`, `last_error_time`, `last_error_code`, `dropped_errors`
   * together. The owning code creates it, updates it while work is active, and
   * releases its handles and pointed-to storage before freeing the record.
   */
} asciichat_error_stats_t;

#ifdef __cplusplus
extern "C" {
#endif

ASCIICHAT_API asciichat_error_t errno_set(asciichat_error_t code,
                                          const char *file, int line,
                                          const char *function,
                                          const char *message);
ASCIICHAT_API asciichat_error_t errno_set_with_message(asciichat_error_t code,
                                                       const char *file,
                                                       int line,
                                                       const char *function,
                                                       const char *format, ...);
ASCIICHAT_API asciichat_error_t
errno_set_with_system_error(asciichat_error_t code, const char *file, int line,
                            const char *function, int sys_errno);
ASCIICHAT_API asciichat_error_t errno_set_with_system_error_and_message(
    asciichat_error_t code, const char *file, int line, const char *function,
    int sys_errno, const char *format, ...);
ASCIICHAT_API asciichat_error_t errno_set_with_wsa_error(asciichat_error_t code,
                                                         const char *file,
                                                         int line,
                                                         const char *function,
                                                         int wsa_error);

// Arguments evaluate once. Capture errno before evaluating message arguments.
#define SET_ERRNO(code, ...)                                                   \
  errno_set_with_message((code), __FILE__, __LINE__, __func__, __VA_ARGS__)
#define SET_ERRNO_SYS(code, ...)                                               \
  errno_set_with_system_error_and_message((code), __FILE__, __LINE__,          \
                                          __func__, platform_get_last_error(), \
                                          __VA_ARGS__)

ASCIICHAT_API bool errno_has(asciichat_error_context_t *context);
ASCIICHAT_API bool errno_has_thread_error(uint64_t thread_id,
                                          asciichat_error_context_t *context);
ASCIICHAT_API bool errno_has_code(asciichat_error_t code);
ASCIICHAT_API bool errno_has_code_tid(uint64_t thread_id,
                                      asciichat_error_t code);
/** Copy the newest error belonging to this operation, without consuming it. */
ASCIICHAT_API bool errno_peek_since(asciichat_errno_scope_t scope,
                                    asciichat_error_context_t *out);
/** Import an owned value snapshot into the caller's stack, linking to its
 * original ID. Synchronization of snapshot transfer belongs to the operation
 * owner. */
ASCIICHAT_API asciichat_error_t
errno_import(const asciichat_error_context_t *cause);
ASCIICHAT_API bool errno_has_code_since(asciichat_errno_scope_t scope,
                                        asciichat_error_t code);
ASCIICHAT_API bool errno_has_wsa_error(void);
ASCIICHAT_API bool errno_scope_is_clean(asciichat_errno_scope_t scope);
ASCIICHAT_API void errno_print_chain(uint64_t thread_id, uint64_t error_id);
ASCIICHAT_API asciichat_error_t errno_get(void);
ASCIICHAT_API asciichat_error_t errno_get_thread_error(uint64_t thread_id);
ASCIICHAT_API void errno_clear(void);
ASCIICHAT_API void errno_clear_all(void);
ASCIICHAT_API void errno_clear_thread_error(uint64_t thread_id);
ASCIICHAT_API void errno_clear_thread_errors(uint64_t thread_id);
ASCIICHAT_API bool errno_clear_if_top(uint64_t thread_id, uint64_t generation,
                                      uint64_t error_id);
/** Clear one displayed pending frame when its thread generation and ID still
 * match. */
ASCIICHAT_API bool errno_clear_if_current(uint64_t thread_id,
                                          uint64_t generation,
                                          uint64_t error_id);
// Observe a suboperation without severing its causal link to the caller.
ASCIICHAT_API asciichat_errno_scope_t errno_checkpoint(void);
ASCIICHAT_API asciichat_errno_scope_t errno_scope_begin(void);
ASCIICHAT_API void errno_scope_end(asciichat_errno_scope_t scope,
                                   asciichat_errno_outcome_t outcome);

/** Copy newest-first up to capacity. The result distinguishes total depth from
 * copied frames. */
ASCIICHAT_API asciichat_errno_snapshot_t errno_snapshot(
    uint64_t thread_id, asciichat_error_context_t *out, size_t capacity);
/** Copy registered thread IDs. Returns the total count so truncation is
 * visible. */
ASCIICHAT_API size_t errno_threads_snapshot(uint64_t *out, size_t capacity);
ASCIICHAT_API size_t errno_history_snapshot(asciichat_errno_history_t *out,
                                            size_t capacity);
/** Count distinct unacknowledged pending frames and visible notifications,
 * copying the newest. The count and value come from the same synchronized
 * registry snapshot. */
ASCIICHAT_API size_t errno_title_snapshot(asciichat_error_context_t *latest);
/** Independent, bounded UI notifications. Acknowledgment never changes pending
 * stacks. Enabling starts a fresh terminal session; repeated enable calls
 * preserve the batch. Snapshots are oldest-first. Dismiss only through the last
 * displayed ID so concurrent arrivals remain visible. No callbacks, allocation,
 * or symbolization run on producers.
 */
ASCIICHAT_API void errno_notifications_enable(bool enabled);
/** Stop collecting new notifications while retaining those already queued. */
ASCIICHAT_API void errno_notifications_pause(void);
ASCIICHAT_API bool errno_notifications_pending(void);
ASCIICHAT_API size_t errno_notifications_snapshot(
    asciichat_error_context_t *out, size_t capacity, uint64_t *dropped);
ASCIICHAT_API void errno_notifications_dismiss(uint64_t through_id);
/** Suppress UI notifications on this thread, without suppressing errno
 * storage/logging. */
ASCIICHAT_API bool errno_notifications_suppress(bool suppress);
ASCIICHAT_API void errno_print_stacks(void);
ASCIICHAT_API void errno_print_history(void);
ASCIICHAT_API void errno_print_hash_stats(void);
// Per-thread automatic logging suppression; storage is never suppressed.
ASCIICHAT_API void errno_suppress(bool suppress);
// Idempotent current-thread cleanup. Does not disable other threads.
ASCIICHAT_API void errno_destroy(void);
// Process shutdown, after producers and readers have joined.
ASCIICHAT_API void errno_shutdown(void);
ASCIICHAT_API void errno_request_exit(asciichat_error_t code);
ASCIICHAT_API asciichat_error_t errno_exit_code(void);

ASCIICHAT_API void asciichat_error_stats_init(void);
ASCIICHAT_API void asciichat_error_stats_record(asciichat_error_t code);
ASCIICHAT_API void asciichat_error_stats_print(void);
ASCIICHAT_API void asciichat_error_stats_reset(void);
ASCIICHAT_API asciichat_error_stats_t asciichat_error_stats_get(void);
#ifndef ASCIICHAT_NORETURN
#if defined(_MSC_VER)
#define ASCIICHAT_NORETURN __declspec(noreturn)
#elif defined(__cplusplus)
#define ASCIICHAT_NORETURN [[noreturn]]
#else
#define ASCIICHAT_NORETURN _Noreturn
#endif
#endif
ASCIICHAT_API ASCIICHAT_NORETURN void
asciichat_fatal_with_context(asciichat_error_t code, const char *file, int line,
                             const char *function, const char *format, ...);
ASCIICHAT_API void
asciichat_print_error_context(const asciichat_error_context_t *context);

#define HAS_ERRNO(context) errno_has(context)
#define HAS_ERRNO_CODE(code) errno_has_code(code)
#define HAS_ERRNO_CODE_TID(tid, code) errno_has_code_tid((tid), (code))
#define HAS_ERRNO_CODE_SINCE(scope, code) errno_has_code_since((scope), (code))
#define GET_ERRNO() errno_get()
#define CLEAR_ERRNO() errno_clear()
#define CLEAR_ERRNO_ALL() errno_clear_all()
#define CLEAR_ERRNO_TID(tid) errno_clear_thread_error(tid)
#define CLEAR_ERRNO_ALL_TID(tid) errno_clear_thread_errors(tid)
#define PRINT_ERRNO_CONTEXT(context) asciichat_print_error_context(context)
#define LOG_ERRNO_IF_SET(message)                                              \
  do {                                                                         \
    asciichat_error_context_t _ctx;                                            \
    if (HAS_ERRNO(&_ctx)) {                                                    \
      log_error("%s", (message));                                              \
      errno_print_chain(_ctx.thread_id, _ctx.error_id);                        \
    }                                                                          \
  } while (asciichat_macro_block_continue())
#define LOG_ERRNO_IF_CODE(error_code, message)                                 \
  do {                                                                         \
    asciichat_error_context_t _ctx;                                            \
    if (HAS_ERRNO(&_ctx) && _ctx.code == (error_code)) {                       \
      log_error("%s", (message));                                              \
      errno_print_chain(_ctx.thread_id, _ctx.error_id);                        \
    }                                                                          \
  } while (asciichat_macro_block_continue())
#define PRINT_ERRNO_IF_ERROR() LOG_ERRNO_IF_SET("Pending error")
#ifndef NDEBUG
#define ASSERT_NO_ERRNO_SINCE(scope)                                           \
  do {                                                                         \
    if (!errno_scope_is_clean(scope))                                          \
      FATAL(ERROR_INVALID_STATE,                                               \
            "Successful operation left unresolved errors");                    \
  } while (asciichat_macro_block_continue())
#define ASSERT_NO_ERRNO()                                                      \
  do {                                                                         \
    asciichat_error_context_t _ctx;                                            \
    if (HAS_ERRNO(&_ctx)) {                                                    \
      asciichat_print_error_context(&_ctx);                                    \
      FATAL(_ctx.code, "Unresolved error at operation boundary");              \
    }                                                                          \
  } while (asciichat_macro_block_continue())
#else
#define ASSERT_NO_ERRNO_SINCE(scope) ((void)(scope))
#define ASSERT_NO_ERRNO() ((void)0)
#endif

#ifdef __cplusplus
}
#endif

/** @} */
