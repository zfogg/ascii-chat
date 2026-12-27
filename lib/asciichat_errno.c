/**
 * @file
 * @ingroup error
 * @brief Bounded, synchronized error stacks with allocation-free recording.
 */

/**
 * @weakgroup error
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define ASCIICHAT_ERRNO_SUFFIX_BUFFER_SIZE 256

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define ERROR_RENDER_SLOT_COUNT 8

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/debug/backtrace.h>
#include <ascii-chat/log/io.h>
#include <ascii-chat/otel.h>
#include <ascii-chat/source_root.h>
#include <ascii-chat/tui/notice.h>
#include <ascii-chat/util/path.h>
#include <ascii-chat/util/time.h>
#include <inttypes.h>
#include <libplatform/atomic.h>
#include <libplatform/backtrace.h>
#include <libplatform/errno.h>
#include <libplatform/thread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define ERRNO_BUCKETS 257
#define NO_FRAME (-1)
#define RESERVED_FRAMES (2 * ASCIICHAT_ERRNO_MAX_THREADS)
_Static_assert(ASCIICHAT_ERRNO_MAX_FRAMES > RESERVED_FRAMES,
               "Reserve root/latest slots for every thread");

typedef struct {
  asciichat_error_context_t context;
  int next;
  bool used;
  /**
   * @brief error frame is intentionally a small, concrete record. Fields such
   * as `context`, `next`, `used` give callers the identity and current value
   * they need. It is normally borrowed from, or owned by, the surrounding
   * subsystem—not independently managed.
   */
} error_frame_t;

/**
 * @brief For error thread, this is the live record that ties `id`,
 * `generation`, `top`, `depth` together. The owning code creates it, updates it
 * while work is active, and releases its handles and pointed-to storage before
 * freeing the record.
 */
typedef struct error_thread {
  uint64_t id;
  uint64_t generation;
  int top;
  size_t depth;
  uint64_t cause_after_id;
  struct error_thread *next;
} error_thread_t;

// The error path must work before allocators, logging, and instrumented locks.
// A bounded pool avoids recursive allocation and is reclaimed/zeroed on pop.
// The guard uses the platform atomic implementation without diagnostic hooks.
// No allocation, logging, callback, or symbolization occurs while it is held.
static atomic_t g_guard = {0};
static error_thread_t *g_buckets[ERRNO_BUCKETS];
static error_thread_t g_threads[ASCIICHAT_ERRNO_MAX_THREADS];
static error_frame_t g_frames[ASCIICHAT_ERRNO_MAX_FRAMES];
static asciichat_errno_history_t g_history[ASCIICHAT_ERRNO_HISTORY_SIZE];
static size_t g_history_count;
static size_t g_history_next;
static asciichat_error_stats_t g_stats;
static uint64_t g_next_id;
static uint64_t g_generation;
static int g_free_head;
static bool g_initialized;
static bool g_shutdown;
static asciichat_error_t g_exit_code;
#ifndef EMSCRIPTEN_BUILD
static tls_key_t g_tls_key;
static bool g_tls_ready;
#endif
static PLATFORM_THREAD_LOCAL bool g_recording;
static PLATFORM_THREAD_LOCAL bool g_suppress_logging;
static void registry_lock(void);
static void registry_unlock(void);
static PLATFORM_THREAD_LOCAL bool g_suppress_notifications;
static asciichat_error_context_t g_notifications[ASCIICHAT_ERRNO_HISTORY_SIZE];
static size_t g_notification_first, g_notification_count;
static uint64_t g_notification_dropped;
// Dismissed errors remain in their owning stacks but no longer affect the
// title.
static uint64_t g_title_dismissed_through;
static bool g_notifications_enabled;
static bool g_notifications_paused;
static atomic_t g_notifications_pending = {0};

void errno_notifications_enable(bool enabled) {
  registry_lock();
  if (!enabled || (!g_notifications_enabled && !g_notifications_paused)) {
    g_notification_first = g_notification_count = 0;
    g_notification_dropped = 0;
    atomic_store_bool_impl(&g_notifications_pending, false);
  }
  g_notifications_enabled = enabled;
  g_notifications_paused = false;
  registry_unlock();
}

void errno_notifications_pause(void) {
  registry_lock();
  if (g_notifications_enabled) {
    g_notifications_enabled = false;
    g_notifications_paused = true;
  }
  registry_unlock();
}

bool errno_notifications_pending(void) {
  return atomic_load_bool_impl(&g_notifications_pending);
}

bool errno_notifications_suppress(bool suppress) {
  bool previous = g_suppress_notifications;
  g_suppress_notifications = suppress;
  return previous;
}

