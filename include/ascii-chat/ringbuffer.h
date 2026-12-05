#pragma once

/**
 * @file ringbuffer.h
 * @brief Lock-Free Ring Buffer and Frame Buffer Management
 * @ingroup ringbuffer
 * @addtogroup ringbuffer
 * @{
 *
 * This header provides lock-free ring buffer implementations for
 * high-performance producer-consumer scenarios in ascii-chat. The system
 * includes both generic lock-free ring buffers and specialized audio and frame
 * buffers for media streaming.
 *
 * CORE FEATURES:
 * ==============
 * - Lock-free ring buffers using atomic operations
 * - Thread-safe producer-consumer data transfer
 * - Power-of-2 capacity optimization for fast modulo
 * - Specialized audio ring buffers with jitter buffering
 * - Frame buffer management for video frames
 * - Multi-source frame support for multi-client scenarios
 *
 * RING BUFFER ARCHITECTURE:
 * ========================
 * The lock-free ring buffer uses atomic operations for:
 * - Lock-free writes (producer never blocks consumer)
 * - Lock-free reads (consumer never blocks producer)
 * - Atomic size tracking for fast emptiness checks
 * - Power-of-2 capacity enables bit masking instead of modulo
 *
 * AUDIO RING BUFFER:
 * ==================
 * Specialized audio ring buffer with:
 * - Fixed-size circular buffer for audio samples
 * - Jitter buffer threshold for network latency compensation
 * - Mutex-protected operations for audio thread safety
 * - Optimized for real-time audio streaming
 *
 * FRAME BUFFER:
 * =============
 * Frame buffer system for ASCII video frames:
 * - Generic frame buffers for single-source scenarios
 * - Multi-source frame buffers for multi-client support
 * - Magic number validation for corruption detection
 * - Automatic frame data management
 *
 * PERFORMANCE BENEFITS:
 * =====================
 * - Lock-free operations minimize latency
 * - Power-of-2 capacity enables fast bit masking
 * - Zero-allocation pattern after initialization
 * - Efficient producer-consumer data transfer
 *
 * THREAD SAFETY:
 * ==============
 * - Generic ring buffers: Lock-free using atomic operations
 * - Audio ring buffers: Mutex-protected for thread safety
 * - Frame buffers: Mutex-protected for concurrent access
 *
 * @note Ring buffers are ideal for producer-consumer scenarios where
 *       one thread produces data and another consumes it.
 * @note The lock-free ring buffer requires power-of-2 capacity for
 *       optimal performance (uses bit masking instead of modulo).
 * @note Audio ring buffers use jitter buffering to compensate for
 *       network latency and packet timing variations.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date August 2025
 */

// C11 stdatomic.h conflicts with MSVC's C++ <atomic> header on Windows.
// atomic_t is always defined in ascii-chat/atomic.h (wraps C11 _Atomic)
#include "util/magic.h"
#include <ascii-chat/common/limits.h>
#include <libplatform/atomic.h>
#include <libplatform/mutex.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Audio ring buffer for real-time audio streaming
 * @brief Lock-free ring buffer structure
 *
 * Implements a lock-free circular buffer using atomic operations for
 * thread-safe producer-consumer data transfer without locking overhead.
 *
 * @ingroup ringbuffer
 */
typedef struct {
  /** @brief The actual buffer memory */
  char *buffer;
  /** @brief Size of each element in bytes */
  size_t element_size;
  /** @brief Number of elements that can be stored */
  size_t capacity;
  /** @brief Write position (producer) - atomic for lock-free operations */
  atomic_t head;
  /** @brief Read position (consumer) - atomic for lock-free operations */
  atomic_t tail;
  /** @brief Current number of elements - atomic for fast size checks */
  atomic_t size;
  /** @brief Whether capacity is power of 2 (enables bit masking optimization)
   */
  bool is_power_of_two;
  /** @brief Mask for fast modulo when capacity is power of 2 */
  size_t capacity_mask;
} ringbuffer_t;

/* ============================================================================
 * Audio Ring Buffer - Simple ring buffer for audio samples
 * ============================================================================
 */

/**
 * @brief Owns the temporary storage used by ringbuffer. The data pointers and
 * size or cursor fields describe the live portion of the allocation; callers
 * must use the type's cleanup path when the buffer or queue is no longer
 * needed.
 * @name Audio Ring Buffer Constants
 * @ingroup ringbuffer
 * @{
 */

