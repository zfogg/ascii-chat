#pragma once

/**
 * @file
 * @ingroup audio
 */

/**
 * @brief 🔊 Audio Capture and Playback Interface for ascii-chat
 * @addtogroup audio
 * @{
 *
 * This header provides audio capture and playback functionality using
 * PortAudio, enabling real-time audio streaming for ascii-chat video chat
 * sessions.
 *
 * CORE FEATURES:
 * ==============
 * - Real-time audio capture from microphone/input devices
 * - Real-time audio playback to speakers/output devices
 * - Thread-safe ring buffers for audio data
 * - Low-latency audio processing
 * - Platform-specific real-time priority scheduling
 * - Configurable audio parameters (sample rate, buffer size)
 *
 * AUDIO ARCHITECTURE:
 * ===================
 * The audio system uses PortAudio for cross-platform audio I/O:
 * - Single full-duplex stream for simultaneous capture and playback
 * - Single callback receives both render and capture at EXACT same instant
 * - Perfect timing for WebRTC AEC3 echo cancellation (no ring buffer delay)
 * - Ring buffers only for network I/O (playback from jitter buffer, capture to
 * encoder)
 * - Automatic device enumeration and selection
 *
 * AUDIO PARAMETERS:
 * =================
 * - Sample Rate: 48kHz (professional quality, Opus-compatible)
 * - Channels: Interleaved stereo internally; device layouts are negotiated
 * - Buffer Size: 256 frames per buffer (low latency)
 * - Format: 32-bit floating point samples
 *
 * THREAD SAFETY:
 * ==============
 * - Audio context state protected by mutex
 * - Ring buffers provide thread-safe audio data transfer
 * - Real-time priority scheduling on supported platforms
 *
 * PLATFORM SUPPORT:
 * ==================
 * - Windows: DirectSound, WASAPI, or ASIO backends
 * - Linux: ALSA backend only (JACK explicitly disabled)
 * - macOS: CoreAudio backend
 *
 * @note Audio capture and playback can be started/stopped independently.
 * @note The audio system uses ring buffers to smooth out timing variations
 *       between capture/playback threads and network I/O.
 * @note Real-time priority is automatically requested on supported platforms
 *       to minimize audio glitches and latency.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date October 2025
 */

#include <ascii-chat/api.h>
#include <ascii-chat/audio/format.h>
#include <libplatform/atomic.h>
#include <stdbool.h>
#if defined(PLATFORM_IOS)
#include <ascii-chat/audio/ios_portaudio.h>
#elif defined(__EMSCRIPTEN__)
#include <ascii-chat/wasm/stubs/portaudio.h>
#else
#include <portaudio.h>
#endif
#ifdef __linux__
#include <sched.h>
#include <sys/resource.h>
#elif defined(__APPLE__)
#include <mach/kern_return.h>
#include <mach/mach.h>
#include <mach/thread_policy.h>
#endif

#include "../common.h"
#include "../ringbuffer.h"
#include <ascii-chat/options/options.h>
#include <libplatform/cond.h>
#include <libplatform/mutex.h>
#include <libplatform/thread.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Data Structures
 * ============================================================================
 */

/**
 * @brief When code needs to work with audio device info, it keeps `index`,
 * `max_input_channels`, `max_output_channels`, `default_sample_rate` here
 * instead of scattering it across globals. Initialization establishes the
 * handles and sizes; teardown must release any allocation, lock, thread, or
 * callback context recorded in those fields.
 * @brief Audio context for full-duplex capture and playback
 *
 * Manages a single PortAudio full-duplex stream for simultaneous audio
 * capture and playback. Uses a single callback that receives both render
 * (speaker output) and capture (microphone input) at the EXACT same instant,
 * enabling perfect timing for WebRTC AEC3 echo cancellation.
 *
 * WORKER THREAD ARCHITECTURE:
 * The audio system now uses a dedicated worker thread to move ALL heavy
 * processing (AEC3 and RMS calculations) out of the real-time
 * PortAudio callbacks. This ensures callbacks complete in <2ms (was 50-80ms).
 *
 * Architecture:
 * - PortAudio Callback (Real-Time, <2ms): Lock-free ring buffer copies only
 * - Audio callbacks: Bounded stateful sample-rate conversion when device rates
 * differ
 * - Worker Thread (Non-Real-Time): Heavy processing (AEC3, filters)
 *
 * Ring Buffers:
 * - raw_capture_rb: Callback → Worker (raw mic samples)
 * - raw_render_rb: Callback → Worker (raw speaker samples for AEC3 reference)
 * - processed_capture_rb: Worker → Network (after AEC3/filters, ready for
 * encoder)
 * - processed_playback_rb: Worker → Callback (ready for speakers)
 * - network_playback_rb: Network → Worker (decoded Opus from network)
 *
 * @note The audio context must be initialized with audio_init() before use.
 * @note Use audio_start_duplex()/audio_stop_duplex() to control the stream.
 * @note State is protected by state_mutex for thread-safe operations.
 *
 * @ingroup audio
 */