size_t errno_notifications_snapshot(asciichat_error_context_t *out,
                                    size_t capacity, uint64_t *dropped) {
  registry_lock();
  size_t count = MIN(capacity, g_notification_count);
  for (size_t i = 0; out && i < count; ++i)
    out[i] = g_notifications[(g_notification_first + i) %
                             ASCIICHAT_ERRNO_HISTORY_SIZE];
  if (dropped)
    *dropped = g_notification_dropped;
  registry_unlock();
  return count;
}

void errno_notifications_dismiss(uint64_t through_id) {
  registry_lock();
  if (through_id > g_title_dismissed_through)
    g_title_dismissed_through = through_id;
  while (g_notification_count &&
         g_notifications[g_notification_first].error_id <= through_id) {
    memset(&g_notifications[g_notification_first], 0,
           sizeof(g_notifications[0]));
    g_notification_first =
        (g_notification_first + 1) % ASCIICHAT_ERRNO_HISTORY_SIZE;
    --g_notification_count;
  }
  g_notification_dropped = 0;
  atomic_store_bool_impl(&g_notifications_pending, g_notification_count != 0);
  registry_unlock();
}

static void notify_locked(const asciichat_error_context_t *context) {
  if (!g_notifications_enabled || g_suppress_notifications)
    return;
  if (g_notification_count == ASCIICHAT_ERRNO_HISTORY_SIZE) {
    g_notification_first =
        (g_notification_first + 1) % ASCIICHAT_ERRNO_HISTORY_SIZE;
    --g_notification_count;
    ++g_notification_dropped;
  }
  g_notifications[(g_notification_first + g_notification_count++) %
                  ASCIICHAT_ERRNO_HISTORY_SIZE] = *context;
  atomic_store_bool_impl(&g_notifications_pending, true);
}

const char *asciichat_error_format(const char *message,
                                   asciichat_error_t code) {
  static PLATFORM_THREAD_LOCAL char
      buffers[ERROR_RENDER_SLOT_COUNT]
             [ASCIICHAT_ERRNO_MESSAGE_MAX + ASCIICHAT_ERRNO_SUFFIX_BUFFER_SIZE];
  static PLATFORM_THREAD_LOCAL unsigned next;
  char *output = buffers[next++ % 8];
  char suffix[ASCIICHAT_ERRNO_SUFFIX_BUFFER_SIZE];
  snprintf(suffix, sizeof(suffix), "%s (code=%d)", asciichat_error_string(code),
           code);
  if (!message || !*message || !strcmp(message, asciichat_error_string(code))) {
    snprintf(output, sizeof(buffers[0]), "%s", suffix);
  } else {
    size_t length = strlen(message);
    size_t suffix_length = strlen(suffix);
    if (length >= suffix_length &&
        !strcmp(message + length - suffix_length, suffix))
      snprintf(output, sizeof(buffers[0]), "%s", message);
    else {
      size_t limit = length < ASCIICHAT_ERRNO_MESSAGE_MAX
                         ? length
                         : ASCIICHAT_ERRNO_MESSAGE_MAX - 1;
      // Do not cut a UTF-8 character in half when shortening the message.
      while (limit && ((unsigned char)message[limit] & 0xc0u) == 0x80u)
        --limit;
      snprintf(output, sizeof(buffers[0]), "%.*s: %s", (int)limit, message,
               suffix);
    }
  }
  return output;
}

static void registry_lock(void) {
  int expected = 0;
  while (!atomic_cas_int_impl(&g_guard, &expected, 1))
    expected = 0;
}
static void registry_unlock(void) { atomic_store_int_impl(&g_guard, 0); }

static size_t bucket_for(uint64_t id) {
  return (size_t)((id ^ (id >> 32u)) % ERRNO_BUCKETS);
}

static error_thread_t *find_thread(uint64_t id) {
  for (error_thread_t *thread = g_buckets[bucket_for(id)]; thread;
       thread = thread->next)
    if (thread->id == id)
      return thread;
  return NULL;
}

size_t errno_title_snapshot(asciichat_error_context_t *latest) {
  asciichat_error_context_t newest = {0};
  registry_lock();
  size_t count = 0;
  for (size_t i = 0; i < ASCIICHAT_ERRNO_MAX_THREADS; ++i) {
    error_thread_t *thread = &g_threads[i];
    for (int frame = thread->depth ? thread->top : NO_FRAME; frame != NO_FRAME;
         frame = g_frames[frame].next) {
      const asciichat_error_context_t *entry = &g_frames[frame].context;
      if (entry->error_id <= g_title_dismissed_through)
        continue;
      ++count;
      if (entry->error_id > newest.error_id)
        newest = *entry;
    }
  }
  for (size_t i = 0; i < g_notification_count; ++i) {
    const asciichat_error_context_t *entry =
        &g_notifications[(g_notification_first + i) %
                         ASCIICHAT_ERRNO_HISTORY_SIZE];
    error_thread_t *thread = find_thread(entry->thread_id);
    bool pending = false;
    if (thread && thread->generation == entry->generation) {
      for (int frame = thread->top; frame != NO_FRAME;
           frame = g_frames[frame].next) {
        if (g_frames[frame].context.error_id == entry->error_id) {
          pending = true;
          break;
        }
      }
    }
    if (!pending)
      ++count;
    if (entry->error_id > newest.error_id)
      newest = *entry;
  }
  if (latest)
    *latest = newest;
  registry_unlock();
  return count;
}