/** @brief Audio ring buffer size in samples (192000 samples = 4 seconds @
 * 48kHz)
 *
 * Sized to handle:
 * 1. Single-client period where audio accumulates before a second client joins
 * 2. Mixer processing overhead (can take 3-15ms, exceeding 10ms target)
 * 3. System scheduling delays under load
 *
 * 4 seconds provides headroom for mixer slowdowns and prevents overflow
 * during processing spikes. The mixer reads adaptively to catch up.
 */
#define AUDIO_RING_BUFFER_SIZE 192000

/** @brief Jitter buffer threshold - samples needed before starting playback
 *
 * This threshold determines how much audio must be buffered before playback
 * starts. Too small = underruns and audio gaps when network packets arrive late
 * Too large = excessive latency + AEC3 gets silence during fill period
 *
 * INCREASED from 960 (20ms) to 4800 (100ms) to eliminate stuttering caused by:
 * - Network jitter (packets arriving in bursts)
 * - Packet processing overhead
 * - Thread scheduling delays
 *
 * 4800 samples @ 48kHz = 100ms = 5 Opus frames
 */
#define AUDIO_JITTER_BUFFER_THRESHOLD 4800

/** @brief Low water mark - warn when available drops below this
 *
 * When playback buffer drops below this threshold, we log a warning but
 * keep playing to avoid choppy audio. The jitter buffer should absorb
 * network jitter without constantly pausing/resuming.
 *
 * INCREASED from 480 (10ms) to 2400 (50ms) to provide adequate headroom
 * and prevent thousands of micro-underruns that cause audio stuttering.
 *
 * 2400 samples @ 48kHz = 50ms = 2.5 Opus frames
 */
#define AUDIO_JITTER_LOW_WATER_MARK 2400

/** @brief High water mark - drop OLD samples when buffer exceeds this
 *
 * When the playback buffer grows beyond this level, we have accumulated
 * too much latency. We drop OLD samples to keep latency bounded.
 * This prevents the "latency grows over time" problem where network bursts
 * fill the buffer faster than playback can drain it.
 *
 * Set to 2x jitter threshold = 40ms for LAN. This gives enough headroom for
 * network jitter while preventing unbounded latency accumulation.
 * 1920 samples @ 48kHz = 40ms = 2 Opus frames
 */
#define AUDIO_JITTER_HIGH_WATER_MARK (AUDIO_JITTER_BUFFER_THRESHOLD * 2)

/** @brief Target buffer level after dropping old samples
 *
 * When we drop old samples due to exceeding HIGH_WATER_MARK, we bring
 * the buffer back down to this level. Set slightly above jitter threshold
 * to avoid immediately triggering underrun detection.
 *
 * 1440 samples @ 48kHz = 30ms = 1.5 Opus frames
 */
#define AUDIO_JITTER_TARGET_LEVEL (AUDIO_JITTER_BUFFER_THRESHOLD + 480)

/** @brief Crossfade duration in samples for smooth underrun recovery
 *
 * When recovering from an underrun, we fade in the audio over this many samples
 * to prevent clicks and pops. 256 samples @ 48kHz = ~5.3ms
 */
#define AUDIO_CROSSFADE_SAMPLES 256

/** @} */

/**
 * @brief Audio ring buffer for real-time audio streaming
 *
 * Specialized ring buffer for audio samples with jitter buffering to
 * compensate for network latency and packet timing variations. Uses
 * mutex-protected operations for thread-safe audio access.
 *
 * Features:
 * - Jitter buffering: waits for threshold fill before starting playback
 * - Low water mark: resets jitter state when buffer runs low
 * - Crossfade: smoothly fades audio in/out during underrun recovery
 * - Underrun tracking: counts underruns for diagnostics
 *
 * @ingroup ringbuffer
 */
typedef struct audio_ring_buffer {
  unsigned channels; ///< Frame width, configured before the first read/write
  /** @brief Audio sample data buffer */
  float data[AUDIO_RING_BUFFER_SIZE];
  /** @brief Write index (producer position) - LOCK-FREE with atomic operations
   */
  atomic_t write_index;
  /** @brief Read index (consumer position) - LOCK-FREE with atomic operations
   */
  atomic_t read_index;
  /** @brief Consumer should discard queued samples before its next read */
  atomic_t discard_pending;
  /** @brief Producer position at which the stale queue ends */
  atomic_t discard_to_index;
  /** @brief True after initial jitter buffer fill */
  atomic_t jitter_buffer_filled;
  /** @brief Samples remaining in crossfade (0 = no crossfade active) */
  atomic_t crossfade_samples_remaining;
  /** @brief True if we're fading in (recovering from underrun) */
  atomic_t crossfade_fade_in;
  /** @brief Last sample value for smooth fade-out during underrun - NOT atomic
   * (only written by reader) */
  float last_sample;
  /** @brief Count of underrun events for diagnostics */
  atomic_t underrun_count;
  /** @brief Whether jitter buffering is enabled (false for capture, true for
   * playback) */
  bool jitter_buffer_enabled;
  /** Consumer-owned adaptive target and stable-playback counter (48 kHz
   * samples). */
  uint32_t jitter_target_samples;
  uint32_t jitter_initial_samples;
  uint64_t jitter_stable_samples;
  double jitter_drift_phase; ///< Consumer-owned fractional clock correction
  /** @brief Mutex for SLOW PATH only (clear/destroy operations, not regular
   * read/write) */
  mutex_t mutex;
} audio_ring_buffer_t;

