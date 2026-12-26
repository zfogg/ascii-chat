/**
 * @file
 * @ingroup session
 */

/**
 * @brief 📹 Unified media capture abstraction for session-based video sources
 * @addtogroup session
 * @{
 *
 * This header provides a unified interface for media capture that abstracts
 * over webcam, file, stdin, and test pattern sources. It is designed to be
 * reusable across different modes (client, mirror, and discovery mode).
 *
 * CORE FEATURES:
 * ==============
 * - Unified API for all media source types (webcam, file, stdin, test)
 * - Configurable frame rate with adaptive sleep
 * - Optional frame resizing for network transmission
 * - FPS tracking and reporting
 * - Loop support for file sources
 *
 * USAGE:
 * ======
 * @code{.c}
 * // Create capture context for webcam at 60 FPS
 * session_capture_config_t config = {
 *     .type = MEDIA_SOURCE_WEBCAM,
 *     .path = "0",
 *     .target_fps = 60,
 *     .loop = false,
 *     .resize_for_network = false
 * };
 * session_capture_ctx_t *ctx = session_capture_create(&config);
 *
 * // Read and process frames
 * while (!done) {
 *     image_t *frame = session_capture_read_frame(ctx);
 *     if (frame) {
 *         // Process frame...
 *     }
 *     session_capture_sleep_for_fps(ctx);
 * }
 *
 * // Cleanup
 * session_capture_destroy(ctx);
 * @endcode
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

#pragma once

#include <ascii-chat/api.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <ascii-chat/media/source.h>
#include <ascii-chat/video/rgba/image.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Session Capture Configuration
 * ============================================================================
 */

/**
 * @brief Callback type to check if initialization should be cancelled
 *
 * Called periodically during initialization to allow graceful cancellation.
 * Should return true if initialization should stop immediately.
 *
 * @param user_data Opaque pointer provided by caller
 * @return true to cancel initialization, false to continue
 */
typedef bool (*session_capture_should_exit_fn)(void *user_data);

/**
 * @brief Media-source and loader settings used to create a session capture
 * context.
 *
 * Selects webcam, file, URL, stdin, or test input; controls FPS, looping,
 * network resizing, audio fallback, initial seeking, and cancellation. Paths,
 * callbacks, and callback data remain borrowed for the lifetime of the capture
 * operation.
 *
 * @ingroup session
 */
typedef struct {
  /** @brief Media source type (WEBCAM, FILE, STDIN, TEST) */
  media_source_type_t type;

  /** @brief Device index (for webcam) or file path (for file sources) */
  const char *path;

  /** @brief Target frame rate in FPS (e.g., 60 for display, 144 for network) */
  uint32_t target_fps;

  /** @brief Enable loop playback for file sources */
  bool loop;

  /** @brief Resize frames to network-optimal dimensions (MAX_FRAME_WIDTH x
   * MAX_FRAME_HEIGHT) */
  bool resize_for_network;

  /** @brief Enable audio capture from media source */
  bool enable_audio;

  /** @brief Fall back to microphone if file audio is not available */
  bool audio_fallback_to_mic;

  /** @brief Microphone audio context for fallback (borrowed, not owned) */
  void *mic_audio_ctx;

  /** @brief Seek to this timestamp after opening media (0.0 = no seek) */
  double initial_seek_timestamp;

  /** @brief Optional cancellation callback, also invoked by media loader
   * threads. The callback and its data must be thread-safe and remain valid
   * until the capture context is destroyed. */
  session_capture_should_exit_fn should_exit_callback;

  /** @brief Opaque data passed to should_exit_callback */
  void *callback_data;
} session_capture_config_t;

/* ============================================================================
 * Session Capture Context
 * ============================================================================
 */

/**
 * @brief session capture config keeps the values that move through the
 * subsystem: `type`, `path`, `target_fps`, `loop`. Some members are pointers
 * into caller- or subsystem-owned memory, so lifetime follows the API that
 * populated them rather than the struct copy itself.
 * @brief Opaque session capture context handle
 *
 * Manages media source, FPS tracking, and adaptive sleep state.
 * Created via session_capture_create(), destroyed via
 * session_capture_destroy().
 *
 * @ingroup session
 */
typedef struct session_capture_ctx session_capture_ctx_t;

/* ============================================================================
 * Session Capture Lifecycle Functions
 * @{
 */

/**
 * @brief Create a new session capture context
 * @param config Capture configuration (must not be NULL)
 * @return Pointer to capture context, or NULL on failure
 *
 * Creates and initializes a session capture context with the specified
 * configuration. The media source is opened and ready for reading.
 *
 * @note Call session_capture_destroy() to free resources when done.
 * @note On failure, sets asciichat_errno with error details.
 *
 * @ingroup session
 */