static void initialize_locked(void) {
  if (g_initialized)
    return;
  for (int i = RESERVED_FRAMES; i < ASCIICHAT_ERRNO_MAX_FRAMES; ++i)
    g_frames[i].next = i + 1;
  g_frames[ASCIICHAT_ERRNO_MAX_FRAMES - 1].next = NO_FRAME;
  g_free_head = RESERVED_FRAMES;
  g_initialized = true;
}

static void remember_locked(const asciichat_error_context_t *context,
                            asciichat_errno_outcome_t outcome, uint64_t now) {
  asciichat_errno_history_t *event = &g_history[g_history_next];
  event->context = *context;
  event->outcome = outcome;
  event->resolved_ns = now;
  g_history_next = (g_history_next + 1) % ASCIICHAT_ERRNO_HISTORY_SIZE;
  if (g_history_count < ASCIICHAT_ERRNO_HISTORY_SIZE)
    ++g_history_count;
  else
    ++g_stats.overwritten_history;
}

static void release_frame_locked(int index, asciichat_errno_outcome_t outcome,
                                 uint64_t now) {
  remember_locked(&g_frames[index].context, outcome, now);
  memset(&g_frames[index], 0, sizeof(g_frames[index]));
  if (index >= RESERVED_FRAMES) {
    g_frames[index].next = g_free_head;
    g_free_head = index;
  }
  --g_stats.pending_errors;
}

static void pop_locked(error_thread_t *thread,
                       asciichat_errno_outcome_t outcome, uint64_t now) {
  int index = thread->top;
  if (index == NO_FRAME)
    return;
  thread->top = g_frames[index].next;
  --thread->depth;
  release_frame_locked(index, outcome, now);
}

static void unregister_locked(error_thread_t *thread, uint64_t now) {
  while (thread->depth)
    pop_locked(thread, ASCIICHAT_ERRNO_THREAD_EXIT, now);
  error_thread_t **link = &g_buckets[bucket_for(thread->id)];
  while (*link && *link != thread)
    link = &(*link)->next;
  if (*link == thread)
    *link = thread->next;
  memset(thread, 0, sizeof(*thread));
  --g_stats.registered_threads;
}

#ifndef EMSCRIPTEN_BUILD
static void error_thread_destructor(void *value) {
  registry_lock();
  uint64_t now = time_get_ns();
  error_thread_t *thread = value;
  if (thread && thread->generation && !g_shutdown)
    unregister_locked(thread, now);
  registry_unlock();
}
#endif

static error_thread_t *register_current_locked(uint64_t id) {
  error_thread_t *thread = find_thread(id);
  if (thread)
    return thread;
  if (g_shutdown)
    return NULL;
  initialize_locked();
#ifndef EMSCRIPTEN_BUILD
  // Platform TLS creation/setters do not log or allocate through SAFE_MALLOC.
  if (!g_tls_ready) {
    if (platform_tls_key_create(&g_tls_key, error_thread_destructor) != 0)
      return NULL;
    g_tls_ready = true;
  }
#endif
  for (size_t i = 0; i < ASCIICHAT_ERRNO_MAX_THREADS; ++i) {
    if (g_threads[i].generation)
      continue;
    thread = &g_threads[i];
#ifndef EMSCRIPTEN_BUILD
    if (platform_tls_set(g_tls_key, thread) != 0)
      return NULL;
#endif
    thread->id = id;
    thread->generation = ++g_generation;
    thread->top = NO_FRAME;
    size_t bucket = bucket_for(id);
    thread->next = g_buckets[bucket];
    g_buckets[bucket] = thread;
    ++g_stats.registered_threads;
    return thread;
  }
  return NULL;
}

static void record_stats_locked(asciichat_error_t code, uint64_t timestamp) {
  if (code == ASCIICHAT_OK)
    return;
  if ((unsigned)code < ARRAY_SIZE(g_stats.error_counts))
    ++g_stats.error_counts[code];
  ++g_stats.total_errors;
  g_stats.last_error_time = timestamp;
  g_stats.last_error_code = code;
}