/* ============================================================================
 * Ring Buffer API
 * ============================================================================
 */

/**
 * @brief Create a new ring buffer
 * @param element_size Size of each element in bytes
 * @param capacity Number of elements (will be rounded up to power of 2)
 * @return Pointer to ring buffer or NULL on failure
 *
 * Creates a new lock-free ring buffer with the specified element size and
 * capacity. The capacity is automatically rounded up to the next power of 2
 * to enable fast bit masking optimizations.
 *
 * @ingroup ringbuffer
 */
ringbuffer_t *ringbuffer_create(size_t element_size, size_t capacity);

/**
 * @brief Destroy a ring buffer and free its memory
 * @param rb Ring buffer to destroy (must not be NULL)
 *
 * Frees all memory associated with the ring buffer. The buffer must not
 * be in use by any threads when this function is called.
 *
 * @ingroup ringbuffer
 */
void ringbuffer_destroy(ringbuffer_t *rb);

/**
 * @brief Try to write an element to the ring buffer (non-blocking)
 * @param rb Ring buffer (must not be NULL)
 * @param data Data to write (must not be NULL, must be element_size bytes)
 * @return true if successful, false if buffer is full
 *
 * Attempts to write an element to the ring buffer. This is a non-blocking
 * operation that uses lock-free atomic operations. Returns false immediately
 * if the buffer is full.
 *
 * @note SPSC only: Single Producer, Single Consumer. NOT thread-safe for
 *       multiple producers - use external synchronization if needed.
 *
 * @ingroup ringbuffer
 */
bool ringbuffer_write(ringbuffer_t *rb, const void *data);

/**
 * @brief Try to read an element from the ring buffer (non-blocking)
 * @param rb Ring buffer (must not be NULL)
 * @param data Buffer to read into (must not be NULL, must be element_size
 * bytes)
 * @return true if successful, false if buffer is empty
 *
 * Attempts to read an element from the ring buffer. This is a non-blocking
 * operation that uses lock-free atomic operations. Returns false immediately
 * if the buffer is empty.
 *
 * @note SPSC only: Single Producer, Single Consumer. NOT thread-safe for
 *       multiple consumers - use external synchronization if needed.
 *
 * @ingroup ringbuffer
 */
bool ringbuffer_read(ringbuffer_t *rb, void *data);

/**
 * @brief Peek at the next element without removing it
 * @param rb Ring buffer (must not be NULL)
 * @param data Buffer to peek into (must not be NULL, must be element_size
 * bytes)
 * @return true if successful, false if buffer is empty
 *
 * Examines the next element without removing it from the buffer. This is
 * useful for previewing data before committing to reading it.
 *
 * @note SPSC only: Single Producer, Single Consumer. NOT thread-safe for
 *       multiple concurrent peek operations.
 *
 * @ingroup ringbuffer
 */
bool ringbuffer_peek(ringbuffer_t *rb, void *data);

/**
 * @brief Get current number of elements in the buffer
 * @param rb Ring buffer (must not be NULL)
 * @return Number of elements currently in the buffer
 *
 * Returns the current size of the buffer. This is a snapshot value that
 * may change immediately after return due to concurrent operations.
 *
 * @note Thread-safe: Uses atomic operations for lock-free size check.
 *
 * @ingroup ringbuffer
 */
size_t ringbuffer_size(const ringbuffer_t *rb);

/**
 * @brief Check if buffer is empty
 * @param rb Ring buffer (must not be NULL)
 * @return true if buffer is empty, false otherwise
 *
 * Performs a fast check to determine if the buffer contains any elements.
 * More efficient than checking if size() == 0.
 *
 * @note Thread-safe: Uses atomic operations for lock-free check.
 *
 * @ingroup ringbuffer
 */
bool ringbuffer_is_empty(const ringbuffer_t *rb);

