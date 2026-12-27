
/* Storage capacities in elements; text buffers include the terminating NUL. */

#include "connection_internal.h"
#include <ascii-chat/audio/limits.h>
#include <ascii-chat/network/errors.h>
#include <ascii-chat/otel.h>
/**
 * @file
 * @ingroup client_audio
 * @brief 🔊 Client audio management: capture thread, sample processing, and
 * playback coordination
 *
 * The audio system implements a dual-thread architecture:
 * - **Capture Thread**: Records microphone input and transmits to server
 * - **Playback System**: Receives server audio and plays through speakers
 * - **Processing Pipeline**: Real-time audio enhancement and filtering
 * - **Coordination**: Thread-safe communication between capture and playback
 *
 * ## Audio Processing Pipeline
 *
 * Both incoming and outgoing audio undergo comprehensive processing:
 * 1. **High-pass Filter**: Removes low-frequency rumble and noise
 * 2. **Noise Gate**: Eliminates background noise during silence
 * 3. **Dynamic Range**: Soft clipping to prevent harsh distortion
 * 4. **Volume Control**: Configurable boost for optimal listening levels
 * 5. **Batching**: Groups samples for efficient network transmission
 *
 * ## Capture Thread Management
 *
 * Audio capture runs in a dedicated thread:
 * - **Continuous Recording**: Real-time microphone sample capture
 * - **Processing Chain**: Applies filters and enhancement algorithms
 * - **Network Transmission**: Sends processed samples to server
 * - **Adaptive Quality**: Noise gate reduces traffic during silence
 * - **Thread Safety**: Coordinated shutdown and resource management
 *
 * ## Batching and Network Efficiency
 *
 * Audio samples are batched for network efficiency:
 * - **Batch Accumulation**: Collect multiple sample packets
 * - **Smart Transmission**: Send batches when full or gate closes
 * - **Reduced Overhead**: Fewer network packets for better performance
 * - **Quality Preservation**: Maintain audio quality while optimizing bandwidth
 *
 * ## Platform Audio Integration
 *
 * Uses PortAudio for cross-platform audio support:
 * - **Device Enumeration**: Automatic microphone and speaker detection
 * - **Format Negotiation**: Optimal sample rate and bit depth selection
 * - **Low Latency**: Optimized for real-time audio processing
 * - **Error Handling**: Graceful handling of device conflicts and changes
 *
 * ## Integration Points
 *
 * - **main.c**: Audio subsystem lifecycle and initialization
 * - **server.c**: Audio packet transmission to server
 * - **protocol.c**: Incoming audio packet processing and dispatch
 * - **lib/audio.c**: Low-level PortAudio device management
 * - **lib/mixer.c**: Audio filtering and processing algorithms
 *
 * ## Error Handling
 *
 * Audio errors handled with graceful degradation:
 * - **Device Unavailable**: Continue without audio, log warnings
 * - **Processing Errors**: Skip problematic samples, maintain stream
 * - **Network Errors**: Continue processing, let connection management handle
 * - **Resource Errors**: Clean shutdown with proper resource release
 *
 * ## Resource Management
 *
 * Careful audio resource lifecycle:
 * - **Context Management**: Proper PortAudio context initialization/cleanup
 * - **Thread Coordination**: Clean thread shutdown and resource release
 * - **Buffer Management**: Efficient sample buffer allocation and reuse
 * - **Device Release**: Proper microphone and speaker device cleanup
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date 2025
 */

/**
 * @weakgroup client_audio
 * @{
 */

#include "../main.h" // Global exit API
#include "audio.h"
#include "capture.h"
#include "main.h"
#include "server.h"
#include <ascii-chat/audio/analysis.h>
#include <ascii-chat/media/source.h>
#include <ascii-chat/util/fps.h>
#include <ascii-chat/util/thread.h>
#include <ascii-chat/util/time.h> // For timing instrumentation
#include <libplatform/lifecycle.h>

#include <ascii-chat/audio/audio.h> // lib/audio/audio.h for PortAudio wrapper
#include <ascii-chat/audio/client_pipeline.h> // Unified audio processing pipeline
#include <ascii-chat/audio/wav_writer.h>      // WAV file dumping for debugging
#include <ascii-chat/common.h>
#include <libplatform/system.h> // For platform_memcpy
#include <options/options.h>
#include <options/rcu.h> // For RCU-based options access

#include <ascii-chat/debug/named.h> // For NAMED_REGISTER_ATOMIC macro
#include <libplatform/atomic.h>
#include <math.h>
#include <string.h>

#include <ascii-chat/common/sync.h>
#include <ascii-chat/thread_pool.h>
#include <libplatform/compiler.h>
#include <libplatform/filesystem.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>

/* ============================================================================
 * Audio System State
 * ============================================================================
 */

/**
 * @brief Global audio context for PortAudio operations
 *
 * Maintains the PortAudio stream state, audio format configuration, and
 * device information. Initialized during audio subsystem startup, cleaned
 * up during shutdown.
 *
 * @ingroup client_audio
 */
static audio_context_t g_audio_context = {0};

/**
 * @brief Lifecycle guard for audio initialization
 *
 * Ensures only one thread can initialize/reinitialize the global audio context
 * at a time, preventing race conditions in worker thread creation.
 *
 * @ingroup client_audio
 */
static lifecycle_t g_audio_client_init_lc = LIFECYCLE_INIT;

/* ============================================================================
 * Audio Debugging - WAV File Dumpers
 * ============================================================================
 */

/** WAV writer for raw captured audio (before processing) */
static wav_writer_t *g_wav_capture_raw = NULL;

/** WAV writer for processed audio (after AGC/filters, before network) */
static wav_writer_t *g_wav_capture_processed = NULL;

/** WAV writer for received audio (from server, before playback) */
static wav_writer_t *g_wav_playback_received = NULL;

static bool audio_dump_directory(char *directory, size_t capacity) {
  const char *selected = SAFE_GETENV("ASCIICHAT_DUMP_AUDIO_DIR");
  if (selected && selected[0]) {
    int written = safe_snprintf(directory, capacity, "%s", selected);
    return written >= 0 && (size_t)written < capacity;
  }
  return platform_get_temp_dir(directory, capacity);
}

/* ============================================================================
 * Audio Capture Thread Management
 * ============================================================================
 */

/* ============================================================================
 * Async Audio Packet Queue (decouples capture from network I/O)
 * ============================================================================
 */

/**
 * @brief Queue an audio packet for async sending (non-blocking)
 *
 * Called by capture thread. Returns immediately without blocking on network.
 *
 * @param opus_data Encoded Opus data
 * @param opus_size Size of Opus data
 * @param frame_sizes Array of frame sizes
 * @param frame_count Number of frames
 * @return 0 on success, -1 if queue is full
 */
