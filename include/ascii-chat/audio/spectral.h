/**
 * @weakgroup audio
 * @{
 */

/**
 * @file
 * @ingroup audio
 */

#pragma once

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define SPECTRAL_BAND_COUNT 4

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Mono streaming STFT processor. One owner thread per instance. */
typedef struct spectral_processor spectral_processor_t;
/**
 * @brief For spectral config, this is the live record that ties `sample_rate`,
 * `fft_size`, `noise_gate`, `compressor` together. The owning code creates it,
 * updates it while work is active, and releases its handles and pointed-to
 * storage before freeing the record.
 */
typedef struct {
  int sample_rate;
  int fft_size; /**< 512, 1024, or 2048; latency is exactly fft_size samples. */
  bool noise_gate;
  bool compressor;
  bool adaptive_eq;
  bool pitch_correct; /**< Optional monophonic correction to nearest
                         equal-tempered semitone. */
  bool auto_gain;
  float reduction_db;
  float crossovers[SPECTRAL_BAND_COUNT - 1];
  float thresholds_db[SPECTRAL_BAND_COUNT];
  float ratios[SPECTRAL_BAND_COUNT];
} spectral_config_t;

ASCIICHAT_API spectral_config_t spectral_default_config(int sample_rate);
ASCIICHAT_API asciichat_error_t spectral_create(const spectral_config_t *config,
                                  spectral_processor_t **out);
ASCIICHAT_API void spectral_destroy(spectral_processor_t *processor);
ASCIICHAT_API void spectral_reset(spectral_processor_t *processor);
/** Arbitrary block sizes and in-place operation; no allocation or locks. */
ASCIICHAT_API asciichat_error_t spectral_process(spectral_processor_t *processor,
                                   const float *input, float *output,
                                   size_t count);
/** Latest input spectrum, normalized to sinusoidal peak amplitude; owner thread
 * only. */
ASCIICHAT_API float spectral_pitch_hz(const spectral_processor_t *processor);
ASCIICHAT_API const float *spectral_spectrum(const spectral_processor_t *processor,
                               size_t *bins);

#ifdef __cplusplus
}
#endif

/** @} */
