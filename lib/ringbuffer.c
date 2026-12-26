/**
 * @file
 * @ingroup ringbuffer
 * @brief 🎯 Lock-free circular buffer for audio streaming with atomic
 * operations
 */

/**
 * @weakgroup ringbuffer
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define RINGBUFFER_CLIENT_ID_BUFFER_SIZE 64

#include <ascii-chat/asciichat_errno.h> // For asciichat_errno system
#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/debug/named.h>
#include <ascii-chat/ringbuffer.h>
#include <ascii-chat/util/bits.h> // For is_power_of_two, next_power_of_two
#include <ascii-chat/util/math.h> // For power-of-two utilities
#include <assert.h>
#include <libplatform/atomic.h>
#include <recast/defer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Ring Buffer Implementation
 * ============================================================================
 *
 * THREAD SAFETY NOTE: This ring buffer is designed for single-producer,
 * single-consumer (SPSC) use only. The atomic operations provide memory
 * ordering guarantees but do NOT support concurrent writes from multiple
 * producers. For multi-writer scenarios, external synchronization is required.
 */

ringbuffer_t *ringbuffer_create(size_t element_size, size_t capacity) {
  if (element_size == 0 || capacity == 0) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid ring buffer parameters: element_size=%zu, capacity=%zu",
              element_size, capacity);
    return NULL;
  }

  ringbuffer_t *rb;
  rb = SAFE_CALLOC(1, sizeof(ringbuffer_t), ringbuffer_t *);

  /* Round capacity up to power of 2 for optimization */
  size_t actual_capacity = math_next_power_of_two(capacity);

  rb->buffer = SAFE_CALLOC(actual_capacity, element_size, char *);

  rb->element_size = element_size;
  rb->capacity = actual_capacity;
  rb->is_power_of_two = true;
  rb->capacity_mask = actual_capacity - 1;
  /* Atomic fields are zero-initialized by SAFE_CALLOC */
  NAMED_REGISTER_ATOMIC(&rb->head, "ringbuffer.head", NULL);
  NAMED_REGISTER_ATOMIC(&rb->tail, "ringbuffer.tail", NULL);
  NAMED_REGISTER_ATOMIC(&rb->size, "ringbuffer.size", NULL);

  return rb;
}

void ringbuffer_destroy(ringbuffer_t *rb) {
  if (rb) {
    NAMED_UNREGISTER(&rb->head);
    NAMED_UNREGISTER(&rb->tail);
    NAMED_UNREGISTER(&rb->size);
    SAFE_FREE(rb->buffer);
    SAFE_FREE(rb);
  }
}

bool ringbuffer_write(ringbuffer_t *rb, const void *data) {
  if (!rb || !data)
    return false;

  size_t current_size = atomic_load_u64(&rb->size);
  if (current_size >= rb->capacity) {
    return false; /* Buffer full */
  }

  size_t head = atomic_load_u64(&rb->head);
  size_t next_head = (head + 1) & rb->capacity_mask;

  /* Copy data */
  SAFE_MEMCPY(rb->buffer + (head * rb->element_size), rb->element_size, data,
              rb->element_size);

  /* Update head and size atomically */
  atomic_store_u64(&rb->head, next_head);
  atomic_fetch_add_u64(&rb->size, 1);

  return true;
}

bool ringbuffer_read(ringbuffer_t *rb, void *data) {
  if (!rb || !data)
    return false;

  size_t current_size = atomic_load_u64(&rb->size);
  if (current_size == 0) {
    return false; /* Buffer empty */
  }

  size_t tail = atomic_load_u64(&rb->tail);
  size_t next_tail = (tail + 1) & rb->capacity_mask;

  /* Copy data */
  SAFE_MEMCPY(data, rb->element_size, rb->buffer + (tail * rb->element_size),
              rb->element_size);

  /* Update tail and size atomically */
  atomic_store_u64(&rb->tail, next_tail);
  atomic_fetch_sub_u64(&rb->size, 1);

  return true;
}