static int audio_queue_packet(client_connection_t *connection,
                              const uint8_t *opus_data, size_t opus_size,
                              const uint16_t *frame_sizes, int frame_count) {
  if (connection->audio_send_direct) {
    asciichat_errno_scope_t scope = errno_scope_begin();
    asciichat_error_t result = threaded_send_audio_opus_batch(
        connection, opus_data, opus_size, frame_sizes, frame_count);
    errno_scope_end(scope, ASCIICHAT_ERRNO_HANDLED);
    return result == ASCIICHAT_OK ? 0 : -1;
  }
  if (!lifecycle_is_initialized(&connection->audio_send_queue_lc) ||
      !opus_data || opus_size == 0) {
    return -1;
  }

  mutex_lock(&connection->audio_send_queue_mutex);

  // Check if queue is full
  int next_head =
      (connection->audio_send_queue_head + 1) % AUDIO_SEND_QUEUE_SIZE;
  if (next_head == connection->audio_send_queue_tail) {
    mutex_unlock(&connection->audio_send_queue_mutex);
    log_warn_every(LOG_RATE_FAST, "Audio send queue full, dropping packet");
    return -1;
  }

  // Copy packet to queue
  audio_send_packet_t *packet =
      &connection->audio_send_queue[connection->audio_send_queue_head];
  if (opus_size > sizeof(packet->data)) {
    mutex_unlock(&connection->audio_send_queue_mutex);
    log_warn("Audio packet too large for queue: %zu > %zu bytes", opus_size,
             sizeof(packet->data));
    return -1;
  }

  memcpy(packet->data, opus_data, opus_size);
  packet->size = opus_size;
  packet->frame_count = frame_count;
  packet->telemetry_context = ascii_otel_context();
  for (int i = 0; i < frame_count && i < MAX_BATCH_FRAMES; i++) {
    packet->frame_sizes[i] = frame_sizes[i];
  }
  connection->audio_send_queue_head = next_head;

  // Signal sender thread (must be held while signaling)
  cond_signal(&connection->audio_send_queue_cond);
  mutex_unlock(&connection->audio_send_queue_mutex);

  return 0;
}

/**
 * @brief Audio sender thread function
 *
 * Pulls packets from the queue and sends them to the server.
 * Network I/O blocking happens here, not in the capture thread.
 */
static void *audio_sender_thread_func(void *arg) {
  client_connection_t *connection = arg;
  log_debug("Audio sender thread started");

  int send_count = 0;

  while (!atomic_load_bool(&connection->audio_sender_should_exit)) {
    mutex_lock(&connection->audio_send_queue_mutex);

    // Wait for packet or exit signal (cond_wait re-acquires mutex before
    // returning)
    while (connection->audio_send_queue_head ==
               connection->audio_send_queue_tail &&
           !atomic_load_bool(&connection->audio_sender_should_exit)) {
      cond_wait(&connection->audio_send_queue_cond,
                &connection->audio_send_queue_mutex);
    }

    // Check exit flag after waking from cond_wait
    if (atomic_load_bool(&connection->audio_sender_should_exit)) {
      mutex_unlock(&connection->audio_send_queue_mutex);
      break;
    }

    // Safety check: ensure queue actually has data (handle spurious wakeups)
    if (connection->audio_send_queue_head ==
        connection->audio_send_queue_tail) {
      // Spurious wakeup - queue is empty, go back to waiting
      mutex_unlock(&connection->audio_send_queue_mutex);
      continue;
    }

    // Dequeue packet
    audio_send_packet_t packet =
        connection->audio_send_queue[connection->audio_send_queue_tail];
    connection->audio_send_queue_tail =
        (connection->audio_send_queue_tail + 1) % AUDIO_SEND_QUEUE_SIZE;

    mutex_unlock(&connection->audio_send_queue_mutex);
    ASCII_OTEL_SCOPE_PARENT(CLIENT_AUDIO_SEND, &packet.telemetry_context);

    // Send packet (may block on network I/O - that's OK, we're not in capture
    // thread)
    asciichat_errno_scope_t send_scope = errno_scope_begin();
    uint64_t network_send_audio_start_ns = time_get_ns();
    asciichat_error_t send_result =
        threaded_send_audio_opus_batch(connection, packet.data, packet.size,
                                       packet.frame_sizes, packet.frame_count);
    double send_time_ns =
        (double)time_elapsed_ns(network_send_audio_start_ns, time_get_ns());

    send_count++;
    if (send_result != ASCIICHAT_OK) {
      LOG_ERRNO_IF_SET("Failed to send audio packet");
      if (!network_error_is_local_rejection(send_result))
        break;
      errno_scope_end(send_scope, ASCIICHAT_ERRNO_HANDLED);
    } else {
      ASSERT_NO_ERRNO_SINCE(send_scope);
      errno_scope_end(send_scope, ASCIICHAT_ERRNO_HANDLED);
    }
    if (send_result == ASCIICHAT_OK && send_count % 50 == 0) {
      char duration_str[TIME_DURATION_BUFFER_SIZE];
      time_pretty((uint64_t)(send_time_ns), -1, duration_str,
                  sizeof(duration_str));
      log_debug("Audio network send #%d: %zu bytes (%d frames) in %s",
                send_count, packet.size, packet.frame_count, duration_str);
    }
  }

  // Clean up thread-local error context before exit

  // Signal that audio sender thread has exited
  atomic_store_bool(&connection->audio_sender_exited, true);

  return NULL;
}

/**
 * @brief Initialize async audio sender queue and thread
 *
 * Uses mutex protection to prevent TOCTOU race conditions where multiple
 * threads might attempt initialization simultaneously.
 *
 * Called from protocol_start_connection() after server connection succeeds,
 * to prevent deadlock if connection fails before capture thread starts.
 */
asciichat_error_t audio_sender_init(client_connection_t *connection) {
  if (mutex_init(&connection->audio_send_queue_mutex,
                 "audio_send_queue_mutex") != 0) {
    return SET_ERRNO(ERROR_THREAD, "Audio queue mutex initialization failed");
  }
  connection->audio_queue_mutex_initialized = true;
  if (client_connection_checkpoint("audio-queue-mutex") != ASCIICHAT_OK)
    return ERROR_THREAD;
  if (cond_init(&connection->audio_send_queue_cond, "audio_send_queue_cond") !=
      0) {
    return SET_ERRNO(ERROR_THREAD,
                     "Audio queue condition initialization failed");
  }
  connection->audio_queue_cond_initialized = true;
  lifecycle_init(&connection->audio_send_queue_lc, "audio_queue");
  if (client_connection_checkpoint("audio-queue") != ASCIICHAT_OK)
    return ERROR_THREAD;
  acip_transport_t *transport = atomic_ptr_load(&connection->transport);
  if (transport && transport->outbound) {
    // Admission copies bounded audio into the transport queue without socket
    // I/O.
    connection->audio_send_direct = true;
    atomic_store_bool(&connection->audio_sender_exited, true);
    return client_connection_checkpoint("audio-sender");
  }
  asciichat_error_t result = thread_pool_spawn(connection->client_worker_pool,
                                               audio_sender_thread_func,
                                               connection, 5, "audio_sender");
  if (result != ASCIICHAT_OK)
    return result;
  connection->audio_sender_thread_created = true;
  return client_connection_checkpoint("audio-sender");
}