typedef struct {
  // PortAudio streams
  PaStream *duplex_stream; ///< PortAudio full-duplex stream (simultaneous
                           ///< input+output)
  PaStream
      *input_stream; ///< Separate input stream (when full-duplex unavailable)
  PaStream
      *output_stream; ///< Separate output stream (when full-duplex unavailable)

  // New architecture: 5 ring buffers for lock-free callback → worker → network
  audio_ring_buffer_t
      *raw_capture_rb; ///< Callback → Worker: Raw mic samples (no processing)
  audio_ring_buffer_t *raw_render_rb; ///< Callback → Worker: Raw speaker
                                      ///< samples (AEC3 reference)
  audio_ring_buffer_t
      *processed_playback_rb; ///< Worker → Callback: Ready for speakers

  // Legacy ring buffers (will be migrated to new architecture)
  audio_ring_buffer_t *capture_buffer;  ///< OLD: Worker → Network (will become
                                        ///< processed_capture_rb)
  audio_ring_buffer_t *playback_buffer; ///< OLD: Network → Worker (will become
                                        ///< network_playback_rb)
  audio_ring_buffer_t *render_buffer;   ///< Ring buffer for render reference
                                        ///< (separate streams mode)

  // Worker thread for heavy processing (AEC3, filters)
  platform_thread_t worker_thread;     ///< Worker thread for audio processing
  mutex_t audio_processing_wait_guard; ///< Coordinates device-worker sleep with
                                       ///< shutdown
  cond_t audio_processing_wakeup;      ///< Capture/AEC work, monitor refill, or
                                       ///< shutdown notification
  bool worker_running;                 ///< True if worker thread is running
  atomic_t worker_should_stop;         ///< Signal worker thread to exit

  // Pre-allocated worker buffers (avoid malloc in worker loop)
  float *worker_capture_batch; ///< Pre-allocated buffer for batch capture
                               ///< processing
  float *
      worker_render_batch; ///< Pre-allocated buffer for batch render processing
  float *worker_playback_batch; ///< Pre-allocated buffer for batch playback
                                ///< processing

  // State flags
  bool initialized;      ///< True if context has been initialized
  bool running;          ///< True if duplex stream is active
  bool separate_streams; ///< True if using separate input/output streams
  bool playback_only; ///< True for playback-only mode (mirror), skip microphone
                      ///< capture
  atomic_t
      shutting_down; ///< True when shutdown started - callback outputs silence
  mutex_t state_mutex; ///< Mutex protecting context state

  // Audio pipeline and device info
  void *audio_pipeline; ///< Client audio pipeline for AEC3 echo cancellation
                        ///< (opaque pointer)
  bool monitor_local_media; ///< Play local file audio in solo sessions
  uint64_t test_audio_playback_position; ///< Output callback's synthesized
                                         ///< monitor sample clock
  void *capture_media_source; ///< Borrowed local media audio; configure before
                              ///< starting duplex
  double sample_rate;         ///< Actual sample rate of streams (48kHz)
  unsigned input_device_channels;
  unsigned output_device_channels;
  audio_resampler_t capture_resampler;
  audio_resampler_t playback_resampler;
  double input_device_rate;    ///< Native sample rate of input device
  double output_device_rate;   ///< Native sample rate of output device
  double input_resample_phase; ///< Source position carried between native-rate
                               ///< input blocks
  float input_resample_previous; ///< Last input sample used at a block boundary
  bool input_resample_has_previous;  ///< Whether a prior input block has been
                                     ///< processed
  double output_resample_phase;      ///< 48 kHz source position carried between
                                     ///< output callbacks
  float output_resample_previous;    ///< Last source sample used at an output
                                     ///< boundary
  bool output_resample_has_previous; ///< Whether a prior output block has been
                                     ///< processed
  /**
   */
} audio_context_t;