static void push_context(asciichat_error_context_t *context) {
  registry_lock();
  if (g_shutdown) {
    registry_unlock();
    return;
  }
  bool already_notified = false;
  if (context->cause_id) {
    for (size_t i = 0; i < g_notification_count; ++i) {
      const asciichat_error_context_t *entry =
          &g_notifications[(g_notification_first + i) %
                           ASCIICHAT_ERRNO_HISTORY_SIZE];
      if (entry->error_id == context->cause_id ||
          entry->cause_id == context->cause_id) {
        already_notified = true;
        break;
      }
    }
  }
  record_stats_locked(context->code, context->timestamp);
  context->error_id = ++g_next_id;
  error_thread_t *thread = register_current_locked(context->thread_id);
  if (!thread) {
    ++g_stats.dropped_errors;
    remember_locked(context, ASCIICHAT_ERRNO_OVERFLOW, context->created_ns);
    if (!already_notified)
      notify_locked(context);
    registry_unlock();
    return;
  }
  context->generation = thread->generation;
  if (!context->cause_id && thread->top != NO_FRAME &&
      g_frames[thread->top].context.error_id > thread->cause_after_id)
    context->cause_id = g_frames[thread->top].context.error_id;

  int reserved = (int)(thread - g_threads) * 2;
  bool has_reserved = !g_frames[reserved].used || !g_frames[reserved + 1].used;
  // Preserve the oldest/root frame and newest context by evicting the second
  // oldest frame when this thread reaches its depth limit or the pool fills.
  if ((thread->depth == ASCIICHAT_ERRNO_MAX_DEPTH ||
       (!has_reserved && g_free_head == NO_FRAME)) &&
      thread->depth > 1 && thread->top >= 0 &&
      thread->top < ASCIICHAT_ERRNO_MAX_FRAMES) {
    int previous = NO_FRAME;
    int victim = thread->top;
    while (g_frames[victim].next >= 0 &&
           g_frames[victim].next < ASCIICHAT_ERRNO_MAX_FRAMES &&
           g_frames[g_frames[victim].next].next != NO_FRAME) {
      previous = victim;
      victim = g_frames[victim].next;
    }
    if (previous == NO_FRAME)
      thread->top = g_frames[victim].next;
    else
      g_frames[previous].next = g_frames[victim].next;
    --thread->depth;
    ++g_stats.dropped_errors;
    release_frame_locked(victim, ASCIICHAT_ERRNO_OVERFLOW, context->created_ns);
  }
  int index;
  if (!g_frames[reserved].used)
    index = reserved;
  else if (!g_frames[reserved + 1].used)
    index = reserved + 1;
  else {
    index = g_free_head;
    if (index < 0 || index >= ASCIICHAT_ERRNO_MAX_FRAMES) {
      ++g_stats.dropped_errors;
      remember_locked(context, ASCIICHAT_ERRNO_OVERFLOW, context->created_ns);
      if (!already_notified)
        notify_locked(context);
      registry_unlock();
      return;
    }
    g_free_head = g_frames[index].next;
  }
  g_frames[index].used = true;
  g_frames[index].context = *context;
  g_frames[index].next = thread->top;
  thread->top = index;
  ++thread->depth;
  ++g_stats.pending_errors;
  if (!already_notified)
    notify_locked(context);
  registry_unlock();
}

static asciichat_error_t set_formatted(asciichat_error_t code, const char *file,
                                       int line, const char *function,
                                       int sys_errno, bool system, int wsa,
                                       bool windows_socket, const char *format,
                                       va_list args) {
  if (code == ASCIICHAT_OK || g_recording)
    return code;
  registry_lock();
  bool shutdown = g_shutdown;
  registry_unlock();
  if (shutdown)
    return code;
  g_recording = true;
  asciichat_error_context_t context = {0};
  context.code = code;
  context.file = file;
  context.line = line;
  context.function = function;
  context.system_errno = sys_errno;
  context.has_system_error = system;
  context.wsa_error = wsa;
  context.has_wsa_error = windows_socket;
  context.thread_id = thread_current_id();
  context.timestamp = time_ns_to_us(time_get_realtime_ns());
  context.created_ns = time_get_ns();
  int length =
      vsnprintf(context.context_message, sizeof(context.context_message),
                format ? format : "", args);
  context.message_truncated =
      length < 0 || (size_t)length >= sizeof(context.context_message);
#if !defined(NDEBUG) || defined(ENABLE_ERRNO_BACKTRACES)
  backtrace_capture(&context.backtrace);
#endif
  push_context(&context);
#ifndef __EMSCRIPTEN__
  ascii_otel_error_code(code, context.context_message);
#endif
  if (!g_suppress_logging) {
    log_debug("%s%s", asciichat_error_format(context.context_message, code),
              context.message_truncated ? " [message truncated]" : "");
  }
  g_recording = false;
  return code;
}

asciichat_error_t errno_set_with_message(asciichat_error_t code,
                                         const char *file, int line,
                                         const char *function,
                                         const char *format, ...) {
  va_list args;
  va_start(args, format);
  asciichat_error_t result = set_formatted(code, file, line, function, 0, false,
                                           0, false, format, args);
  va_end(args);
  return result;
}

asciichat_error_t errno_set(asciichat_error_t code, const char *file, int line,
                            const char *function, const char *message) {
  return errno_set_with_message(code, file, line, function, "%s",
                                message ? message : "");
}