/**
 * @brief Cleanup async audio sender
 */
void audio_sender_cleanup(client_connection_t *connection) {
  if (!connection)
    return;
  // Signal thread to exit
  if (lifecycle_is_initialized(&connection->audio_send_queue_lc)) {
    atomic_store_bool(&connection->audio_sender_should_exit, true);
    mutex_lock(&connection->audio_send_queue_mutex);
    cond_signal(&connection->audio_send_queue_cond);
    mutex_unlock(&connection->audio_send_queue_mutex);
  }

  // The worker is joined by thread_pool_stop_all() in client_connection_stop().
  // Keep the queue synchronization objects alive until that join completes.
  if (THREAD_IS_CREATED(connection->audio_sender_thread_created)) {
    log_debug("Audio sender thread will be joined by thread pool");
  }
}

void audio_sender_finalize(client_connection_t *connection) {
  if (!connection)
    return;
  if (connection->audio_queue_cond_initialized) {
    cond_destroy(&connection->audio_send_queue_cond);
    connection->audio_queue_cond_initialized = false;
  }
  if (connection->audio_queue_mutex_initialized) {
    mutex_destroy(&connection->audio_send_queue_mutex);
    connection->audio_queue_mutex_initialized = false;
  }
  lifecycle_shutdown(&connection->audio_send_queue_lc);
}

/* ============================================================================
 * Audio Processing Constants
 * ============================================================================
 */

/** Audio volume boost multiplier for received samples */
#define AUDIO_VOLUME_BOOST 1.0f // No boost/attenuation

/* ============================================================================
 * Audio Processing Functions
 * ============================================================================
 */

/**
 * Process received audio samples from server
 *
 * Uses the audio pipeline for processing:
 * 1. Input validation and size checking
 * 2. Feed samples to pipeline (applies soft clipping)
 * 3. Feed echo reference for AEC
 * 4. Submit processed samples to PortAudio playback queue
 *
 * @param samples Raw audio sample data from server
 * @param num_samples Number of samples in the buffer
 *
 * @ingroup client_audio
 */
void audio_process_received_samples(client_connection_t *connection,
                                    const float *samples, int num_samples) {
  // Validate parameters
  if (!connection || !connection->audio_context || !samples ||
      num_samples <= 0) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid audio samples: samples=%p, num_samples=%d",
              (void *)samples, num_samples);
    return;
  }

  if (!GET_OPTION(audio_enabled)) {
    log_warn_every(NS_PER_MS_INT,
                   "Received audio samples but audio is disabled");
    return;
  }

  // Allow both single packets and batched packets
  if (num_samples > AUDIO_OPUS_MAX_DECODE_SAMPLES * AUDIO_CHANNELS ||
      num_samples % AUDIO_CHANNELS) {
    log_warn("Invalid audio sample count: %d (maximum %d)", num_samples,
             AUDIO_OPUS_MAX_DECODE_SAMPLES * AUDIO_CHANNELS);
    return;
  }

  // Calculate RMS energy of received samples
  float sum_squares = 0.0f;
  for (int i = 0; i < num_samples; i++) {
    sum_squares += samples[i] * samples[i];
  }
  float received_rms = sqrtf(sum_squares / num_samples);

  // DUMP: Received audio from server (before playback processing)
  if (g_wav_playback_received) {
    wav_writer_write(g_wav_playback_received, samples, num_samples);
  }

  // Track samples for analysis
  if (GET_OPTION(audio_analysis_enabled)) {
    for (int i = 0; i < num_samples; i += AUDIO_CHANNELS) {
      audio_analysis_track_received_sample((samples[i] + samples[i + 1]) *
                                           0.5f);
    }
  }

  // Copy samples to playback buffer (no processing needed - mixer already
  // handled clipping)
  float audio_buffer[AUDIO_OPUS_MAX_DECODE_SAMPLES * AUDIO_CHANNELS];
  memcpy(audio_buffer, samples, (size_t)num_samples * sizeof(float));

  // DEBUG: Log what we're writing to playback buffer (with first 4 samples to
  // verify audio integrity)
  int recv_count = ++connection->audio_receive_count;
  if (recv_count <= 10 || recv_count % 50 == 0) {
    float peak = 0.0f;
    for (int i = 0; i < num_samples; i++) {
      float abs_val = fabsf(samples[i]);
      if (abs_val > peak)
        peak = abs_val;
    }
    log_debug("CLIENT AUDIO RECV #%d: %d samples, RMS=%.6f, Peak=%.6f, "
              "first4=[%.4f,%.4f,%.4f,%.4f]",
              recv_count, num_samples, received_rms, peak,
              num_samples > 0 ? samples[0] : 0.0f,
              num_samples > 1 ? samples[1] : 0.0f,
              num_samples > 2 ? samples[2] : 0.0f,
              num_samples > 3 ? samples[3] : 0.0f);
  }

  // Submit to playback system (goes to jitter buffer and speakers)
  // NOTE: AEC3's AnalyzeRender is called in output_callback() when audio
  // actually plays, NOT here. The jitter buffer adds 50-100ms delay, so calling
  // AnalyzeRender here would give AEC3 the wrong timing and break echo
  // cancellation.
  audio_write_samples(connection->audio_context, audio_buffer, num_samples);

  // Log latency after writing to playback buffer
  if (connection->audio_context->playback_buffer) {
    size_t buffer_samples = audio_ring_buffer_available_read(
        connection->audio_context->playback_buffer);
    float buffer_latency_ms =
        (float)buffer_samples * 1000.0f / (AUDIO_SAMPLE_RATE * AUDIO_CHANNELS);
    log_dev_every(
        500 * US_PER_MS_INT,
        "LATENCY: Client playback buffer after recv: %.1fms (%zu samples)",
        buffer_latency_ms, buffer_samples);
  }

#ifdef DEBUG_AUDIO
  log_debug_every(US_PER_SEC_INT, "Processed %d received audio samples",
                  num_samples);
#endif
}

/* ============================================================================
 * Audio Capture Thread Implementation
 * ============================================================================
 */

/**
 * Main audio capture thread function
 *
 * Uses ClientAudioPipeline for unified audio processing:
 * 1. Check global shutdown flags and connection status
 * 2. Read raw samples from microphone device
 * 3. Process through pipeline (AEC, filters, AGC, noise gate, Opus encode)
 * 4. Send encoded Opus packets to server
 *
 * The pipeline handles all audio processing in a single call:
 * - Acoustic Echo Cancellation (Speex AEC)
 * - Noise suppression and AGC (Speex preprocessor)
 * - Highpass/lowpass filters
 * - Noise gate and compressor
 * - Opus encoding
 *
 * @param arg Unused thread argument
 * @return NULL on thread exit
 *
 * @ingroup client_audio
 */