/* ============================================================================
 * Audio Context Lifecycle
 * @{
 */

/**
 * @brief Initialize audio context and PortAudio
 * @param ctx Audio context to initialize (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Initializes the audio context and PortAudio library. Creates ring buffers
 * for capture and playback but does not start streams. Must be called before
 * any other audio functions.
 *
 * @note PortAudio initialization is idempotent and thread-safe.
 * @note Ring buffers are created but empty after initialization.
 * @note Use audio_start_duplex() to begin full-duplex audio I/O.
 *
 * @warning Must call audio_destroy() to clean up resources when done.
 *
 * @ingroup audio
 */
ASCIICHAT_API asciichat_error_t audio_init(audio_context_t *ctx);

/**
 * @brief Destroy audio context and clean up resources
 * @param ctx Audio context to destroy (can be NULL)
 *
 * Stops all audio streams, destroys ring buffers, and cleans up PortAudio
 * resources. Safe to call multiple times or with NULL pointer.
 *
 * @note Automatically stops capture and playback if active.
 * @note Ring buffers are destroyed and all data is lost.
 * @note PortAudio is terminated after last context is destroyed.
 *
 * @ingroup audio
 */
ASCIICHAT_API void audio_destroy(audio_context_t *ctx);

/**
 * @brief Terminate PortAudio and free all device resources
 *
 * This must be called at program shutdown to free device structures allocated
 * by ALSA/libpulse during Pa_Initialize(). Should be called AFTER all audio
 * contexts are destroyed and other session cleanup is complete.
 *
 * @note This is only needed if you want to ensure all memory is freed at exit.
 *       In normal operation, the OS will clean up when the process terminates.
 */
ASCIICHAT_API void audio_terminate_portaudio_final(void);

/**
 * @brief Set audio pipeline for echo cancellation
 * @param ctx Audio context (must not be NULL)
 * @param pipeline Client audio pipeline pointer (opaque, can be NULL)
 *
 * Associates an audio pipeline with the context for echo cancellation.
 * The pipeline is fed playback samples from the output callback,
 * allowing AEC3 to properly synchronize render and capture signals.
 *
 * @note Safe to call at any time, including before/after audio streams are
 * started.
 * @note Pass NULL to disable pipeline integration.
 *
 * @ingroup audio
 */
ASCIICHAT_API void audio_set_pipeline(audio_context_t *ctx, void *pipeline);

/** @} */

/* ============================================================================
 * Full-Duplex Audio Control
 * @{
 */

/**
 * @brief Start full-duplex audio (simultaneous capture and playback)
 * @param ctx Audio context (must not be NULL, must be initialized)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Opens a single PortAudio stream that handles BOTH input (microphone) and
 * output (speakers) simultaneously. This is CRITICAL for proper AEC3 echo
 * cancellation because:
 *
 * - Single callback receives both render and capture samples at the EXACT same
 * instant
 * - No timing mismatch between input/output callbacks
 * - No ring buffer delay for AEC3 reference signal
 * - Perfect synchronization for echo cancellation
 *
 * The duplex callback:
 * 1. Reads from playback_buffer → outputs to speakers
 * 2. Processes capture through AEC3 (using render as reference)
 * 3. Writes processed capture to capture_buffer for encoder thread
 *
 * @note Real-time priority is automatically requested for callback thread.
 * @note If already running, this function has no effect.
 *
 * @warning Both input and output devices must be available.
 *
 * @ingroup audio
 */
ASCIICHAT_API asciichat_error_t audio_start_duplex(audio_context_t *ctx);

/**
 * @brief Stop full-duplex audio
 * @param ctx Audio context (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Stops the full-duplex audio stream and closes the stream.
 *
 * @note If not running, this function has no effect.
 * @note Buffers are not cleared by this function.
 *
 * @ingroup audio
 */
ASCIICHAT_API asciichat_error_t audio_stop_duplex(audio_context_t *ctx);

/** @} */

/* ============================================================================
 * Audio I/O Operations
 * @{
 */