asciichat_error_t errno_set_with_system_error_and_message(
    asciichat_error_t code, const char *file, int line, const char *function,
    int sys_errno, const char *format, ...) {
  va_list args;
  va_start(args, format);
  asciichat_error_t result = set_formatted(
      code, file, line, function, sys_errno, true, 0, false, format, args);
  va_end(args);
  return result;
}

asciichat_error_t errno_set_with_system_error(asciichat_error_t code,
                                              const char *file, int line,
                                              const char *function,
                                              int sys_errno) {
  return errno_set_with_system_error_and_message(
      code, file, line, function, sys_errno, "System operation failed (%d)",
      sys_errno);
}

// WSA metadata must be published together with the frame, never patched later.
static asciichat_error_t set_wsa(asciichat_error_t code, const char *file,
                                 int line, const char *function, int wsa,
                                 const char *format, ...) {
  va_list args;
  va_start(args, format);
  asciichat_error_t result = set_formatted(code, file, line, function, 0, false,
                                           wsa, true, format, args);
  va_end(args);
  return result;
}
asciichat_error_t errno_set_with_wsa_error(asciichat_error_t code,
                                           const char *file, int line,
                                           const char *function,
                                           int wsa_error) {
  return set_wsa(code, file, line, function, wsa_error,
                 "Socket operation failed (%d)", wsa_error);
}

bool errno_has_thread_error(uint64_t id, asciichat_error_context_t *context) {
  registry_lock();
  error_thread_t *thread = find_thread(id);
  bool found = thread && thread->depth;
  if (context) {
    if (found)
      *context = g_frames[thread->top].context;
    else
      memset(context, 0, sizeof(*context));
  }
  registry_unlock();
  return found;
}
bool errno_has(asciichat_error_context_t *context) {
  return errno_has_thread_error(thread_current_id(), context);
}
asciichat_error_t errno_get_thread_error(uint64_t id) {
  registry_lock();
  error_thread_t *thread = find_thread(id);
  asciichat_error_t code = thread && thread->depth
                               ? g_frames[thread->top].context.code
                               : ASCIICHAT_OK;
  registry_unlock();
  return code;
}
asciichat_error_t errno_get(void) {
  return errno_get_thread_error(thread_current_id());
}
bool errno_has_wsa_error(void) {
  asciichat_error_context_t context;
  return HAS_ERRNO(&context) && context.has_wsa_error;
}

static bool has_code_locked(error_thread_t *thread, uint64_t after_id,
                            asciichat_error_t code) {
  if (!thread || code == ASCIICHAT_OK)
    return false;
  for (int index = thread->top; index != NO_FRAME;
       index = g_frames[index].next) {
    const asciichat_error_context_t *context = &g_frames[index].context;
    if (context->error_id <= after_id)
      break;
    if (context->code == code)
      return true;
  }
  return false;
}
bool errno_has_code_tid(uint64_t id, asciichat_error_t code) {
  registry_lock();
  bool found = has_code_locked(find_thread(id), 0, code);
  registry_unlock();
  return found;
}
bool errno_has_code(asciichat_error_t code) {
  return errno_has_code_tid(thread_current_id(), code);
}
bool errno_has_code_since(asciichat_errno_scope_t scope,
                          asciichat_error_t code) {
  registry_lock();
  error_thread_t *thread = find_thread(scope.thread_id);
  bool found = thread && thread->generation == scope.generation &&
               has_code_locked(thread, scope.after_id, code);
  registry_unlock();
  return found;
}

bool errno_peek_since(asciichat_errno_scope_t scope,
                      asciichat_error_context_t *out) {
  registry_lock();
  error_thread_t *thread = find_thread(scope.thread_id);
  bool found = thread && thread->generation == scope.generation &&
               thread->top != NO_FRAME &&
               g_frames[thread->top].context.error_id > scope.after_id;
  if (found && out)
    *out = g_frames[thread->top].context;
  registry_unlock();
  return found;
}
asciichat_error_t errno_import(const asciichat_error_context_t *cause) {
  if (!cause || cause->code == ASCIICHAT_OK)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing failure snapshot");
  if (g_recording)
    return cause->code;
  g_recording = true;
  asciichat_error_context_t copy = *cause;
  copy.cause_id = cause->error_id;
  copy.thread_id = thread_current_id();
  copy.timestamp = time_ns_to_us(time_get_realtime_ns());
  copy.created_ns = time_get_ns();
  copy.backtrace.symbols = NULL;
  copy.backtrace.tried_symbolize = false;
  push_context(&copy);
  g_recording = false;
  return copy.code;
}