static void *audio_capture_thread_func(void *arg) {
  client_connection_t *connection = arg;

  log_debug("Audio capture thread started");

  // FPS tracking for audio capture thread (tracking Opus frames, ~50 FPS at
  // 20ms per frame)
  fps_t fps_tracker = {0};
  bool fps_tracker_initialized = false;
  if (!fps_tracker_initialized) {
    fps_init(&fps_tracker, 25,
             "AUDIO_TX"); // Two 20 ms Opus frames per network batch.
    fps_tracker_initialized = true;
  }

  // Detailed timing stats
  double total_loop_ns = 0;
  double total_read_ns = 0;
  double total_encode_ns = 0;
  double total_queue_ns = 0;
  double max_loop_ns = 0;
  double max_read_ns = 0;
  double max_encode_ns = 0;
  double max_queue_ns = 0;
  uint64_t timing_loop_count = 0;
  int total_reads = 0;
  int norm_count = 0;
  int read_count = 0;
  int encode_count = 0;
  int batch_send_count = 0;
  int timeout_flush_count = 0;

// Opus frame size: OPUS_FRAME_SAMPLES samples = 20ms @ 48kHz (must match
// pipeline config)
#define OPUS_MAX_PACKET_SIZE 500 // Max Opus packet size

  // Read enough samples per iteration to drain faster than we fill
  // Buffer holds multiple Opus frames worth to prevent overflow
  // 4 frames = 3840 samples = 80ms, but we'll read what's available up to this
#define CAPTURE_READ_SIZE ((OPUS_FRAME_SAMPLES * AUDIO_CHANNELS) * 4)

  float audio_buffer[CAPTURE_READ_SIZE];
  // Accumulator for building complete Opus frames
  float opus_frame_buffer[(OPUS_FRAME_SAMPLES * AUDIO_CHANNELS)];
  int opus_frame_samples_collected = 0;

  // Keep each burst below the server's per-listener queue capacity. Large
  // capture batches make the mixer discard speech even on a fast connection.
#define CAPTURE_BATCH_FRAMES 2
#define BATCH_TIMEOUT_NS                                                       \
  (CAPTURE_BATCH_FRAMES * CLIENT_AUDIO_PIPELINE_FRAME_MS * NS_PER_MS_INT)
  uint8_t batch_buffer[CAPTURE_BATCH_FRAMES * OPUS_MAX_PACKET_SIZE];
  uint16_t batch_frame_sizes[CAPTURE_BATCH_FRAMES];
  int batch_frame_count = 0;
  size_t batch_total_size = 0;
  uint64_t batch_start_time_ns = 0;
  bool batch_has_data = false;

  while (!should_exit() && !server_connection_is_lost(connection)) {
    uint64_t audio_capture_loop_iteration_start_ns = time_get_ns();
    timing_loop_count++;

    if (!server_connection_is_active(connection)) {
      platform_sleep_us(100 * US_PER_MS_INT); // Wait for connection
      continue;
    }

    // Check if pipeline is ready
    if (!connection->audio_pipeline) {
      platform_sleep_us(100 * US_PER_MS_INT);
      continue;
    }

    // Check how many samples are available in the ring buffer
    size_t available = audio_ring_buffer_available_read(
        connection->audio_context->capture_buffer);
    if (available <= 0) {
      // Flush partial batch before sleeping (prevent starvation during idle
      // periods)
      if (batch_has_data && batch_frame_count > 0) {
        uint64_t now_ns = time_get_ns();
        uint64_t elapsed_ns = time_elapsed_ns(batch_start_time_ns, now_ns);

        if (elapsed_ns >= BATCH_TIMEOUT_NS) {
          ASCII_OTEL_SCOPE(CLIENT_AUDIO_CAPTURE);
          long elapsed_ms = (long)time_ns_to_ms(elapsed_ns);
          log_debug_every(
              LOG_RATE_FAST,
              "Idle timeout flush: %d frames (%zu bytes) after %ld ms",
              batch_frame_count, batch_total_size, elapsed_ms);
          (void)audio_queue_packet(connection, batch_buffer, batch_total_size,
                                   batch_frame_sizes, batch_frame_count);
          batch_frame_count = 0;
          batch_total_size = 0;
          batch_has_data = false;
        }
      }

      // Sleep briefly to reduce CPU usage when idle
      // 5ms polling = 200 times/sec, fast enough to catch audio promptly
      // Note: 50ms was causing 872ms gaps in audio transmission!
      platform_sleep_us(5 *
                        US_PER_MS_INT); // 5ms (was 50ms - caused huge gaps!)
      continue;
    }

    ASCII_OTEL_SCOPE(CLIENT_AUDIO_CAPTURE);
    // Read as many samples as possible (up to CAPTURE_READ_SIZE) to drain
    // faster This prevents buffer overflow when processing is slower than
    // capture
    int to_read =
        (int)((available < CAPTURE_READ_SIZE) ? available : CAPTURE_READ_SIZE);

    uint64_t audio_read_samples_start_ns = time_get_ns();
    asciichat_error_t read_result =
        audio_read_samples(connection->audio_context, audio_buffer, to_read);
    double read_time_ns =
        (double)time_elapsed_ns(audio_read_samples_start_ns, time_get_ns());

    total_read_ns += read_time_ns;
    if (read_time_ns > max_read_ns)
      max_read_ns = read_time_ns;

    if (read_result != ASCIICHAT_OK) {
      log_error("Failed to read audio samples from ring buffer");
      platform_sleep_us(
          5 * US_PER_MS_INT); // 5ms (error path - was 50ms, caused gaps!)
      continue;
    }

    int samples_read = to_read;

    // Log every 10 reads to see if we're getting samples
    total_reads++;
    if (total_reads % 10 == 0) {
      log_debug(
          "Audio capture loop iteration #%d: available=%d, samples_read=%d",
          total_reads, available, samples_read);
    }

    if (samples_read > 0) {
      // Normalize input to prevent clipping: bring peak to ±0.99
      // Calculate peak level first
      float peak = 0.0f;
      for (int i = 0; i < samples_read; i++) {
        float abs_val = fabsf(audio_buffer[i]);
        if (abs_val > peak)
          peak = abs_val;
      }

      // Apply normalization if peak exceeds 1.0
      // Use 0.99 to leave headroom for processing
      if (peak > 1.0f) {
        float gain = 0.99f / peak;
        for (int i = 0; i < samples_read; i++) {
          audio_buffer[i] *= gain;
        }
        norm_count++;
        if (norm_count <= 5 || norm_count % 100 == 0) {
          log_debug("Input normalization #%d: peak=%.4f, gain=%.4f", norm_count,
                    peak, gain);
        }
      }

      // DUMP: Raw captured audio (before any processing)
      if (g_wav_capture_raw) {
        wav_writer_write(g_wav_capture_raw, audio_buffer, samples_read);
      }

      // DEBUG: Log EVERY read to see what we're getting from the ring buffer
      read_count++;
      float sum_squares = 0.0f;
      for (int i = 0; i < samples_read && i < 10; i++) {
        sum_squares += audio_buffer[i] * audio_buffer[i];
      }
      float rms = sqrtf(sum_squares / (samples_read > 10 ? 10 : samples_read));
      if (read_count <= 5 || read_count % 20 == 0) {
        log_debug("Audio capture read #%d: available=%d, samples_read=%d, "
                  "first=[%.6f,%.6f,%.6f], RMS=%.6f",
                  read_count, available, samples_read,
                  samples_read > 0 ? audio_buffer[0] : 0.0f,
                  samples_read > 1 ? audio_buffer[1] : 0.0f,
                  samples_read > 2 ? audio_buffer[2] : 0.0f, rms);
      }

      // Track sent samples for analysis
      if (GET_OPTION(audio_analysis_enabled)) {
        for (int i = 0; i < samples_read; i += AUDIO_CHANNELS) {
          audio_analysis_track_sent_sample(
              (audio_buffer[i] + audio_buffer[i + 1]) * 0.5f);
        }
      }

      // Accumulate samples into Opus frame buffer
      int samples_to_process = samples_read;
      int sample_offset = 0;

      while (samples_to_process > 0) {
        // How many samples can we add to current frame?
        int space_in_frame = (OPUS_FRAME_SAMPLES * AUDIO_CHANNELS) -
                             opus_frame_samples_collected;
        int samples_to_copy = (samples_to_process < space_in_frame)
                                  ? samples_to_process
                                  : space_in_frame;

        // Copy samples to frame buffer
        memcpy(&opus_frame_buffer[opus_frame_samples_collected],
               &audio_buffer[sample_offset],
               (size_t)samples_to_copy * sizeof(float));

        opus_frame_samples_collected += samples_to_copy;
        sample_offset += samples_to_copy;
        samples_to_process -= samples_to_copy;

        // Do we have a complete frame?
        if (opus_frame_samples_collected >=
            (OPUS_FRAME_SAMPLES * AUDIO_CHANNELS)) {
          // Process through pipeline: AEC, filters, AGC, noise gate, Opus
          // encode
          uint8_t opus_packet[OPUS_MAX_PACKET_SIZE];

          uint64_t opus_encode_start_ns = time_get_ns();
          int opus_len = client_audio_pipeline_capture(
              connection->audio_pipeline, opus_frame_buffer,
              (OPUS_FRAME_SAMPLES * AUDIO_CHANNELS), opus_packet,
              OPUS_MAX_PACKET_SIZE);

          encode_count++;
          double opus_elapsed_ns =
              (double)time_elapsed_ns(opus_encode_start_ns, time_get_ns());
          if (encode_count % 50 == 0) {
            if (opus_elapsed_ns >= 0.0) {
              char _duration_str[TIME_DURATION_BUFFER_SIZE];
              time_pretty((uint64_t)(opus_elapsed_ns), -1, _duration_str,
                          sizeof(_duration_str));
              log_dev("Opus encode #%d: %d samples -> %d bytes in %s",
                      encode_count, (OPUS_FRAME_SAMPLES * AUDIO_CHANNELS),
                      opus_len, _duration_str);
            }
          }

          double encode_time_ns = 0; // Timing already logged

          total_encode_ns += encode_time_ns;
          if (encode_time_ns > max_encode_ns)
            max_encode_ns = encode_time_ns;

          if (opus_len > 0) {

            const size_t opus_frame_bytes =
                (size_t)(OPUS_FRAME_SAMPLES * AUDIO_CHANNELS) * sizeof(float);
            log_debug_every(
                LOG_RATE_VERY_FAST,
                "Pipeline encoded: %d samples -> %d bytes (compression: %.1fx)",
                (OPUS_FRAME_SAMPLES * AUDIO_CHANNELS), opus_len,
                (float)opus_frame_bytes / (float)opus_len);

            // Full batches are queued below before processing the next frame.
            if (batch_total_size + (size_t)opus_len <= sizeof(batch_buffer)) {
              // Mark batch start time on first frame
              if (batch_frame_count == 0) {
                batch_start_time_ns = time_get_ns();
                batch_has_data = true;
              }

              memcpy(batch_buffer + batch_total_size, opus_packet,
                     (size_t)opus_len);
              batch_frame_sizes[batch_frame_count] = (uint16_t)opus_len;
              batch_total_size += (size_t)opus_len;
              batch_frame_count++;

              if (GET_OPTION(audio_analysis_enabled)) {
                audio_analysis_track_sent_packet((size_t)opus_len);
              }
            }
          } else if (opus_len == 0) {
            // DTX frame (silence) - no data to send
            log_debug_every(LOG_RATE_VERY_FAST,
                            "Pipeline DTX frame (silence detected)");
          }

          // Reset frame buffer
          opus_frame_samples_collected = 0;
        }

        // Queue batch for async sending (non-blocking - sender thread handles
        // network I/O)
        if (batch_frame_count >= CAPTURE_BATCH_FRAMES ||
            (batch_frame_count > 0 &&
             time_get_ns() - batch_start_time_ns >= BATCH_TIMEOUT_NS)) {
          batch_send_count++;

          uint64_t audio_queue_packet_start_ns = time_get_ns();
          int queue_result =
              audio_queue_packet(connection, batch_buffer, batch_total_size,
                                 batch_frame_sizes, batch_frame_count);
          double queue_time_ns = (double)time_elapsed_ns(
              audio_queue_packet_start_ns, time_get_ns());

          total_queue_ns += queue_time_ns;
          if (queue_time_ns > max_queue_ns)
            max_queue_ns = queue_time_ns;

          if (queue_result < 0) {
            log_debug_every(LOG_RATE_VERY_FAST,
                            "Failed to queue audio batch (queue full)");
          } else {
            if (batch_send_count <= 10 || batch_send_count % 50 == 0) {
              char queue_duration_str[TIME_DURATION_BUFFER_SIZE];
              time_pretty((uint64_t)(queue_time_ns), -1, queue_duration_str,
                          sizeof(queue_duration_str));
              log_debug(
                  "CLIENT: Queued Opus batch #%d (%d frames, %zu bytes) in %s",
                  batch_send_count, batch_frame_count, batch_total_size,
                  queue_duration_str);
            }
            // Track audio frame for FPS reporting
            fps_frame_ns(&fps_tracker, time_get_ns(), "audio batch queued");
          }

          // Reset batch
          batch_frame_count = 0;
          batch_total_size = 0;
          batch_has_data = false;
        }
      }

      // Log overall loop iteration time periodically
      double loop_time_ns = (double)time_elapsed_ns(
          audio_capture_loop_iteration_start_ns, time_get_ns());
      total_loop_ns += loop_time_ns;
      if (loop_time_ns > max_loop_ns)
        max_loop_ns = loop_time_ns;

      // Comprehensive timing report every 100 iterations (~2 seconds)
      if (timing_loop_count % 100 == 0) {
        char avg_loop_str[TIME_DURATION_BUFFER_SIZE],
            max_loop_str[TIME_DURATION_BUFFER_SIZE];
        char avg_read_str[TIME_DURATION_BUFFER_SIZE],
            max_read_str[TIME_DURATION_BUFFER_SIZE];
        char avg_encode_str[TIME_DURATION_BUFFER_SIZE],
            max_encode_str[TIME_DURATION_BUFFER_SIZE];
        char avg_queue_str[TIME_DURATION_BUFFER_SIZE],
            max_queue_str[TIME_DURATION_BUFFER_SIZE];

        time_pretty((uint64_t)(total_loop_ns / timing_loop_count), -1,
                    avg_loop_str, sizeof(avg_loop_str));
        time_pretty((uint64_t)(max_loop_ns), -1, max_loop_str,
                    sizeof(max_loop_str));
        time_pretty((uint64_t)(total_read_ns / timing_loop_count), -1,
                    avg_read_str, sizeof(avg_read_str));
        time_pretty((uint64_t)(max_read_ns), -1, max_read_str,
                    sizeof(max_read_str));
        time_pretty((uint64_t)(total_encode_ns / timing_loop_count), -1,
                    avg_encode_str, sizeof(avg_encode_str));
        time_pretty((uint64_t)(max_encode_ns), -1, max_encode_str,
                    sizeof(max_encode_str));
        time_pretty((uint64_t)(total_queue_ns / timing_loop_count), -1,
                    avg_queue_str, sizeof(avg_queue_str));
        time_pretty((uint64_t)(max_queue_ns), -1, max_queue_str,
                    sizeof(max_queue_str));

        log_debug("CAPTURE TIMING #%lu: loop avg=%s max=%s, read avg=%s max=%s",
                  timing_loop_count, avg_loop_str, max_loop_str, avg_read_str,
                  max_read_str);
        log_debug("  encode avg=%s max=%s, queue avg=%s max=%s", avg_encode_str,
                  max_encode_str, avg_queue_str, max_queue_str);
      }

      // Check if we have a partial batch that's been waiting too long
      // (time-based flush) This prevents batches from sitting indefinitely when
      // audio capture is irregular
      if (batch_has_data && batch_frame_count > 0) {
        uint64_t now_ns = time_get_ns();
        uint64_t elapsed_ns = time_elapsed_ns(batch_start_time_ns, now_ns);

        if (elapsed_ns >= BATCH_TIMEOUT_NS) {
          timeout_flush_count++;

          long elapsed_ms = (long)time_ns_to_ms(elapsed_ns);
          log_debug_every(
              LOG_RATE_FAST,
              "Timeout flush #%d: %d frames (%zu bytes) after %ld ms",
              timeout_flush_count, batch_frame_count, batch_total_size,
              elapsed_ms);

          // Queue partial batch
          int queue_result =
              audio_queue_packet(connection, batch_buffer, batch_total_size,
                                 batch_frame_sizes, batch_frame_count);
          if (queue_result == 0) {
            // Track audio frame for FPS reporting
            fps_frame_ns(&fps_tracker, time_get_ns(),
                         "audio batch timeout flush");
          }

          // Reset batch
          batch_frame_count = 0;
          batch_total_size = 0;
          batch_has_data = false;
        }
      }

      // Yield to reduce CPU usage - audio arrives at ~20ms per Opus frame
      // (OPUS_FRAME_SAMPLES samples @ 48kHz) Without sleep, thread spins at
      // 90-100% CPU constantly checking for new samples Even 1ms sleep reduces
      // CPU usage from 90% to <10% with minimal latency impact
      platform_sleep_us(1 * US_PER_MS_INT); // 1ms
    } else {
      // Track loop time even when no samples processed
      double loop_time_ns = (double)time_elapsed_ns(
          audio_capture_loop_iteration_start_ns, time_get_ns());
      total_loop_ns += loop_time_ns;
      if (loop_time_ns > max_loop_ns)
        max_loop_ns = loop_time_ns;

      // Flush partial batch before sleeping on error path (prevent starvation)
      if (batch_has_data && batch_frame_count > 0) {
        uint64_t now_ns = time_get_ns();
        uint64_t elapsed_ns = time_elapsed_ns(batch_start_time_ns, now_ns);

        if (elapsed_ns >= BATCH_TIMEOUT_NS) {
          long elapsed_ms = (long)time_ns_to_ms(elapsed_ns);
          log_debug_every(
              LOG_RATE_FAST,
              "Error path timeout flush: %d frames (%zu bytes) after %ld ms",
              batch_frame_count, batch_total_size, elapsed_ms);
          (void)audio_queue_packet(connection, batch_buffer, batch_total_size,
                                   batch_frame_sizes, batch_frame_count);
          batch_frame_count = 0;
          batch_total_size = 0;
          batch_has_data = false;
        }
      }

      platform_sleep_us(
          5 * US_PER_MS_INT); // 5ms (error path - was 50ms, caused gaps!)
    }
  }

  log_debug("Audio capture thread stopped");
  atomic_store_bool(&connection->audio_capture_thread_exited, true);

  // Clean up thread-local error context before exit

  return NULL;
}