/**
 * @brief Read captured audio samples from capture buffer
 * @param ctx Audio context (must not be NULL)
 * @param buffer Output buffer for audio samples (must not be NULL)
 * @param num_samples Number of samples to read (must be > 0)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Reads audio samples from the capture ring buffer. Samples are in floating
 * point format (-1.0 to 1.0 range). This function is non-blocking and returns
 * whatever samples are available up to num_samples.
 *
 * @note Actual number of samples read may be less than num_samples if buffer
 *       doesn't contain enough samples.
 * @note Samples are removed from the buffer after reading.
 * @note Thread-safe: Can be called from any thread.
 *
 * @warning Buffer must be large enough to hold num_samples float values.
 *
 * @ingroup audio
 */
ASCIICHAT_API asciichat_error_t audio_read_samples(audio_context_t *ctx,
                                                   float *buffer,
                                                   int num_samples);

/**
 * @brief Write audio samples to playback buffer
 * @param ctx Audio context (must not be NULL)
 * @param buffer Input buffer of audio samples (must not be NULL)
 * @param num_samples Number of samples to write (must be > 0)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Writes audio samples to the playback ring buffer for playback. Samples
 * should be in floating point format (-1.0 to 1.0 range). This function
 * is non-blocking and writes as many samples as buffer space allows.
 *
 * @note Actual number of samples written may be less than num_samples if buffer
 *       doesn't have enough space.
 * @note Samples are queued for playback by the playback thread.
 * @note Thread-safe: Can be called from any thread.
 *
 * @warning Buffer must contain at least num_samples float values.
 *
 * @ingroup audio
 */
ASCIICHAT_API asciichat_error_t audio_write_samples(audio_context_t *ctx,
                                                    const float *buffer,
                                                    int num_samples);

/** @} */

/* ============================================================================
 * Real-Time Priority Scheduling
 * @{
 */

/**
 * @brief Request real-time priority for current thread
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Requests real-time priority scheduling for the current thread. This reduces
 * audio latency and glitches by ensuring audio threads get scheduled promptly.
 * Platform-specific implementation (SCHED_FIFO on Linux, thread priority on
 * Windows/macOS).
 *
 * @note This function should be called from audio capture/playback threads.
 * @note On some platforms, real-time priority requires appropriate permissions.
 * @note If real-time priority cannot be obtained, the function may succeed but
 *       use a lower priority level.
 *
 * @warning Real-time priority can cause system instability if misused.
 *          Only use in audio threads that process data quickly.
 *
 * @warning LIMITATION: This function only affects the calling thread. When used
 *          with PortAudio, the audio callbacks run in PortAudio's internal
 * threads, not the thread that calls audio_start_duplex. Some PortAudio
 *          backends (WASAPI, CoreAudio) automatically use real-time priority
 * for their callback threads. For other backends, this function has limited
 *          effect when called from the main thread.
 *
 * @ingroup audio
 */
asciichat_error_t audio_set_realtime_priority(void);

/** @} */

/* ============================================================================
 * Audio Device Enumeration
 * @{
 */

/** @brief Maximum length of audio device name
 * @ingroup audio
 */
#define AUDIO_DEVICE_NAME_MAX 256

/**
 * @brief Audio device information structure
 *
 * Contains information about an audio device including its index, name,
 * and capabilities (input/output channel counts).
 *
 * @ingroup audio
 */
/**
 * @brief Audio context for full-duplex capture and playback
 */
typedef struct {
  int index;                        ///< PortAudio device index
  char name[AUDIO_DEVICE_NAME_MAX]; ///< Human-readable device name
  int max_input_channels;     ///< Maximum input channels (0 if output only)
  int max_output_channels;    ///< Maximum output channels (0 if input only)
  double default_sample_rate; ///< Default sample rate in Hz
  bool is_default_input;      ///< True if this is the default input device
  bool is_default_output;     ///< True if this is the default output device
} audio_device_info_t;

/**
 * @brief List available audio input devices (microphones)
 * @param out_devices Pointer to store allocated array of devices (must not be
 * NULL)
 * @param out_count Pointer to store device count (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Enumerates all audio input devices (microphones) available on the system.
 * The caller is responsible for freeing the returned array with
 * audio_free_device_list().
 *
 * @note This function initializes PortAudio temporarily if not already
 * initialized.
 * @note Devices with maxInputChannels > 0 are included.
 *
 * @warning Must call audio_free_device_list() to free the returned array.
 *
 * @ingroup audio
 */
ASCIICHAT_API asciichat_error_t audio_list_input_devices(
    audio_device_info_t **out_devices, unsigned int *out_count);

