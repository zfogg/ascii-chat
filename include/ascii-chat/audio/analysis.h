/**
 * @weakgroup audio
 * @{
 */

/**
 * @file
 * @ingroup audio
 * @brief Audio Analysis and Debugging Interface
 *
 * Provides audio quality analysis for troubleshooting audio issues.
 * Tracks sent and received audio characteristics for debugging.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date 2025
 */

#pragma once

#include <ascii-chat/api.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Measurements used to diagnose sent or received audio quality.
 *
 * The counters cover samples, clipping, silence, peak/RMS level, DC offset,
 * packet delivery, jitter and gaps, and short tonal artifacts. The analysis
 * module updates these values while audio is flowing; callers read them as a
 * diagnostic snapshot rather than as codec state.
 */
typedef struct {
  uint64_t total_samples;     // Total samples processed
  float peak_level;           // Maximum sample value
  float rms_level;            // RMS (root mean square) level
  uint64_t clipping_count;    // Samples > 1.0 (clipping)
  uint64_t silent_samples;    // Samples < 0.001 (silence threshold)
  float dc_offset;            // DC bias in signal
  uint32_t packets_count;     // Number of packets
  uint32_t packets_dropped;   // Dropped packets
  int64_t timestamp_start_ns; // Start timestamp (nanoseconds)
  int64_t timestamp_end_ns;   // End timestamp (nanoseconds)
  // Quality indicators for "scratchy/distorted" detection
  uint64_t jitter_count;          // Rapid amplitude changes (jitter events)
  uint64_t discontinuity_count;   // Packet arrival gaps (sparse delivery)
  uint64_t avg_packet_spacing_ns; // Average time between packets (nanoseconds)
  uint64_t max_gap_ns; // Largest gap between consecutive packets (nanoseconds)
  // Beep/tone artifact detection
  uint64_t beep_events;   // Short tonal bursts (codec artifacts, system beeps)
  uint64_t tonal_samples; // Samples in tonal/beep-like patterns
  /**
   */
} audio_analysis_stats_t;

/**
 * @brief Measurements used to diagnose sent or received audio quality
 * @brief Initialize audio analysis
 * @return 0 on success, negative on error
 */
ASCIICHAT_API int audio_analysis_init(void);

/**
 * @brief Track sent audio sample
 * @param sample Audio sample value
 */
ASCIICHAT_API void audio_analysis_track_sent_sample(float sample);

/**
 * @brief Track sent packet
 * @param size Packet size in bytes
 */
ASCIICHAT_API void audio_analysis_track_sent_packet(size_t size);

/**
 * @brief Track received audio sample
 * @param sample Audio sample value
 */
ASCIICHAT_API void audio_analysis_track_received_sample(float sample);

/**
 * @brief Track received packet
 * @param size Packet size in bytes
 */
ASCIICHAT_API void audio_analysis_track_received_packet(size_t size);

/**
 * @brief Get sent audio statistics
 * @return Pointer to analysis stats (do not free)
 */
const audio_analysis_stats_t *audio_analysis_get_sent_stats(void);

/**
 * @brief Get received audio statistics
 * @return Pointer to analysis stats (do not free)
 */
const audio_analysis_stats_t *audio_analysis_get_received_stats(void);

/**
 * @brief Print audio analysis report
 */
ASCIICHAT_API void audio_analysis_print_report(void);

/**
 * @brief Set AEC3 echo cancellation metrics
 * @param echo_return_loss Echo return loss (dB) - how much echo is attenuated
 * @param echo_return_loss_enhancement Additional echo suppression (dB)
 * @param delay_ns Estimated echo delay in nanoseconds
 */
void audio_analysis_set_aec3_metrics(double echo_return_loss,
                                     double echo_return_loss_enhancement,
                                     uint64_t delay_ns);

/**
 * @brief Cleanup audio analysis
 */
ASCIICHAT_API void audio_analysis_destroy(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

/** @} */