/* ============================================================================
 * Public Interface Functions
 * ============================================================================
 */

/**
 * Initialize audio subsystem
 *
 * Sets up PortAudio context, creates the audio pipeline, and starts
 * audio playback/capture if audio is enabled.
 *
 * @return 0 on success, negative on error
 *
 * @ingroup client_audio
 */
int audio_client_init() {
  if (!GET_OPTION(audio_enabled)) {
    return 0; // Audio disabled - not an error
  }

  // Use lifecycle to ensure only one thread initializes audio at a time
  // This prevents race conditions in worker thread creation
  if (!lifecycle_init_once(&g_audio_client_init_lc)) {
    // Another thread is already initializing, wait for it to complete
    while (!lifecycle_is_initialized(&g_audio_client_init_lc)) {
      platform_sleep_us(1000); // 1ms
    }
    return 0; // Already initialized by another thread
  }

  // Clean up previous audio context if it was already initialized
  // This prevents leaks and thread creation issues on reconnection
  if (g_audio_context.initialized) {
    log_debug("Cleaning up previous audio context before reinitializing");
    audio_destroy(&g_audio_context);
    // NOTE: Do NOT reset lifecycle - keep it INITIALIZED so only ONE global
    // audio context is ever created. Subsequent calls will return early.
  }

  // Initialize WAV dumper for received audio if debugging enabled
  if (wav_dump_enabled()) {
    char tmp[PLATFORM_MAX_PATH_LENGTH];
    if (audio_dump_directory(tmp, sizeof(tmp))) {
      char path[PLATFORM_MAX_PATH_LENGTH];
      safe_snprintf(path, sizeof(path), "%s/audio_playback_received.wav", tmp);
      g_wav_playback_received =
          wav_writer_open(path, AUDIO_SAMPLE_RATE, AUDIO_CHANNELS);
      if (g_wav_playback_received) {
        log_debug("Audio debugging enabled: dumping received audio to %s",
                  path);
      }
    }
  }

  // Initialize PortAudio context using library function
  log_debug("About to call audio_init()...");
  if (audio_init(&g_audio_context) != ASCIICHAT_OK) {
    log_error("Failed to initialize audio system");
    // Clean up WAV writer if it was opened
    if (g_wav_playback_received) {
      wav_writer_close(g_wav_playback_received);
      g_wav_playback_received = NULL;
    }
    lifecycle_init_abort(&g_audio_client_init_lc);
    return -1;
  }
  log_debug("audio_init() completed successfully");

  // Initialize WAV dumpers only once (file handles persist)
  if (wav_dump_enabled()) {
    char tmp[PLATFORM_MAX_PATH_LENGTH];
    if (audio_dump_directory(tmp, sizeof(tmp))) {
      char path[PLATFORM_MAX_PATH_LENGTH];
      safe_snprintf(path, sizeof(path), "%s/audio_capture_raw.wav", tmp);
      g_wav_capture_raw =
          wav_writer_open(path, AUDIO_SAMPLE_RATE, AUDIO_CHANNELS);
      safe_snprintf(path, sizeof(path), "%s/audio_capture_processed.wav", tmp);
      g_wav_capture_processed =
          wav_writer_open(path, AUDIO_SAMPLE_RATE, AUDIO_CHANNELS);
      log_debug("Audio debugging enabled: dumping to %s/audio_capture_*.wav",
                tmp);
    }
  }

  lifecycle_init_commit(&g_audio_client_init_lc);

  return 0;
}