/**
 * @brief List available audio output devices (speakers)
 * @param out_devices Pointer to store allocated array of devices (must not be
 * NULL)
 * @param out_count Pointer to store device count (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Enumerates all audio output devices (speakers/headphones) available on the
 * system. The caller is responsible for freeing the returned array with
 * audio_free_device_list().
 *
 * @note This function initializes PortAudio temporarily if not already
 * initialized.
 * @note Devices with maxOutputChannels > 0 are included.
 *
 * @warning Must call audio_free_device_list() to free the returned array.
 *
 * @ingroup audio
 */
asciichat_error_t audio_list_output_devices(audio_device_info_t **out_devices,
                                            unsigned int *out_count);

/**
 * @brief Free device list allocated by
 * audio_list_input_devices/audio_list_output_devices
 * @param devices Device array to free (can be NULL)
 *
 * Frees the device array allocated by audio_list_input_devices() or
 * audio_list_output_devices(). Safe to call with NULL.
 *
 * @ingroup audio
 */
ASCIICHAT_API void audio_free_device_list(audio_device_info_t *devices);

/** @} */

/* ============================================================================
 * Protocol Helper Functions - Audio Format Conversion
 * @{
 */

/**
 * @brief Dequantize network audio samples from int32 to float
 * @param samples_ptr Pointer to quantized samples (network byte order uint32_t
 * values)
 * @param total_samples Number of samples to convert
 * @param out_samples Output buffer for float samples (must be pre-allocated)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Converts quantized audio samples from network byte order (uint32_t) to
 * floating point format. Performs the following transformation:
 * - Read uint32_t in network byte order
 * - Convert to int32_t via ntohl()
 * - Scale to float range [-1.0, 1.0] by dividing by 2147483647.0
 *
 * This helper eliminates code duplication between server and client handlers.
 *
 * @note out_samples must be pre-allocated by caller with space for
 * total_samples floats
 * @note samples_ptr should point to total_samples * sizeof(uint32_t) bytes
 *
 * @ingroup audio
 */
ASCIICHAT_API asciichat_error_t audio_dequantize_samples(
    const uint8_t *samples_ptr, uint32_t total_samples, float *out_samples);

/** @} */

/* ============================================================================
 * Audio Ring Buffer Management
 * @{
 */

/**
 * @brief Create a new audio ring buffer (for playback with jitter buffering)
 * @return Pointer to newly created audio ring buffer, or NULL on failure
 *
 * Creates a new audio ring buffer for storing audio samples. The buffer has
 * a fixed size defined by AUDIO_RING_BUFFER_SIZE and is optimized for real-time
 * audio streaming with jitter buffering support (enabled by default).
 *
 * @note The ring buffer is thread-safe and can be used concurrently by capture
 *       and playback threads.
 * @note Ring buffer includes jitter buffer threshold for network latency
 * compensation.
 * @note Use audio_ring_buffer_create_for_capture() for capture buffers.
 *
 * @warning Must call audio_ring_buffer_destroy() to free resources.
 *
 * @ingroup audio
 */
ASCIICHAT_API audio_ring_buffer_t *audio_ring_buffer_create(void);
/** Allocate an explicitly formatted mono/stereo queue. */
ASCIICHAT_API audio_ring_buffer_t *
audio_ring_buffer_create_format(unsigned channels, bool capture);
/** Set initial 20-160 ms target before starting producer/consumer threads. */
ASCIICHAT_API void audio_ring_buffer_set_jitter_target(audio_ring_buffer_t *rb,
                                                       uint32_t samples);

/**
 * @brief Create a new audio ring buffer for capture (without jitter buffering)
 * @return Pointer to newly created audio ring buffer, or NULL on failure
 *
 * Creates an audio ring buffer optimized for direct microphone input from
 * PortAudio. Unlike playback buffers, capture buffers disable jitter buffering
 * since PortAudio writes directly from the microphone with no network latency.
 *
 * @note The ring buffer is thread-safe and can be used concurrently by capture
 *       and playback threads.
 * @note Jitter buffering is disabled for capture buffers.
 *
 * @warning Must call audio_ring_buffer_destroy() to free resources.
 *
 * @ingroup audio
 */
ASCIICHAT_API audio_ring_buffer_t *audio_ring_buffer_create_for_capture(void);