/**
 * @brief Check if buffer is full
 * @param rb Ring buffer (must not be NULL)
 * @return true if buffer is full, false otherwise
 *
 * Performs a fast check to determine if the buffer has reached capacity.
 * More efficient than checking if size() == capacity.
 *
 * @note Thread-safe: Uses atomic operations for lock-free check.
 *
 * @ingroup ringbuffer
 */
bool ringbuffer_is_full(const ringbuffer_t *rb);

/**
 * @brief Clear all elements from the buffer
 * @param rb Ring buffer (must not be NULL)
 *
 * Removes all elements from the buffer and resets it to empty state.
 * This operation is not atomic with respect to concurrent read/write
 * operations - use with caution in multi-threaded scenarios.
 *
 * @note Thread-safe: Uses atomic operations, but concurrent operations
 *       may still occur during clearing.
 *
 * @ingroup ringbuffer
 */
void ringbuffer_clear(ringbuffer_t *rb);

/* ============================================================================
 * Frame Buffer Specific
 * ============================================================================
 */

/**
 * @brief One variable-length payload in the video ring buffer
 *
 * `data` contains the payload and `size` tells consumers exactly how many
 * bytes are valid. `magic` lets the ring-buffer code distinguish a live slot
 * from a corrupted or released one; frame data is owned by the containing
 * buffer and is not NUL-terminated text.
 *
 * @ingroup ringbuffer
 */
typedef struct {
  /** @brief Magic number to detect corruption (FRAME_MAGIC when valid) */
  uint64_t magic;
  /** @brief Actual size of frame data in bytes */
  size_t size;
  /** @brief Owning frame payload; release with buffer_release() after reading
   */
  char *data;
} frame_t;

/**
 * @brief One variable-length payload in the video ring buffer
 * @brief Queue record for a frame assembled from multiple media sources.
 * `frame_sequence`, `timestamp`, `size`, and `data` identify the payload and
 * its lifetime; the producer owns the data until the consumer finishes
 * processing the record.
 * @brief Multi-source frame structure for multi-user support
 *
 * Tracks which client sent the frame along with metadata including
 * sequence numbers and timestamps for proper frame ordering and display.
 *
 * @ingroup ringbuffer
 */
typedef struct {
  /** @brief Magic number to detect corruption (FRAME_MAGIC when valid) */
  uint64_t magic;
  /** @brief Client ID that sent this frame */
  char source_client_id[MAX_CLIENT_ID_LEN];
  /** @brief Frame sequence number for ordering */
  uint32_t frame_sequence;
  /** @brief Timestamp when frame was captured */
  uint32_t timestamp;
  /** @brief Actual size of frame data in bytes */
  size_t size;
  /** @brief Owning frame payload; release with buffer_release() after reading
   */
  char *data;
} multi_source_frame_t;

/**
 * @name Frame Magic Numbers
 * @ingroup ringbuffer
 * @{
 */

/** @brief Magic number indicating a valid frame (0xDEADBEEF) - Alias for
 * backward compatibility */
#define FRAME_MAGIC MAGIC_FRAME_VALID
/** @brief Magic number indicating a freed frame (0xFEEDFACE) - Alias for
 * backward compatibility */
#define FRAME_FREED MAGIC_FRAME_FREED

/** @} */

/**
 * @brief Mutex-protected ring buffer used to exchange video frames
 *
 * `rb` owns the queued frame storage while `mutex` serializes producers and
 * consumers. The wrapper is used by the older frame-buffer path when capture,
 * network receive, and rendering can run on different threads.
 *
 * @ingroup ringbuffer
 */
typedef struct {
  /** @brief Underlying ring buffer for frame storage */
  ringbuffer_t *rb;
  /** @brief Mutex for thread-safe access to framebuffer operations */
  mutex_t mutex;
} framebuffer_t;

/**
 * @brief Mutex-protected ring buffer used to exchange video frames
 * @brief Create a frame buffer for ASCII frames
 * @param capacity Number of frames to buffer
 * @return Frame buffer or NULL on failure
 *
 * Creates a new frame buffer for single-source frame scenarios. The capacity
 * is automatically rounded up to the next power of 2 for optimal performance.
 *
 * @ingroup ringbuffer
 */
framebuffer_t *framebuffer_create(size_t capacity);

/**
 * @brief Create a multi-source frame buffer for multi-user support
 * @param capacity Number of frames to buffer
 * @return Frame buffer or NULL on failure
 *
 * Creates a new frame buffer for multi-client frame scenarios. Supports
 * tracking frame sources, sequence numbers, and timestamps for proper
 * multi-user frame display.
 *
 * @ingroup ringbuffer
 */