bool ringbuffer_peek(ringbuffer_t *rb, void *data) {
  if (!rb || !data)
    return false;

  size_t current_size = atomic_load_u64(&rb->size);
  if (current_size == 0) {
    return false; /* Buffer empty */
  }

  size_t tail = atomic_load_u64(&rb->tail);

  /* Copy data without updating tail */
  SAFE_MEMCPY(data, rb->element_size, rb->buffer + (tail * rb->element_size),
              rb->element_size);

  return true;
}

size_t ringbuffer_size(const ringbuffer_t *rb) {
  return rb ? atomic_load_u64(&rb->size) : 0;
}

bool ringbuffer_is_empty(const ringbuffer_t *rb) {
  return ringbuffer_size(rb) == 0;
}

bool ringbuffer_is_full(const ringbuffer_t *rb) {
  return rb ? ringbuffer_size(rb) >= rb->capacity : true;
}

void ringbuffer_clear(ringbuffer_t *rb) {
  if (rb) {
    atomic_store_u64(&rb->head, 0);
    atomic_store_u64(&rb->tail, 0);
    atomic_store_u64(&rb->size, 0);
  }
}

/* ============================================================================
 * Frame Buffer Implementation
 * ============================================================================
 */

framebuffer_t *framebuffer_create(size_t capacity) {
  if (capacity == 0) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid frame buffer parameters");
    return NULL;
  }

  SAFE_CALLOC_DEFER_FREE(fb, 1, sizeof(framebuffer_t), framebuffer_t *);

  // Initialize mutex for thread-safe access
  if (mutex_init(&fb->mutex, "framebuffer") != 0) {
    SET_ERRNO(ERROR_THREAD, "Failed to initialize framebuffer mutex");
    return NULL;
  }

  defer_named(framebuffer_mutex, mutex_destroy(&fb->mutex));

  // Create ringbuffer to store frame_t structs
  fb->rb = ringbuffer_create(sizeof(frame_t), capacity);
  if (!fb->rb) {
    SET_ERRNO(ERROR_MEMORY, "Failed to allocate frame buffer");
    return NULL;
  }

  defer_cancel(framebuffer_mutex);
  framebuffer_t *result = fb;
  fb = NULL;
  return result;
}

framebuffer_t *framebuffer_create_multi(size_t capacity) {
  if (capacity == 0) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid capacity: %zu", capacity);
    return NULL;
  }

  SAFE_CALLOC_DEFER_FREE(fb, 1, sizeof(framebuffer_t), framebuffer_t *);

  // Initialize mutex for thread-safe access
  if (mutex_init(&fb->mutex, "framebuffer_multi") != 0) {
    SET_ERRNO(ERROR_THREAD, "Failed to initialize framebuffer mutex");
    return NULL;
  }

  defer_named(framebuffer_mutex, mutex_destroy(&fb->mutex));

  // Create ringbuffer to store multi_source_frame_t structs
  fb->rb = ringbuffer_create(sizeof(multi_source_frame_t), capacity);

  if (!fb->rb) {
    return NULL;
  }

  defer_cancel(framebuffer_mutex);
  framebuffer_t *result = fb;
  fb = NULL;
  return result;
}

void framebuffer_destroy(framebuffer_t *fb) {
  if (!fb)
    return;

  // Add magic number check to detect double-free using rb pointer
  if (fb->rb == (ringbuffer_t *)(uintptr_t)0xDEADBEEFU) {
    SET_ERRNO(ERROR_INVALID_STATE,
              "DOUBLE-FREE DETECTED: framebuffer %p already destroyed!", fb);
    return;
  }

  framebuffer_clear(fb);
  ringbuffer_destroy(fb->rb);
  mutex_destroy(&fb->mutex);

  // Mark as destroyed before freeing
  fb->rb = (ringbuffer_t *)(uintptr_t)0xDEADBEEFU;
  SAFE_FREE(fb);
}