static void clear_thread(uint64_t id, bool all) {
  registry_lock();
  uint64_t now = time_get_ns();
  error_thread_t *thread = find_thread(id);
  if (thread) {
    do {
      pop_locked(thread, ASCIICHAT_ERRNO_HANDLED, now);
    } while (all && thread->depth);
  }
  registry_unlock();
}
void errno_clear_thread_error(uint64_t id) { clear_thread(id, false); }
void errno_clear_thread_errors(uint64_t id) { clear_thread(id, true); }
void errno_clear(void) {
  clear_thread(thread_current_id(), false);
  platform_clear_error_state();
}
void errno_clear_all(void) {
  clear_thread(thread_current_id(), true);
  platform_clear_error_state();
}
bool errno_clear_if_top(uint64_t id, uint64_t generation, uint64_t error_id) {
  registry_lock();
  uint64_t now = time_get_ns();
  error_thread_t *thread = find_thread(id);
  bool matches = thread && thread->generation == generation && thread->depth &&
                 g_frames[thread->top].context.error_id == error_id;
  if (matches)
    pop_locked(thread, ASCIICHAT_ERRNO_HANDLED, now);
  registry_unlock();
  return matches;
}
bool errno_clear_if_current(uint64_t id, uint64_t generation,
                            uint64_t error_id) {
  registry_lock();
  uint64_t now = time_get_ns();
  error_thread_t *thread = find_thread(id);
  int previous = NO_FRAME;
  int index = thread ? thread->top : NO_FRAME;
  while (index != NO_FRAME && g_frames[index].context.error_id != error_id) {
    previous = index;
    index = g_frames[index].next;
  }
  bool matches =
      thread && thread->generation == generation && index != NO_FRAME;
  if (matches) {
    if (previous == NO_FRAME)
      thread->top = g_frames[index].next;
    else
      g_frames[previous].next = g_frames[index].next;
    --thread->depth;
    release_frame_locked(index, ASCIICHAT_ERRNO_HANDLED, now);
  }
  registry_unlock();
  return matches;
}
static asciichat_errno_scope_t checkpoint(bool new_cause) {
  asciichat_errno_scope_t scope = {.thread_id = thread_current_id()};
  registry_lock();
  error_thread_t *thread = register_current_locked(scope.thread_id);
  scope.generation = thread ? thread->generation : 0;
  scope.after_id = g_next_id;
  if (thread) {
    scope.previous_after_id = thread->cause_after_id;
    if (new_cause)
      thread->cause_after_id = scope.after_id;
  }
  registry_unlock();
  return scope;
}
asciichat_errno_scope_t errno_checkpoint(void) { return checkpoint(false); }
asciichat_errno_scope_t errno_scope_begin(void) { return checkpoint(true); }
void errno_scope_end(asciichat_errno_scope_t scope,
                     asciichat_errno_outcome_t outcome) {
  uint64_t now = time_get_ns();
  // Recovery runs on the offending thread. Cross-thread clearing has separate
  // APIs.
  if (scope.thread_id != thread_current_id())
    return;
  registry_lock();
  error_thread_t *thread = find_thread(scope.thread_id);
  if (thread && thread->generation == scope.generation) {
    while (thread->depth &&
           g_frames[thread->top].context.error_id > scope.after_id)
      pop_locked(thread, outcome, now);
    thread->cause_after_id = scope.previous_after_id;
  }
  registry_unlock();
}
asciichat_errno_snapshot_t
errno_snapshot(uint64_t id, asciichat_error_context_t *out, size_t capacity) {
  registry_lock();
  error_thread_t *thread = find_thread(id);
  size_t depth = thread ? thread->depth : 0;
  asciichat_errno_snapshot_t snapshot = {.total = depth};
  if (thread && out)
    for (int index = thread->top;
         index != NO_FRAME && snapshot.copied < capacity;
         index = g_frames[index].next)
      out[snapshot.copied++] = g_frames[index].context;
  registry_unlock();
  return snapshot;
}
size_t errno_threads_snapshot(uint64_t *out, size_t capacity) {
  registry_lock();
  size_t count = 0;
  for (size_t i = 0; i < ASCIICHAT_ERRNO_MAX_THREADS; ++i) {
    if (!g_threads[i].generation)
      continue;
    if (out && count < capacity)
      out[count] = g_threads[i].id;
    ++count;
  }
  registry_unlock();
  return count;
}
size_t errno_history_snapshot(asciichat_errno_history_t *out, size_t capacity) {
  registry_lock();
  size_t count = g_history_count;
  if (out)
    for (size_t i = 0; i < count && i < capacity; ++i)
      out[i] =
          g_history[(g_history_next + ASCIICHAT_ERRNO_HISTORY_SIZE - 1 - i) %
                    ASCIICHAT_ERRNO_HISTORY_SIZE];
  registry_unlock();
  return count;
}