/**
 * @brief Create mirror mode capture context with local media source
 *
 * Creates a capture context for local media (webcam, file, URL, test pattern).
 * Used by mirror mode and snapshot operations that need to capture video
 * locally.
 *
 * @param config Capture configuration (type, path, FPS, etc.)
 * @return Capture context with media source, or NULL on error
 *
 * @note Call session_capture_destroy() to free resources when done.
 * @note On failure, sets asciichat_errno with error details.
 *
 * @ingroup session
 */
session_capture_ctx_t *
session_mirror_capture_create(const session_capture_config_t *config);

/**
 * @brief Create network mode capture context without media source
 *
 * Creates a minimal capture context for network modes (client, discovery)
 * that receive video frames from the network instead of capturing locally.
 * Only initializes keyboard and audio support; no media source is created.
 *
 * @param target_fps Target FPS (0 = default 60 FPS)
 * @return Capture context without media source, or NULL on error
 *
 * @note Call session_capture_destroy() to free resources when done.
 * @note On failure, sets asciichat_errno with error details.
 *
 * @ingroup session
 */
session_capture_ctx_t *session_network_capture_create(uint32_t target_fps);

/**
 * @brief Legacy function - creates either mirror or network capture based on
 * options
 *
 * Maintained for backwards compatibility. New code should use
 * session_mirror_capture_create() or session_network_capture_create() directly.
 *
 * @param config Capture configuration
 * @return Capture context, or NULL on error
 *
 * @deprecated Use session_mirror_capture_create() or
 * session_network_capture_create()
 * @ingroup session
 */
ASCIICHAT_API session_capture_ctx_t *
session_capture_create(const session_capture_config_t *config);

/**
 * @brief Destroy session capture context and free resources
 * @param ctx Capture context to destroy (can be NULL)
 *
 * Cleans up the capture context and releases all resources including
 * the media source. Safe to call with NULL.
 *
 * @ingroup session
 */
ASCIICHAT_API void session_capture_destroy(session_capture_ctx_t *ctx);

/** @} */

/* ============================================================================
 * Session Capture Operations
 * @{
 */

/**
 * @brief Read the next video frame from the capture source
 * @param ctx Capture context (must not be NULL)
 * @return Pointer to an image frame, or NULL while waiting, on error, or at end
 * of input.
 *
 * Reads the next video frame from the media source. The returned image
 * is owned by the media source and should NOT be freed by the caller.
 *
 * @note Frame is valid until next call or context destruction.
 * @note Check session_capture_at_end() for EOF. File decoding can initially
 * return NULL while the decoder prefetches frames.
 *
 * @ingroup session
 */
ASCIICHAT_API image_t *session_capture_read_frame(session_capture_ctx_t *ctx);

/**
 * @brief Process a frame for network transmission (resize if needed)
 * @param ctx Capture context (must not be NULL)
 * @param frame Input frame from session_capture_read_frame() (must not be NULL)
 * @return Processed image ready for transmission, or NULL on error
 *
 * Resizes the frame to network-optimal dimensions if resize_for_network
 * was enabled in the configuration. The returned image is a new allocation
 * owned by the caller and must be freed with image_destroy().
 *
 * @note Returns a copy if no resizing is needed.
 * @note Caller owns the returned image and must call image_destroy().
 *
 * @ingroup session
 */
ASCIICHAT_API image_t *
session_capture_process_for_transmission(session_capture_ctx_t *ctx,
                                         image_t *frame);
/** Reuse capture-worker-owned storage; preserves it on allocation failure.
 * The caller destroys *output after capture joins. Input may equal *output. */
ASCIICHAT_API asciichat_error_t session_capture_process_for_transmission_into(
    session_capture_ctx_t *ctx, image_t *frame, image_t **output);

/**
 * @brief Sleep to maintain target frame rate
 * @param ctx Capture context (must not be NULL)
 *
 * Implements adaptive sleep to maintain the configured target frame rate.
 * Call this once per frame capture iteration.
 *
 * @note Uses adaptive sleep for smooth frame rate limiting.
 *
 * @ingroup session
 */
ASCIICHAT_API void session_capture_sleep_for_fps(session_capture_ctx_t *ctx);

/**
 * @brief Check if capture source has reached end of stream
 * @param ctx Capture context (must not be NULL)
 * @return true if end of stream reached, false otherwise
 *
 * Useful for detecting end of file sources. Webcam and test pattern
 * sources never reach end.
 *
 * @ingroup session
 */
ASCIICHAT_API bool session_capture_at_end(session_capture_ctx_t *ctx);

/**
 * @brief Check if capture context is initialized and valid
 * @param ctx Capture context (can be NULL)
 * @return true if context is valid and initialized, false otherwise
 *
 * @ingroup session
 */
ASCIICHAT_API bool session_capture_is_valid(session_capture_ctx_t *ctx);

/**
 * @brief Get the current FPS being achieved by the capture source
 * @param ctx Capture context (must not be NULL)
 * @return Current FPS, or 0.0 if not enough frames captured yet
 *
 * @ingroup session
 */