/**
 * @brief Destroy an audio ring buffer
 * @param rb Audio ring buffer to destroy (can be NULL)
 *
 * Destroys an audio ring buffer and frees all associated resources. Safe to
 * call multiple times or with NULL pointer.
 *
 * @note All samples in the buffer are discarded.
 *
 * @ingroup audio
 */
ASCIICHAT_API void audio_ring_buffer_destroy(audio_ring_buffer_t *rb);

/**
 * @brief Register audio ring buffer atomic fields for debug tracking
 * @param rb Audio ring buffer (must not be NULL)
 * @param context_name Descriptive context name for registration (e.g.
 * client_id)
 *
 * Registers all atomic fields within the audio ring buffer with the named
 * registry for debug tracking and --sync-state output. Should be called after
 * creation.
 *
 * @ingroup audio
 */
void audio_ring_buffer_register_atomics(audio_ring_buffer_t *rb,
                                        const char *context_name);

/**
 * @brief Unregister audio ring buffer atomic fields
 * @param rb Audio ring buffer (must not be NULL)
 *
 * Unregisters all atomic fields registered by
 * audio_ring_buffer_register_atomics().
 *
 * @ingroup audio
 */
void audio_ring_buffer_unregister_atomics(audio_ring_buffer_t *rb);

/**
 * @brief Clear all audio samples from ring buffer
 * @param rb Audio ring buffer (must not be NULL)
 *
 * Resets the ring buffer to empty state, clearing all samples.
 * Used during shutdown to prevent stale audio from playing.
 *
 * @ingroup audio
 */
ASCIICHAT_API void audio_ring_buffer_clear(audio_ring_buffer_t *rb);
void audio_ring_buffer_discard_pending(audio_ring_buffer_t *rb);

/**
 * @brief Write audio samples to ring buffer
 * @param rb Audio ring buffer (must not be NULL)
 * @param data Audio samples to write (must not be NULL)
 * @param samples Number of samples to write
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Writes audio samples to the ring buffer. Samples should be in floating point
 * format (-1.0 to 1.0 range). This function is non-blocking and writes as many
 * samples as buffer space allows.
 *
 * @note Actual number of samples written may be less than requested if buffer
 *       is full or nearly full.
 * @note Thread-safe: Can be called from multiple threads simultaneously.
 *
 * @warning Data must contain at least samples float values.
 *
 * @ingroup audio
 */
ASCIICHAT_API asciichat_error_t audio_ring_buffer_write(audio_ring_buffer_t *rb,
                                                        const float *data,
                                                        int samples);

/**
 * @brief Read audio samples from ring buffer
 * @param rb Audio ring buffer (must not be NULL)
 * @param data Output buffer for audio samples (must not be NULL)
 * @param samples Maximum number of samples to read
 * @return Number of samples actually read (may be less than requested)
 *
 * Reads audio samples from the ring buffer. Samples are in floating point
 * format (-1.0 to 1.0 range). This function is non-blocking and returns
 * whatever samples are available up to the requested count.
 *
 * @note Actual number of samples read may be less than samples if buffer
 *       doesn't contain enough samples.
 * @note Samples are removed from the buffer after reading.
 * @note Thread-safe: Can be called from multiple threads simultaneously.
 *
 * @warning Data buffer must be large enough to hold samples float values.
 *
 * @ingroup audio
 */
ASCIICHAT_API size_t audio_ring_buffer_read(audio_ring_buffer_t *rb,
                                            float *data, size_t samples);

/**
 * @brief Peek at available samples without consuming them (for AEC3 render
 * signal)
 *
 * This function reads samples from the jitter buffer WITHOUT advancing the
 * read_index. Used to feed audio to AEC3 for echo cancellation even during
 * jitter buffer fill period.
 *
 * @param rb Ring buffer to peek from
 * @param data Output buffer for samples
 * @param samples Number of samples to peek
 * @return Number of samples actually peeked (may be less than requested)
 *
 * @ingroup audio
 */
size_t audio_ring_buffer_peek(audio_ring_buffer_t *rb, float *data,
                              size_t samples);

/**
 * @brief Get number of samples available for reading
 * @param rb Audio ring buffer (must not be NULL)
 * @return Number of samples available to read
 *
 * Returns the current number of samples available in the ring buffer for
 * reading. Useful for determining if enough samples are available before
 * calling audio_ring_buffer_read().
 *
 * @note Thread-safe: Can be called from any thread.
 * @note Value may change immediately after return due to concurrent writes.
 *
 * @ingroup audio
 */
