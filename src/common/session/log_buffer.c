/**
 * @file
 * @ingroup session
 * @brief Thread-safe circular log buffer for session screens
 */

/**
 * @weakgroup session
 * @{
 */

#include <ascii-chat/common.h>
#include <ascii-chat/debug/memory.h>
#include <ascii-chat/session/log_buffer.h>
#include <libplatform/atomic.h>
#include <libplatform/compiler.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <string.h>

/**
 * @brief Thread-safe fixed-size history ring for session-screen log lines
 * @brief Thread-safe fixed-size history ring for session-screen log lines.
 *
 * `entries` stores formatted messages, while the atomic write position and
 * sequence counter preserve ordering as new lines overwrite old ones. The
 * mutex protects snapshots and clearing; the buffer owns its synchronization
 * state until destruction.
 */
typedef struct session_log_buffer {
  session_log_entry_t entries[SESSION_LOG_BUFFER_SIZE];
  atomic_t write_pos;
  atomic_t sequence;
  mutex_t mutex;
  mutex_t snapshot_mutex;
  session_log_entry_t *snapshot;
} session_log_buffer_t;

session_log_buffer_t *session_log_buffer_create(void) {
  session_log_buffer_t *buf =
      SAFE_CALLOC(1, sizeof(session_log_buffer_t), session_log_buffer_t *);
  if (!buf) {
    return NULL;
  }

  atomic_store_u64(&buf->write_pos, 0);
  atomic_store_u64(&buf->sequence, 0);
  if (mutex_init(&buf->mutex, "log_buffer") != 0) {
    SAFE_FREE(buf);
    return NULL;
  }
  if (mutex_init(&buf->snapshot_mutex, "log_buffer_snapshot") != 0) {
    mutex_destroy(&buf->mutex);
    SAFE_FREE(buf);
    return NULL;
  }

  return buf;
}

void session_log_buffer_destroy(session_log_buffer_t *buf) {
  if (!buf) {
    return;
  }

  SAFE_FREE(buf->snapshot);
  mutex_destroy(&buf->snapshot_mutex);
  mutex_destroy(&buf->mutex);
  SAFE_FREE(buf);
}

void session_log_buffer_clear(session_log_buffer_t *buf) {
  if (!buf) {
    return;
  }

  mutex_lock(&buf->mutex);

  // Reset write position and sequence
  atomic_store_u64(&buf->write_pos, 0);
  atomic_store_u64(&buf->sequence, 0);

  // Clear all entries
  for (size_t i = 0; i < SESSION_LOG_BUFFER_SIZE; i++) {
    buf->entries[i].message[0] = '\0';
    buf->entries[i].sequence = 0;
  }

  mutex_unlock(&buf->mutex);
}

void session_log_buffer_append(session_log_buffer_t *buf, const char *message) {
  if (!buf || !message) {
    // Fail silently - this is called FROM the logging system
    // Using SET_ERRNO here would cause infinite recursion
    return;
  }

  mutex_lock(&buf->mutex);

  // Keep every line of multiline notices and split long lines at UTF-8
  // boundaries. Hold the lock for the entire message so concurrent producers
  // cannot interleave it.
  do {
    const char *newline = strchr(message, '\n');
    size_t length = newline ? (size_t)(newline - message) : strlen(message);
    if (length >= SESSION_LOG_LINE_MAX) {
      length = SESSION_LOG_LINE_MAX - 1;
      while (length && ((unsigned char)message[length] & 0xc0) == 0x80)
        --length;
      if (!length)
        length = SESSION_LOG_LINE_MAX -
                 1; // Malformed UTF-8 must still make progress.
    }
    size_t pos = atomic_load_u64(&buf->write_pos);
    memcpy(buf->entries[pos].message, message, length);
    buf->entries[pos].message[length] = '\0';
    buf->entries[pos].sequence = atomic_fetch_add_u64(&buf->sequence, 1) + 1;
    atomic_store_u64(&buf->write_pos, (pos + 1) % SESSION_LOG_BUFFER_SIZE);
    message += length;
    if (*message == '\n')
      ++message;
  } while (*message);

  mutex_unlock(&buf->mutex);
}

size_t session_log_buffer_get_recent(session_log_buffer_t *buf,
                                     session_log_entry_t *out_entries,
                                     size_t max_count) {
  if (!buf || !out_entries || max_count == 0) {
    // Fail silently - called from display code that handles 0 gracefully
    // Using SET_ERRNO here could cause recursion if error logging is enabled
    return 0;
  }

  mutex_lock(&buf->mutex);

  size_t write_pos = atomic_load_u64(&buf->write_pos);
  uint64_t total_entries = atomic_load_u64(&buf->sequence);

  size_t entries_to_check = total_entries < SESSION_LOG_BUFFER_SIZE
                                ? (size_t)total_entries
                                : SESSION_LOG_BUFFER_SIZE;
  if (entries_to_check > max_count)
    entries_to_check = max_count;
  size_t start_pos = (write_pos + SESSION_LOG_BUFFER_SIZE - entries_to_check) %
                     SESSION_LOG_BUFFER_SIZE;

  size_t count = 0;
  for (size_t i = 0; i < entries_to_check && count < max_count; i++) {
    size_t idx = (start_pos + i) % SESSION_LOG_BUFFER_SIZE;
    if (buf->entries[idx].sequence > 0) {
      memcpy(&out_entries[count], &buf->entries[idx],
             sizeof(session_log_entry_t));
      count++;
    }
  }

  mutex_unlock(&buf->mutex);
  return count;
}

bool session_log_buffer_snapshot_acquire(session_log_buffer_t *buf,
                                         session_log_entry_t **out_entries,
                                         size_t *out_count) {
  if (!out_entries || !out_count)
    return false;
  *out_entries = NULL;
  *out_count = 0;
  if (!buf)
    return false;
  mutex_lock(&buf->snapshot_mutex);
  if (!buf->snapshot) {
    buf->snapshot =
        SAFE_MALLOC(SESSION_LOG_BUFFER_SIZE * sizeof(*buf->snapshot),
                    session_log_entry_t *);
    if (!buf->snapshot) {
      mutex_unlock(&buf->snapshot_mutex);
      return false;
    }
  }
  *out_entries = buf->snapshot;
  *out_count = session_log_buffer_get_recent(buf, buf->snapshot,
                                             SESSION_LOG_BUFFER_SIZE);
  return true;
}

void session_log_buffer_snapshot_release(session_log_buffer_t *buf) {
  if (buf)
    mutex_unlock(&buf->snapshot_mutex);
}

/** @} */