asciichat_error_t audio_connection_init(client_connection_t *connection) {
  if (!connection->audio_context || !connection->audio_context->initialized)
    return ASCIICHAT_OK;
  // Create unified audio pipeline (handles AEC, AGC, noise suppression, Opus)
  bool has_media_audio = media_source_has_audio(
      session_capture_get_media_source(connection->capture_context));
  client_audio_pipeline_config_t pipeline_config =
      client_audio_pipeline_config_for_source(has_media_audio);

  // Enable echo cancellation, AGC, and essential processing for clear audio
  // Noise suppression and VAD can destroy music quality, so keep them disabled
  pipeline_config.flags.echo_cancel = true;   // ENABLE: removes echo
  pipeline_config.flags.jitter_buffer = true; // ENABLE: needed for AEC sync
  pipeline_config.flags.noise_suppress =
      false; // DISABLED: destroys music quality
  pipeline_config.flags.agc =
      true; // ENABLE: boost quiet microphones (35 dB gain)
  pipeline_config.flags.vad = false; // DISABLED: destroys music quality
  pipeline_config.flags.compressor =
      true; // ENABLE: prevent clipping from AGC boost
  pipeline_config.flags.noise_gate =
      false; // DISABLED: would cut quiet music passages
  pipeline_config.flags.highpass =
      true; // ENABLE: remove rumble and low-frequency feedback
  pipeline_config.flags.lowpass =
      false; // DISABLED: preserve high-frequency content

  // Applied before streams start; actual underflows increase this bounded
  // target.
  audio_ring_buffer_set_jitter_target(
      connection->audio_context->playback_buffer,
      (uint32_t)pipeline_config.jitter_margin_ms * 48 * AUDIO_CHANNELS);

  log_debug("About to create audio pipeline...");
  connection->audio_pipeline = client_audio_pipeline_create(&pipeline_config);
  log_debug("client_audio_pipeline_create() returned");
  if (!connection->audio_pipeline) {
    return SET_ERRNO(ERROR_AUDIO, "Failed to create connection audio pipeline");
  }

  log_debug("Audio pipeline created: %d Hz sample rate, %d bps bitrate",
            pipeline_config.sample_rate, pipeline_config.opus_bitrate);

  // Associate pipeline with audio context for echo cancellation
  // The audio output callback will feed playback samples directly to AEC3 from
  // the speaker output, ensuring proper timing synchronization (not from the
  // decode path 50-100ms earlier)
  audio_set_pipeline(connection->audio_context,
                     (void *)connection->audio_pipeline);

  // Audio streams start from protocol_start_connection() after the network
  // connection succeeds, so local media playback does not advance while
  // dialing.

  return 0;
}