ASCIICHAT_API size_t audio_ring_buffer_available_read(audio_ring_buffer_t *rb);

/**
 * @brief Get number of sample slots available for writing
 * @param rb Audio ring buffer (must not be NULL)
 * @return Number of sample slots available for writing
 *
 * Returns the current number of sample slots available in the ring buffer for
 * writing. Useful for determining if enough space is available before calling
 * audio_ring_buffer_write().
 *
 * @note Thread-safe: Can be called from any thread.
 * @note Value may change immediately after return due to concurrent reads.
 *
 * @ingroup audio
 */
size_t audio_ring_buffer_available_write(audio_ring_buffer_t *rb);

/** @} */

/* ============================================================================
 * Audio Resampling Utilities
 * @{
 */

/**
 * @brief Resample audio using linear interpolation
 * @param src Source samples at src_rate
 * @param src_samples Number of source samples
 * @param dst Destination buffer at dst_rate
 * @param dst_samples Number of destination samples to produce
 * @param src_rate Source sample rate (e.g., 48000)
 * @param dst_rate Destination sample rate (e.g., 44100)
 *
 * Performs simple linear interpolation resampling from one sample rate to
 * another. Suitable for real-time audio where computational efficiency is more
 * important than perfect audio quality. For higher quality, consider a
 * polyphase resampler.
 *
 * Example usage:
 * @code
 * // Resample from 48kHz buffer to 44.1kHz output
 * size_t in_samples = 960;  // 20ms at 48kHz
 * size_t out_samples = 882; // 20ms at 44.1kHz
 * resample_linear(input, in_samples, output, out_samples, 48000, 44100);
 * @endcode
 *
 * @note If src_samples or dst_samples is 0, dst is filled with silence.
 * @note Thread-safe: No shared state.
 *
 * @ingroup audio
 */
void resample_linear(const float *src, size_t src_samples, float *dst,
                     size_t dst_samples, double src_rate, double dst_rate);

/** @} */

/* ============================================================================
 * Audio Batch Packet Format
 * @{
 */

/**
 * @brief Parsed audio batch packet header information
 *
 * Contains unpacked and validated audio batch metadata extracted from
 * PACKET_TYPE_AUDIO_BATCH packets. This structure is used by both server and
 * client protocol handlers to process batched audio frames.
 *
 * Audio Batch Packet Format:
 * The audio batch packet contains multiple audio frames in a single packet
 * to improve bandwidth efficiency. The packet structure includes:
 * - batch_count: Number of individual audio frames in this batch
 * - total_samples: Total number of audio samples across all frames
 * - sample_rate: Sample rate (Hz) for this batch
 * - channels: Number of audio channels (mono=1, stereo=2)
 * - Followed by: Packed audio frames
 *
 * @ingroup audio
 */
typedef struct {
  uint32_t batch_count;   ///< Number of audio frames in this batch
  uint32_t total_samples; ///< Total number of samples across all frames
  uint32_t sample_rate;   ///< Sample rate in Hz (e.g., 48000)
  uint32_t channels;      ///< Number of channels (1=mono, 2=stereo)
} audio_batch_info_t;

/**
 * @brief Parse an audio batch packet header from raw packet data
 *
 * Performs the following validations:
 * 1. Checks that the data pointer is not NULL
 * 2. Checks that len is at least sizeof(audio_batch_header_t)
 * 3. Verifies that batch_count and channels are within reasonable bounds
 * 4. Unpacks all 32-bit values from network byte order to host byte order
 *
 * @param data Pointer to packet data (must not be NULL)
 * @param len Length of packet data in bytes
 * @param[out] out_batch Pointer to audio_batch_info_t struct to fill with
 * parsed data
 *
 * @return ASCIICHAT_OK if parsing succeeded
 * @return ERROR_INVALID_PARAM if data is NULL or out_batch is NULL
 * @return ERROR_INVALID_PARAM if len is too small for the header
 *
 * Usage:
 * @code
 * audio_batch_info_t batch;
 * asciichat_error_t result = audio_parse_batch_header(packet_data, packet_len,
 * &batch); if (result != ASCIICHAT_OK) { log_error("Failed to parse audio
 * batch: %d", result); return;
 * }
 *
 * // Now batch.batch_count, batch.sample_rate, etc. are ready to use
 * log_debug("Audio batch: %u frames at %u Hz, %u channels",
 *           batch.batch_count, batch.sample_rate, batch.channels);
 * @endcode
 *
 * @ingroup audio
 */