void errno_suppress(bool suppress) { g_suppress_logging = suppress; }
void errno_destroy(void) {
  uint64_t now = time_get_ns();
  uint64_t id = thread_current_id();
  registry_lock();
#ifndef EMSCRIPTEN_BUILD
  if (g_tls_ready)
    platform_tls_set(g_tls_key, NULL);
#endif
  error_thread_t *thread = find_thread(id);
  if (thread)
    unregister_locked(thread, now);
  registry_unlock();
}
void errno_shutdown(void) {
  errno_notifications_enable(false);
  errno_destroy();
  registry_lock();
  g_shutdown = true;
  memset(g_threads, 0, sizeof(g_threads));
  memset(g_buckets, 0, sizeof(g_buckets));
  memset(g_frames, 0, sizeof(g_frames));
  memset(g_history, 0, sizeof(g_history));
  g_history_count = g_history_next = 0;
  g_stats.pending_errors = g_stats.registered_threads = 0;
#ifndef EMSCRIPTEN_BUILD
  bool delete_key = g_tls_ready;
  tls_key_t key = g_tls_key;
  g_tls_ready = false;
#endif
  registry_unlock();
#ifndef EMSCRIPTEN_BUILD
  if (delete_key)
    platform_tls_key_delete(key);
#endif
}

void asciichat_error_stats_init(void) {
  registry_lock();
  initialize_locked();
  registry_unlock();
}
void asciichat_error_stats_record(asciichat_error_t code) {
  uint64_t timestamp = time_ns_to_us(time_get_realtime_ns());
  registry_lock();
  record_stats_locked(code, timestamp);
  registry_unlock();
}
asciichat_error_stats_t asciichat_error_stats_get(void) {
  registry_lock();
  asciichat_error_stats_t stats = g_stats;
  registry_unlock();
  return stats;
}
void asciichat_error_stats_reset(void) {
  registry_lock();
  size_t pending = g_stats.pending_errors, threads = g_stats.registered_threads;
  memset(&g_stats, 0, sizeof(g_stats));
  g_stats.pending_errors = pending;
  g_stats.registered_threads = threads;
  registry_unlock();
}
void asciichat_error_stats_print(void) {
  asciichat_error_stats_t stats = asciichat_error_stats_get();
  log_plain("Errors: total=%" PRIu64 " pending=%zu threads=%zu dropped=%" PRIu64
            " history_overwritten=%" PRIu64,
            stats.total_errors, stats.pending_errors, stats.registered_threads,
            stats.dropped_errors, stats.overwritten_history);
  for (size_t i = 1; i < ARRAY_SIZE(stats.error_counts); ++i)
    if (stats.error_counts[i])
      log_plain("  %s: %" PRIu64, asciichat_error_string((asciichat_error_t)i),
                stats.error_counts[i]);
}

static void print_error_context(const asciichat_error_context_t *context,
                                bool include_backtrace) {
  if (!context || context->code == ASCIICHAT_OK)
    return;
  bool previous = g_recording;
  g_recording = true;
  uint64_t now = time_get_ns();
  log_plain("  Error #%" PRIu64 " thread=%" PRIu64 "/%" PRIu64
            " code=%d cause=#%" PRIu64 " age=%.3fs",
            context->error_id, context->thread_id, context->generation,
            context->code, context->cause_id,
            now >= context->created_ns
                ? (double)(now - context->created_ns) / 1e9
                : 0.0);
  log_plain("  %s%s",
            asciichat_error_format(context->context_message, context->code),
            context->message_truncated ? " [truncated]" : "");
  if (context->file)
    log_plain("  %s:%d in %s()",
              extract_project_relative_path(context->file,
                                            ASCIICHAT_OWNED_SOURCE_DIRS),
              context->line, context->function ? context->function : "?");
  if (context->has_system_error)
    log_plain("  System error: %d", context->system_errno);
  if (context->has_wsa_error)
    log_plain("  WSA error: %d", context->wsa_error);
  if (context->backtrace.count > 0 && include_backtrace) {
    backtrace_t trace = context->backtrace;
    trace.symbols = NULL;
    trace.tried_symbolize = false;
    // Symbolizer subprocess diagnostics must not leak into a live frame.
    LOG_IO("symbolizer",
           { backtrace_symbolize(&trace, ASCIICHAT_OWNED_SOURCE_DIRS); });
    if (trace.symbols)
      backtrace_print(LOG_ERROR, "Error backtrace", &trace,
                      ERROR_BACKTRACE_INTERNAL_FRAMES, 0,
                      backtrace_filter_error_internal);
    backtrace_t_free(&trace);
  }
  g_recording = previous;
}

void asciichat_print_error_context(const asciichat_error_context_t *context) {
  print_error_context(context, true);
}