/**
 * Start audio capture thread
 *
 * Creates and starts the audio capture thread. Also sends stream
 * start notification to server.
 *
 * @return 0 on success, negative on error
 *
 * @ingroup client_audio
 */
int audio_start_thread(client_connection_t *connection) {
  if (!connection->audio_context)
    return 0;
  log_debug("audio_enabled=%d", GET_OPTION(audio_enabled));

  if (!GET_OPTION(audio_enabled)) {
    log_debug("Audio is disabled, skipping audio capture thread creation");
    return 0; // Audio disabled - not an error
  }

  // Check if thread is already running (not just created flag)
  if (connection->audio_capture_thread_created &&
      !atomic_load_bool(&connection->audio_capture_thread_exited)) {
    log_warn("Audio capture thread already running");
    return 0;
  }

  // Note: STREAM_START for audio was already sent by
  // protocol_start_connection() No need to send it again here - the protocol
  // layer handles sending combined stream types

  // Start audio capture thread
  atomic_store_bool(&connection->audio_capture_thread_exited, false);
  if (thread_pool_spawn(connection->client_worker_pool,
                        audio_capture_thread_func, connection, 4,
                        "audio_capture") != ASCIICHAT_OK) {
    log_error("Failed to spawn audio capture thread in worker pool");
    LOG_ERRNO_IF_SET("Audio capture thread creation failed");
    return -1;
  }

  connection->audio_capture_thread_created = true;

  return 0;
}

/**
 * Stop audio capture thread
 *
 * Gracefully stops the audio capture thread and cleans up resources.
 * Safe to call multiple times.
 *
 * @ingroup client_audio
 */