ASCIICHAT_API double
session_capture_get_current_fps(session_capture_ctx_t *ctx);

/**
 * @brief Get the target FPS configured for this capture context
 * @param ctx Capture context (must not be NULL)
 * @return Target FPS from configuration
 *
 * @ingroup session
 */
ASCIICHAT_API uint32_t
session_capture_get_target_fps(session_capture_ctx_t *ctx);

/**
 * @brief Check if capture source has audio available
 * @param ctx Capture context (must not be NULL)
 * @return true if audio is available, false otherwise
 *
 * Returns whether the capture source has audio and it is enabled.
 *
 * @ingroup session
 */
ASCIICHAT_API bool session_capture_has_audio(session_capture_ctx_t *ctx);

/**
 * @brief Read audio samples from capture source
 * @param ctx Capture context (must not be NULL)
 * @param buffer Output buffer for audio samples (must not be NULL)
 * @param num_samples Number of samples to read
 * @return Number of samples actually read (0 if no audio available)
 *
 * Reads audio samples from the media source. Audio is read from either:
 * - File if available and enabled
 * - Microphone if using fallback
 *
 * Returns 0 if audio is not enabled or available.
 *
 * @ingroup session
 */
ASCIICHAT_API size_t session_capture_read_audio(session_capture_ctx_t *ctx,
                                                float *buffer,
                                                size_t num_samples);

/**
 * @brief Check if currently using file audio vs microphone fallback
 * @param ctx Capture context (must not be NULL)
 * @return true if using file audio, false if using microphone or no audio
 *
 * Useful for logging and debugging which audio source is active.
 *
 * @ingroup session
 */
ASCIICHAT_API bool session_capture_using_file_audio(session_capture_ctx_t *ctx);

/**
 * @brief Get the underlying media source from capture context
 * @param ctx Capture context (must not be NULL)
 * @return Pointer to media source (cast to media_source_t*), or NULL if not
 * available
 *
 * Returns the underlying media_source_t for operations like seeking,
 * pause/resume, or checking media type. Used by audio playback and
 * interactive controls (keyboard input).
 *
 * @note Pointer is owned by the capture context and should not be freed
 * @note Use for advanced control like pause/resume or seek operations
 *
 * @ingroup session
 */
ASCIICHAT_API void *
session_capture_get_media_source(session_capture_ctx_t *ctx);

/**
 * @brief Get the audio context for playback control
 * @param ctx Capture context
 * @return Audio context pointer (borrowed, not owned) or NULL
 */
void *session_capture_get_audio_context(session_capture_ctx_t *ctx);

/**
 * @brief Set the audio context for playback control
 * @param ctx Capture context (must not be NULL)
 * @param audio_ctx Audio context pointer (borrowed, not owned)
 */
ASCIICHAT_API void session_capture_set_audio_context(session_capture_ctx_t *ctx,
                                                     void *audio_ctx);

/** Capture-owner callback for on-demand local audio; NULL keeps existing
 * behavior.
 * @ingroup session
 */
typedef void *(*session_capture_audio_update_fn)(media_source_t *source,
                                                 void *user_data);
void session_capture_set_audio_updater(session_capture_ctx_t *ctx,
                                       session_capture_audio_update_fn update,
                                       void *user_data);

/** @} */

/** @} */

/** Request a source change on the capture thread. */
void session_capture_toggle_media(session_capture_ctx_t *ctx);

bool session_capture_media_active(session_capture_ctx_t *ctx);

void session_capture_redraw_media(session_capture_ctx_t *ctx);

ASCIICHAT_API asciichat_error_t
session_capture_open_media(session_capture_ctx_t *ctx, const char *path);
ASCIICHAT_API bool session_capture_cancel_open(session_capture_ctx_t *ctx);
/** Serialize decoder controls with capture-owner replacement. */
void session_capture_lock_source(session_capture_ctx_t *ctx);
void session_capture_unlock_source(session_capture_ctx_t *ctx);

/** Source identity and successful acquisition count; retained redraws do not
 * advance the serial. */
ASCIICHAT_API uint64_t session_capture_source_epoch(session_capture_ctx_t *ctx);
uint64_t session_capture_frame_serial(session_capture_ctx_t *ctx);
/** Reveal the committed source after its first frame has been published or
 * transmitted. */
ASCIICHAT_API void session_capture_complete_open(session_capture_ctx_t *ctx,
                                                 uint64_t epoch);

/** Replace the current playlist with quoted paths or URLs. */
ASCIICHAT_API asciichat_error_t
session_capture_open_playlist(session_capture_ctx_t *ctx, const char *text);
/** Queue a relative playlist change on the capture owner. */
ASCIICHAT_API void session_capture_skip_media(session_capture_ctx_t *ctx,
                                              int direction);

#ifdef __cplusplus
}
#endif
