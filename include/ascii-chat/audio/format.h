/**
 * @weakgroup audio
 * @{
 */

/**
 * @file
 * @ingroup audio
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/audio/limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Internal PCM is interleaved stereo. PCM sample counts include both channels.
 */
#ifdef __cplusplus
extern "C" {
#endif

/** Route a zero-based mono input or adjacent stereo pair to internal PCM.
 * A negative first_channel downmixes all input channels to centered mono.
 * Input and output must not overlap. No allocation or locking is performed.
 */
asciichat_error_t audio_route_capture(const float *input, size_t frames,
                                      unsigned channels, int first_channel,
                                      unsigned selected_channels,
                                      float *output);
/** Convert interleaved mono/stereo PCM. In-place conversion is supported in
 * both directions. */
ASCIICHAT_API asciichat_error_t audio_convert_channels(const float *input, size_t frames,
                                         unsigned input_channels, float *output,
                                         unsigned output_channels);

/**
 * @brief When code needs to work with audio resampler, it keeps `phase`,
 * `has_previous` here instead of scattering it across globals. Initialization
 * establishes the handles and sizes; teardown must release any allocation,
 * lock, thread, or callback context recorded in those fields.
 */
typedef struct {
  double phase;
  float previous[AUDIO_CHANNELS];
  bool has_previous;
} audio_resampler_t;

/** Stateful interleaved resampling; capacities and return value are frames.
 * Invalid arguments return zero and set ERROR_INVALID_PARAM.
 * On insufficient capacity the state and output are left unchanged.
 */
size_t audio_resample_stereo(audio_resampler_t *state, const float *input,
                             size_t frames, double input_rate, float *output,
                             size_t capacity, double output_rate);

#ifdef __cplusplus
}
#endif

/** @} */