void errno_print_stacks(void) {
  // Copy one bounded thread stack at a time. A generation check prevents a
  // reused thread slot from being attributed to the thread sampled earlier.
  uint64_t ids[ASCIICHAT_ERRNO_MAX_THREADS],
      generations[ASCIICHAT_ERRNO_MAX_THREADS];
  size_t count = 0;
  registry_lock();
  for (size_t i = 0; i < ASCIICHAT_ERRNO_MAX_THREADS; ++i)
    if (g_threads[i].depth) {
      ids[count] = g_threads[i].id;
      generations[count++] = g_threads[i].generation;
    }
  registry_unlock();
  log_plain("Pending error stacks (%zu threads):", count);
  for (size_t i = 0; i < count; ++i) {
    asciichat_error_context_t contexts[ASCIICHAT_ERRNO_MAX_DEPTH];
    size_t depth =
        errno_snapshot(ids[i], contexts, ASCIICHAT_ERRNO_MAX_DEPTH).copied;
    if (!depth || contexts[0].generation != generations[i])
      continue;
    for (size_t j = 0; j < depth; ++j)
      asciichat_print_error_context(&contexts[j]);
  }
  asciichat_error_stats_print();
}
void errno_print_history(void) {
  asciichat_errno_history_t events[ASCIICHAT_ERRNO_HISTORY_SIZE];
  size_t count = errno_history_snapshot(events, ASCIICHAT_ERRNO_HISTORY_SIZE);
  static const char *outcomes[] = {"handled", "dismissed", "thread-exit",
                                   "overflow"};
  for (size_t i = 0; i < count; ++i) {
    const asciichat_errno_history_t *event = &events[i];
    log_plain("Error #%" PRIu64 " thread=%" PRIu64
              " code=%d %s after %.3fms: %s",
              event->context.error_id, event->context.thread_id,
              event->context.code, outcomes[event->outcome],
              (double)(event->resolved_ns - event->context.created_ns) / 1e6,
              event->context.context_message);
  }
}
void errno_print_hash_stats(void) {
  size_t used = 0, max_chain = 0;
  registry_lock();
  for (size_t i = 0; i < ERRNO_BUCKETS; ++i) {
    size_t chain = 0;
    for (error_thread_t *thread = g_buckets[i]; thread; thread = thread->next)
      ++chain;
    used += chain != 0;
    if (chain > max_chain)
      max_chain = chain;
  }
  size_t entries = g_stats.registered_threads;
  registry_unlock();
  log_plain("Error registry: entries=%zu buckets=%d used=%zu max_chain=%zu "
            "reserved_bytes=%zu",
            entries, ERRNO_BUCKETS, used, max_chain,
            sizeof(g_threads) + sizeof(g_buckets) + sizeof(g_frames) +
                sizeof(g_history));
}

void asciichat_fatal_with_context(asciichat_error_t code, const char *file,
                                  int line, const char *function,
                                  const char *format, ...) {
  // This path must also work when an allocator or a diagnostic itself failed.
  bool previous = g_recording;
  g_recording = true;
  char message[ASCIICHAT_ERRNO_MESSAGE_MAX];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format ? format : "", args);
  va_end(args);
  NOTICE(FATAL, "FATAL ERROR", "%s", asciichat_error_format(message, code));
  log_error("Fatal: %s (at %s:%d in %s)", asciichat_error_format(message, code),
            file ? file : "?", line, function ? function : "?");
  errno_print_stacks();
  g_recording = previous;
#ifdef EMSCRIPTEN_BUILD
  SET_ERRNO(code, "%s", message);
#else
  exit(code);
#endif
}

bool errno_scope_is_clean(asciichat_errno_scope_t scope) {
  registry_lock();
  error_thread_t *thread = find_thread(scope.thread_id);
  bool clean = !thread || thread->generation != scope.generation ||
               !thread->depth ||
               g_frames[thread->top].context.error_id <= scope.after_id;
  registry_unlock();
  return clean;
}
void errno_print_chain(uint64_t id, uint64_t error_id) {
  asciichat_error_context_t frames[ASCIICHAT_ERRNO_MAX_DEPTH];
  size_t count = errno_snapshot(id, frames, ASCIICHAT_ERRNO_MAX_DEPTH).copied;
  log_plain("Failure chain (outer context -> root cause):");
  for (size_t i = 0; i < count && error_id; ++i) {
    if (frames[i].error_id == error_id) {
      // Automatic error logs keep their full cause metadata at normal
      // verbosity. Symbolization can launch external tools and is reserved for
      // Debug logs; explicit stack reports above still include backtraces at
      // every level.
      print_error_context(&frames[i], log_get_level() <= LOG_DEBUG);
      error_id = frames[i].cause_id;
    }
  }
  if (error_id)
    log_plain("  Cause #%" PRIu64
              " was resolved or evicted; consult handled-error history",
              error_id);
}

void errno_request_exit(asciichat_error_t code) {
  registry_lock();
  if (g_exit_code == ASCIICHAT_OK)
    g_exit_code = code;
  registry_unlock();
}
asciichat_error_t errno_exit_code(void) {
  registry_lock();
  asciichat_error_t code = g_exit_code;
  registry_unlock();
  return code;
}

/** @} */