framebuffer_t *framebuffer_create_multi(size_t capacity);

/**
 * @brief Destroy a frame buffer
 * @param fb Frame buffer to destroy (must not be NULL)
 *
 * Frees all memory associated with the frame buffer, including any
 * frames still in the buffer. The buffer must not be in use by any
 * threads when this function is called.
 *
 * @ingroup ringbuffer
 */
void framebuffer_destroy(framebuffer_t *fb);

/**
 * @brief Write a frame to the buffer
 * @param fb Frame buffer (must not be NULL)
 * @param frame_data Frame data (must not be NULL)
 * @param frame_size Actual size of frame data in bytes
 * @return true if successful, false if buffer is full
 *
 * Writes a single-source frame to the buffer. The frame data is copied
 * into the buffer, so the caller retains ownership of the original data.
 *
 * @note Thread-safe: Protected by mutex for concurrent access.
 *
 * @ingroup ringbuffer
 */
bool framebuffer_write_frame(framebuffer_t *fb, const char *frame_data,
                             size_t frame_size);

/**
 * @brief Read a frame from the buffer
 * @param fb Frame buffer (must not be NULL)
 * @param frame Pointer to frame_t struct to be filled (must not be NULL)
 * @return true if successful, false if buffer is empty
 *
 * Reads a single-source frame and transfers its payload ownership to the
 * caller.
 *
 * @note Thread-safe: Protected by mutex for concurrent access.
 *
 * @note The caller must buffer_release(frame->data) after use.
 *
 * @ingroup ringbuffer
 */
bool framebuffer_read_frame(framebuffer_t *fb, frame_t *frame);

/**
 * @brief Clear all frames from the buffer, freeing their data
 * @param fb Frame buffer (must not be NULL)
 *
 * Removes all frames from the buffer and frees their associated data.
 * This operation is thread-safe but should be used with caution if
 * other threads may be reading frames.
 *
 * @note Thread-safe: Protected by mutex for concurrent access.
 *
 * @ingroup ringbuffer
 */
void framebuffer_clear(framebuffer_t *fb);

/**
 * @brief Write a multi-source frame to the buffer (for multi-user support)
 * @param fb Frame buffer (must not be NULL)
 * @param frame_data Frame data (must not be NULL)
 * @param frame_size Actual size of frame data in bytes
 * @param source_client_id Client ID that sent this frame
 * @param frame_sequence Frame sequence number for ordering
 * @param timestamp Timestamp when frame was captured
 * @return true if successful, false if buffer is full
 *
 * Writes a multi-source frame to the buffer with associated metadata.
 * The frame data is copied into the buffer, so the caller retains
 * ownership of the original data.
 *
 * @note Thread-safe: Protected by mutex for concurrent access.
 *
 * @note The frame buffer must have been created with framebuffer_create_multi()
 *       for multi-source support.
 *
 * @ingroup ringbuffer
 */
bool framebuffer_write_multi_frame(framebuffer_t *fb, const char *frame_data,
                                   size_t frame_size, uint32_t source_client_id,
                                   uint32_t frame_sequence, uint32_t timestamp);

/**
 * @brief Read a multi-source frame from the buffer
 * @param fb Frame buffer (must not be NULL)
 * @param frame Pointer to multi_source_frame_t struct to be filled (must not be
 * NULL)
 * @return true if successful, false if buffer is empty
 *
 * Reads a multi-source frame and transfers its payload ownership to the caller.
 *
 * @note Thread-safe: Protected by mutex for concurrent access.
 *
 * @note The caller must buffer_release(frame->data) after use.
 *
 * @ingroup ringbuffer
 */
bool framebuffer_read_multi_frame(framebuffer_t *fb,
                                  multi_source_frame_t *frame);

/**
 * @brief Peek at the latest multi-source frame without removing it
 * @param fb Frame buffer (must not be NULL)
 * @param frame Pointer to multi_source_frame_t struct to be filled (must not be
 * NULL)
 * @return true if successful, false if buffer is empty
 *
 * Examines the latest multi-source frame without removing it from the buffer.
 * Useful for previewing frames or checking frame metadata before reading.
 *
 * @note Thread-safe: Protected by mutex for concurrent access.
 *
 * @note Returns an independent owning copy. The caller must
 * buffer_release(frame->data).
 *
 * @ingroup ringbuffer
 */
bool framebuffer_peek_latest_multi_frame(framebuffer_t *fb,
                                         multi_source_frame_t *frame);

/** @} */

#ifdef __cplusplus
}
#endif