bool framebuffer_write_frame(framebuffer_t *fb, const char *frame_data,
                             size_t frame_size) {
  if (!fb || !frame_data || frame_size == 0)
    return false;

  // Validate frame size to prevent overflow
  if (frame_size > 10 * 1024 * 1024) { // 10MB max for ASCII frames
    SET_ERRNO(ERROR_INVALID_PARAM, "Rejecting oversized frame: %zu bytes",
              frame_size);
    return false;
  }

  // Thread-safe access to framebuffer (was missing, causing race conditions)
  mutex_lock(&fb->mutex);

  // Check if buffer is full - if so, we need to drop the oldest frame
  if (ringbuffer_size(fb->rb) >= fb->rb->capacity) {
    // Buffer is full, read and free the oldest frame before writing new one
    frame_t old_frame;
    if (ringbuffer_read(fb->rb, &old_frame)) {
      if (IS_FRAME_VALID(&old_frame)) {
        MARK_FRAME_FREED(&old_frame);
        // Use buffer_release since data was allocated with buffer_alloc
        buffer_release(old_frame.data);
      } else if (!IS_MAGIC_VALID(old_frame.magic, FRAME_MAGIC)) {
        SET_ERRNO(ERROR_INVALID_STATE,
                  "CORRUPTION: Invalid old frame magic 0x%x when dropping",
                  old_frame.magic);
      }
    }
  }

  // Allocate a copy of the frame data using buffer domain for better
  // performance
  char *frame_copy = (char *)buffer_alloc(NULL, frame_size + 1);
  if (!frame_copy) {
    mutex_unlock(&fb->mutex);
    SET_ERRNO(ERROR_MEMORY,
              "Failed to allocate %zu bytes from buffer domain for frame",
              frame_size + 1);
    return false;
  }

  SAFE_MEMCPY(frame_copy, frame_size, frame_data, frame_size);
  frame_copy[frame_size] = '\0'; // Ensure null termination

  // Create a frame_t struct with the copy (store allocated size for proper
  // cleanup)
  frame_t frame = {
      .magic = MAGIC_FRAME_VALID, .size = frame_size + 1, .data = frame_copy};

  bool result = ringbuffer_write(fb->rb, &frame);

  if (!result) {
    // If we still couldn't write to ringbuffer, return the buffer to pool
    buffer_release(frame_copy);
    SET_ERRNO(ERROR_INVALID_STATE,
              "Failed to write frame to ringbuffer even after dropping oldest");
  }

  mutex_unlock(&fb->mutex);
  return result;
}

bool framebuffer_read_frame(framebuffer_t *fb, frame_t *frame) {
  if (!fb || !frame) {
    return false;
  }

  // Initialize frame to safe values
  frame->magic = 0;
  frame->data = NULL;
  frame->size = 0;

  // Thread-safe access to framebuffer (fixes TOCTOU race condition)
  mutex_lock(&fb->mutex);

  bool result = ringbuffer_read(fb->rb, frame);

  // Validate the frame we just read
  if (result) {
    if (!IS_MAGIC_VALID(frame->magic, FRAME_MAGIC)) {
      SET_ERRNO(ERROR_INVALID_STATE,
                "CORRUPTION: Invalid frame magic 0x%x (expected 0x%x)",
                frame->magic, FRAME_MAGIC);
      frame->data = NULL;
      frame->size = 0;
      mutex_unlock(&fb->mutex);
      return false;
    }

    if (IS_FRAME_FREED(frame)) {
      SET_ERRNO(ERROR_INVALID_STATE,
                "CORRUPTION: Reading already-freed frame!");
      frame->data = NULL;
      frame->size = 0;
      mutex_unlock(&fb->mutex);
      return false;
    }

    if (frame->size > 10 * 1024 * 1024) {
      SET_ERRNO(ERROR_INVALID_STATE, "CORRUPTION: Frame size too large: %zu",
                frame->size);
      buffer_release(frame->data);
      frame->data = NULL;
      frame->size = 0;
      mutex_unlock(&fb->mutex);
      return false;
    }
  }

  mutex_unlock(&fb->mutex);
  return result;
}