void audio_stop_thread(client_connection_t *connection) {
  if (!connection || !connection->audio_context)
    return;
  // If audio was never initialized (e.g., in snapshot mode), nothing to stop
  if (!connection->audio_context->initialized) {
    log_debug("[AUDIO_STOP] Audio never initialized, nothing to stop");
    return;
  }

  // Signal audio worker thread to exit first (stop processing)
  log_debug("[AUDIO_STOP] Signaling audio worker thread to stop");
  atomic_store_bool(&connection->audio_context->worker_should_stop, true);
  // Wake up the worker thread if it's waiting on condition variable
  mutex_lock(&connection->audio_context->audio_processing_wait_guard);
  cond_signal(&connection->audio_context->audio_processing_wakeup);
  mutex_unlock(&connection->audio_context->audio_processing_wait_guard);
  log_debug("[AUDIO_STOP] Worker thread stop signal sent");

  // Signal audio sender thread to exit first.
  // This must happen before thread_pool_stop_all() is called, otherwise the
  // sender thread will be stuck in cond_wait() and thread_pool_stop_all() will
  // hang forever. The sender thread uses a condition variable to wait for
  // packets - we must wake it up. NOTE: Only do this if audio_sender_init() was
  // actually called
  if (lifecycle_is_initialized(&connection->audio_send_queue_lc)) {
    log_debug("[AUDIO_STOP] Signaling audio sender thread to exit");
    atomic_store_bool(&connection->audio_sender_should_exit, true);
    mutex_lock(&connection->audio_send_queue_mutex);
    cond_signal(&connection->audio_send_queue_cond);
    mutex_unlock(&connection->audio_send_queue_mutex);
    log_debug("[AUDIO_STOP] Signal sent to sender thread");

    // Wait for audio sender thread to exit gracefully
    // This must complete before thread_pool_stop_all() to prevent deadlock
    // CRITICAL: Longer timeout to ensure thread completes any in-flight send
    // operations Network operations can block for 10-50ms, so we need to wait
    // longer
    int wait_count = 0;
    log_debug("[AUDIO_STOP] Waiting for sender thread to exit, max 500ms");
    while (wait_count < 50 &&
           !atomic_load_bool(&connection->audio_sender_exited)) {
      platform_sleep_us(10 * US_PER_MS_INT); // 10ms * 50 = 500ms max wait
      wait_count++;
    }

    if (!atomic_load_bool(&connection->audio_sender_exited)) {
      log_warn("[AUDIO_STOP] Audio sender thread not responding after 500ms - "
               "will be joined by thread pool");
    } else {
      log_debug("[AUDIO_STOP] Sender thread exited successfully");
    }
  } else {
    log_debug("[AUDIO_STOP] Audio sender was never initialized (connection "
              "failed), skipping sender shutdown");
  }

  log_debug("[AUDIO_STOP] Checking if capture thread was created: "
            "g_audio_capture_thread_created=%d",
            connection->audio_capture_thread_created);
  if (!THREAD_IS_CREATED(connection->audio_capture_thread_created)) {
    log_debug("[AUDIO_STOP] Capture thread was not created, committing "
              "lifecycle and returning");
    log_debug("[AUDIO_STOP] Lifecycle committed, returning");
    return;
  }
  log_debug("[AUDIO_STOP] Capture thread was created, waiting for it to exit");

  // Note: We don't call signal_exit() here because that's for global shutdown
  // only The audio capture thread checks server_connection_is_active() to
  // detect connection loss

  // Wait for thread to exit gracefully
  // Threads check should_exit() every 1-5ms, so timeout can be much shorter
  // than 500ms
  int wait_count2 = 0;
  log_debug("[AUDIO_STOP] Waiting for capture thread to exit, max 50ms");
  while (wait_count2 < 5 &&
         !atomic_load_bool(&connection->audio_capture_thread_exited)) {
    platform_sleep_us(
        10 *
        US_PER_MS_INT); // 10ms * 5 = 50ms max wait (threads respond in ~1-5ms)
    wait_count2++;
  }

  if (!atomic_load_bool(&connection->audio_capture_thread_exited)) {
    log_warn("[AUDIO_STOP] Audio capture thread not responding - will be "
             "joined by thread pool");
  } else {
    log_debug("[AUDIO_STOP] Capture thread exited successfully");
  }

  // Thread will be joined by thread_pool_stop_all() in client_connection_stop()
  connection->audio_capture_thread_created = false;

  log_debug("Audio capture thread stopped");
}

/**
 * Check if audio capture thread has exited
 *
 * @return true if thread has exited, false otherwise
 *
 * @ingroup client_audio
 */
bool audio_thread_exited(client_connection_t *connection) {
  return atomic_load_bool(&connection->audio_capture_thread_exited);
}

/**
 * Cleanup audio subsystem
 *
 * Stops audio threads and cleans up PortAudio resources.
 * Called during client shutdown.
 *
 * @ingroup client_audio
 */
void audio_cleanup() {
  if (!GET_OPTION(audio_enabled)) {
    return;
  }

  // Connection workers have joined before application audio cleanup.

  // Stop audio stream before destroying pipeline to prevent race condition.
  // PortAudio may invoke the callback one more time after we request stop.
  // We need to clear the pipeline pointer first so the callback can't access
  // freed memory.
  if (g_audio_context.initialized) {
    audio_stop_duplex(&g_audio_context);
  }

  // Clear the pipeline pointer from audio context BEFORE destroying pipeline
  // This prevents any lingering PortAudio callbacks from trying to access freed
  // memory
  audio_set_pipeline(&g_audio_context, NULL);
  audio_terminate_portaudio_final();

  // Sleep to allow CoreAudio threads to finish executing callbacks.
  // On macOS, CoreAudio's internal threads may continue running after
  // Pa_StopStream() returns. The duplex_callback may still be in-flight on
  // other threads. Even after we set the pipeline pointer to NULL, a CoreAudio
  // thread may have already cached the pointer before the assignment. This
  // sleep ensures all in-flight callbacks have fully completed before we
  // destroy the pipeline. WORKAROUND: Skip sleep during shutdown (process is
  // exiting anyway) 500ms is sufficient on macOS for CoreAudio's internal
  // thread pool to completely wind down. platform_sleep_us(500 *
  // US_PER_MS_INT); // 500ms - macOS CoreAudio needs time to shut down all
  // threads

  // Close WAV dumpers
  if (g_wav_capture_raw) {
    wav_writer_close(g_wav_capture_raw);
    g_wav_capture_raw = NULL;
    log_debug("Closed audio capture raw dump");
  }
  if (g_wav_capture_processed) {
    wav_writer_close(g_wav_capture_processed);
    g_wav_capture_processed = NULL;
    log_debug("Closed audio capture processed dump");
  }
  if (g_wav_playback_received) {
    wav_writer_close(g_wav_playback_received);
    g_wav_playback_received = NULL;
    log_debug("Closed audio playback received dump");
  }

  // Finally destroy the audio context
  if (g_audio_context.initialized) {
    audio_destroy(&g_audio_context);
  }
}

/**
 * @brief Get the audio pipeline (for advanced usage)
 * @return Pointer to the audio pipeline, or NULL if not initialized
 *
 * @ingroup client_audio
 */
client_audio_pipeline_t *audio_get_pipeline(client_connection_t *connection) {
  return connection ? connection->audio_pipeline : NULL;
}

/**
 * @brief Decode Opus packet using the audio pipeline
 * @param opus_data Opus packet data
 * @param opus_len Opus packet length
 * @param output Output buffer for decoded samples
 * @param max_samples Maximum samples output buffer can hold
 * @return Number of decoded samples, or negative on error
 *
 * @ingroup client_audio
 */
int audio_decode_opus(client_connection_t *connection, const uint8_t *opus_data,
                      size_t opus_len, float *output, int max_samples) {
  if (!connection->audio_pipeline || !output || max_samples <= 0) {
    return -1;
  }

  return client_audio_pipeline_playback(connection->audio_pipeline, opus_data,
                                        (int)opus_len, output, max_samples);
}

/**
 * @brief Get the global audio context for use by other subsystems
 * @return Pointer to the audio context, or NULL if not initialized
 *
 * @ingroup client_audio
 */
audio_context_t *audio_get_context(void) { return &g_audio_context; }

/** @} */