ASCIICHAT_API asciichat_error_t audio_parse_batch_header(
    const void *data, size_t len, audio_batch_info_t *out_batch);

/**
 * @brief Validate audio batch parameters for sanity
 *
 * Checks that parsed batch parameters are within acceptable ranges.
 * Performs these checks:
 * - batch_count > 0 and <= MAX_BATCH_SIZE
 * - sample_rate is a standard rate (8000, 16000, 24000, 48000, etc.)
 * - channels is 1 (mono) or 2 (stereo)
 * - total_samples is consistent with batch_count
 *
 * @param batch Pointer to audio_batch_info_t struct to validate
 *
 * @return ASCIICHAT_OK if batch parameters are valid
 * @return ERROR_INVALID_PARAM if any parameter is out of range
 *
 * Usage:
 * @code
 * audio_batch_info_t batch;
 * audio_parse_batch_header(data, len, &batch);
 *
 * if (audio_validate_batch_params(&batch) != ASCIICHAT_OK) {
 *     log_error("Audio batch parameters invalid");
 *     return;
 * }
 * @endcode
 *
 * @ingroup audio
 */
asciichat_error_t audio_validate_batch_params(const audio_batch_info_t *batch);

/**
 * @brief Check if a sample rate is a standard/supported rate
 *
 * Supported rates: 8000, 16000, 24000, 32000, 44100, 48000, 96000, 192000
 *
 * @param sample_rate Sample rate in Hz
 * @return true if the sample rate is supported, false otherwise
 *
 * Usage:
 * @code
 * if (!audio_is_supported_sample_rate(batch.sample_rate)) {
 *     log_error("Unsupported sample rate: %u", batch.sample_rate);
 *     return;
 * }
 * @endcode
 *
 * @ingroup audio
 */
bool audio_is_supported_sample_rate(uint32_t sample_rate);

/**
 * @brief Flush all audio buffers to synchronize with seek operations
 * @param ctx Audio context (must not be NULL)
 *
 * Clears the playback buffers when seeking occurs. This prevents 5-10 seconds
 * of old audio from playing after a seek operation. Called by keyboard handler
 * when user presses seek arrow keys.
 *
 * @ingroup audio
 */
ASCIICHAT_API void audio_flush_playback_buffers(audio_context_t *ctx);

/**
 * @brief Determine if microphone should be enabled based on audio source
 * setting and media state
 *
 * Smart helper function for determining microphone input availability based on:
 * - User's --audio-capture-source preference (auto, microphone, media, both,
 * remote)
 * - Whether media audio is currently being played (--file or --url)
 *
 * @param source Audio capture policy from --audio-capture-source option
 * @param has_media_audio True if media with audio is being played, false
 * otherwise
 *
 * @return true if microphone should be enabled, false otherwise
 *
 * Behavior by capture source value:
 * - AUDIO_CAPTURE_SOURCE_AUTO: Enable microphone only when no media audio
 * (smart default)
 * - AUDIO_CAPTURE_SOURCE_MIC: Always enable microphone (ignore media state)
 * - AUDIO_CAPTURE_SOURCE_MEDIA: Never enable microphone (media-only)
 * - AUDIO_CAPTURE_SOURCE_BOTH: Always enable microphone (allow simultaneous
 * capture)
 * - AUDIO_CAPTURE_SOURCE_REMOTE: Disable microphone and local media capture
 *
 * Usage:
 * @code
 * bool has_media = (media_file && strlen(media_file) > 0);
 * bool enable_mic =
 * audio_should_enable_microphone(GET_OPTION(audio_capture_source), has_media);
 * if (enable_mic) {
 *     audio_ctx->playback_only = false;  // Allow microphone capture
 * } else {
 *     audio_ctx->playback_only = true;   // Disable microphone to prevent
 * interference
 * }
 * @endcode
 *
 * @ingroup audio
 */
ASCIICHAT_API bool audio_should_enable_microphone(audio_capture_source_t source,
                                                  bool has_media_audio);

#ifdef __cplusplus
}
#endif

/** @} */