void framebuffer_clear(framebuffer_t *fb) {
  if (!fb || !fb->rb)
    return;

  // Thread-safe access to framebuffer (was missing, causing race conditions)
  mutex_lock(&fb->mutex);

  // Check the element size to determine frame type
  if (fb->rb->element_size == sizeof(multi_source_frame_t)) {
    // Multi-source frame buffer - read and free multi_source_frame_t
    multi_source_frame_t multi_frame;
    while (ringbuffer_read(fb->rb, &multi_frame)) {
      if (IS_FRAME_VALID((frame_t *)&multi_frame)) {
        MARK_FRAME_FREED(
            (frame_t *)&multi_frame); // Mark as freed to detect use-after-free
        buffer_release(multi_frame.data);
      } else if (!IS_MAGIC_VALID(multi_frame.magic, FRAME_MAGIC) &&
                 multi_frame.magic != 0) {
        SET_ERRNO(
            ERROR_INVALID_STATE,
            "CORRUPTION: Invalid multi-source frame magic 0x%x during clear",
            multi_frame.magic);
      }
    }
  } else if (fb->rb->element_size == sizeof(frame_t)) {
    // Single-source frame buffer - read and free frame_t
    frame_t frame;
    while (ringbuffer_read(fb->rb, &frame)) {
      if (IS_FRAME_VALID(&frame)) {
        MARK_FRAME_FREED(&frame); // Mark as freed to detect use-after-free
        buffer_release(frame.data);
      } else if (!IS_MAGIC_VALID(frame.magic, FRAME_MAGIC) &&
                 frame.magic != 0) {
        SET_ERRNO(ERROR_INVALID_STATE,
                  "CORRUPTION: Invalid frame magic 0x%x during clear",
                  frame.magic);
      }
    }
  } else {
    SET_ERRNO(ERROR_INVALID_STATE,
              "Unknown frame buffer type with element size %zu",
              fb->rb->element_size);
  }

  // Clear the ringbuffer indices
  ringbuffer_clear(fb->rb);

  // Zero out the entire buffer to prevent any dangling pointers
  if (fb->rb->buffer) {
    // Check for integer overflow before multiplication
    if (fb->rb->capacity > SIZE_MAX / fb->rb->element_size) {
      SET_ERRNO(ERROR_INVALID_PARAM,
                "Buffer size would overflow: capacity=%zu, element_size=%zu",
                fb->rb->capacity, fb->rb->element_size);
      mutex_unlock(&fb->mutex);
      return;
    }
    size_t buffer_size = fb->rb->capacity * fb->rb->element_size;
    SAFE_MEMSET(fb->rb->buffer, buffer_size, 0, buffer_size);
  }

  mutex_unlock(&fb->mutex);
}

// Multi-source frame functions for multi-user support

bool framebuffer_write_multi_frame(framebuffer_t *fb, const char *frame_data,
                                   size_t frame_size, uint32_t source_client_id,
                                   uint32_t frame_sequence,
                                   uint32_t timestamp) {
  if (!fb || !fb->rb || !frame_data || frame_size == 0) {
    return false;
  }

  // Allocate memory for frame data using buffer domain for better performance
  char *data_copy = (char *)buffer_alloc(NULL, frame_size);
  if (!data_copy) {
    SET_ERRNO(ERROR_MEMORY,
              "Failed to allocate %zu bytes from buffer domain for "
              "multi-source frame",
              frame_size);
    return false;
  }

  // Copy frame data
  SAFE_MEMCPY(data_copy, frame_size, frame_data, frame_size);

  // Convert client ID number to string for storage in frame metadata
  char client_id_str[RINGBUFFER_CLIENT_ID_BUFFER_SIZE];
  snprintf(client_id_str, sizeof(client_id_str), "%u", source_client_id);

  // Create multi-source frame
  multi_source_frame_t multi_frame = {
      .magic = MAGIC_FRAME_VALID,
      .source_client_id = {0},
      .frame_sequence = frame_sequence,
      .timestamp = timestamp,
      .size = frame_size,
      .data = data_copy,
  };
  SAFE_MEMCPY(multi_frame.source_client_id,
              sizeof(multi_frame.source_client_id), client_id_str,
              strlen(client_id_str) + 1);

  // Thread-safe access to framebuffer
  mutex_lock(&fb->mutex);

  // Try to write to ring buffer
  bool success = ringbuffer_write(fb->rb, &multi_frame);
  if (!success) {
    // Buffer full, return the buffer to pool
    buffer_release(data_copy);
    log_debug("Frame buffer full, dropping multi-source frame from client %u",
              source_client_id);
  }

  mutex_unlock(&fb->mutex);
  return success;
}

bool framebuffer_read_multi_frame(framebuffer_t *fb,
                                  multi_source_frame_t *frame) {
  if (!fb || !fb->rb || !frame) {
    return false;
  }

  // Thread-safe access to framebuffer
  mutex_lock(&fb->mutex);

  bool result = ringbuffer_read(fb->rb, frame);

  if (result) {
    // Validate frame magic
    if (!IS_MAGIC_VALID(frame->magic, FRAME_MAGIC)) {
      SET_ERRNO(
          ERROR_INVALID_STATE,
          "CORRUPTION: Invalid multi-source frame magic 0x%x (expected 0x%x)",
          frame->magic, FRAME_MAGIC);
      frame->data = NULL;
      frame->size = 0;
      memset(frame->source_client_id, 0, sizeof(frame->source_client_id));
      mutex_unlock(&fb->mutex);
      return false;
    }

    // Additional validation
    if (frame->size == 0 || !frame->data) {
      SET_ERRNO(
          ERROR_INVALID_STATE,
          "CORRUPTION: Invalid multi-source frame data (size=%zu, data=%p)",
          frame->size, frame->data);
      mutex_unlock(&fb->mutex);
      return false;
    }
  }

  mutex_unlock(&fb->mutex);
  return result;
}

bool framebuffer_peek_latest_multi_frame(framebuffer_t *fb,
                                         multi_source_frame_t *frame) {
  if (!fb || !fb->rb || !frame) {
    return false;
  }

  // Thread-safe access to framebuffer
  mutex_lock(&fb->mutex);

  // Use ringbuffer_peek to get the frame without consuming it
  bool result = ringbuffer_peek(fb->rb, frame);

  if (result) {
    // Validate frame magic
    if (!IS_MAGIC_VALID(frame->magic, FRAME_MAGIC)) {
      SET_ERRNO(ERROR_INVALID_STATE,
                "CORRUPTION: Invalid multi-source frame magic 0x%x (expected "
                "0x%x) in peek",
                frame->magic, FRAME_MAGIC);
      frame->data = NULL;
      frame->size = 0;
      memset(frame->source_client_id, 0, sizeof(frame->source_client_id));
      mutex_unlock(&fb->mutex);
      return false;
    }

    // Additional validation
    if (frame->size == 0 || !frame->data) {
      SET_ERRNO(ERROR_INVALID_STATE,
                "CORRUPTION: Invalid multi-source frame data (size=%zu, "
                "data=%p) in peek",
                frame->size, frame->data);
      mutex_unlock(&fb->mutex);
      return false;
    }

    // IMPORTANT: We need to make a copy of the data since we're not consuming
    // the frame The original data pointer will remain valid in the ring buffer
    // Caller is responsible for freeing this copy with buffer_release()
    char *data_copy;
    data_copy = (char *)buffer_alloc(NULL, frame->size);
    if (!data_copy) {
      SET_ERRNO(ERROR_MEMORY,
                "Failed to allocate memory for frame data copy in peek");
      mutex_unlock(&fb->mutex);
      return false;
    }
    SAFE_MEMCPY(data_copy, frame->size, frame->data, frame->size);
    frame->data = data_copy;
  }

  mutex_unlock(&fb->mutex);
  return result;
}

/** @} */
