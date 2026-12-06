/**
 * @file
 * @ingroup audio
 */

/**
 * @weakgroup audio
 * @{
 */

#include <ascii-chat/audio/mixer.h>
#include <ascii-chat/audio/processor.h>
#include <ascii-chat/common.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/time.h>
#include <math.h>
#include <rnnoise.h>
#include <string.h>

/**
 * @brief For audio processor, this is the live record that ties `config`,
 * `spectral_left`, `spectral_right`, `compressor` together. The owning code
 * creates it, updates it while work is active, and releases its handles and
 * pointed-to storage before freeing the record.
 */
struct audio_processor {
  audio_processor_config_t config;
  spectral_processor_t *spectral_left;
  spectral_processor_t *spectral_right;
  compressor_t compressor;
  noise_gate_t gate;
  highpass_filter_t highpass;
  lowpass_filter_t lowpass;
  highpass_filter_t highpass_right;
  lowpass_filter_t lowpass_right;
  double energy;
  size_t level_samples;
  float gain, target_gain, max_gain, gain_attack, gain_release;
  DenoiseState *rnnoise;
  float rnnoise_input[480];
  float rnnoise_left[480];
  float rnnoise_right[480];
  float rnnoise_pending[960];
  size_t rnnoise_fill;
  size_t rnnoise_pending_pos;
  size_t rnnoise_pending_count;
};

audio_processor_config_t audio_processor_default_config(int sample_rate) {
  return (audio_processor_config_t){
      .sample_rate = sample_rate,
      .flags = {.agc = true, .compressor = true, .highpass = true},
      .spectral_enabled = true,
      .rnnoise_enabled = true,
      .spectral = spectral_default_config(sample_rate),
      .agc_level = 16000,
      .agc_max_gain = 35,
      .highpass_hz = 150,
      .lowpass_hz = 8000,
      .comp_threshold_db = -12,
      .comp_ratio = 3,
      .comp_makeup_db = 6,
      .comp_attack_ns = 5 * NS_PER_MS_INT,
      .comp_release_ns = 150 * NS_PER_MS_INT,
      .gate_threshold = 0.08f,
      .gate_hysteresis = 0.3f,
      .gate_attack_ns = 500 * NS_PER_US_INT,
      .gate_release_ns = 30 * NS_PER_MS_INT,
  };
}

asciichat_error_t audio_processor_reset(audio_processor_t *p) {
  if (!p)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing audio processor");
  if (p->rnnoise) {
    rnnoise_destroy(p->rnnoise);
    p->rnnoise = rnnoise_create(NULL);
    if (!p->rnnoise)
      return SET_ERRNO(ERROR_AUDIO, "Failed to reset embedded RNNoise model");
  }
  p->rnnoise_fill = 0;
  p->rnnoise_pending_pos = 0;
  p->rnnoise_pending_count = 0;
  spectral_reset(p->spectral_left);
  spectral_reset(p->spectral_right);
  const audio_processor_config_t *c = &p->config;
  compressor_init(&p->compressor, (float)c->sample_rate);
  compressor_set_params(&p->compressor, c->comp_threshold_db, c->comp_ratio,
                        c->comp_attack_ns, c->comp_release_ns,
                        c->comp_makeup_db);
  noise_gate_init(&p->gate, (float)c->sample_rate);
  noise_gate_set_params(&p->gate, c->gate_threshold, c->gate_attack_ns,
                        c->gate_release_ns, c->gate_hysteresis);
  highpass_filter_init(&p->highpass, c->highpass_hz, (float)c->sample_rate);
  lowpass_filter_init(&p->lowpass, c->lowpass_hz, (float)c->sample_rate);
  highpass_filter_init(&p->highpass_right, c->highpass_hz,
                       (float)c->sample_rate);
  lowpass_filter_init(&p->lowpass_right, c->lowpass_hz, (float)c->sample_rate);
  p->energy = 0;
  p->level_samples = 0;
  p->gain = p->target_gain = 1;
  return ASCIICHAT_OK;
}

asciichat_error_t audio_processor_create(const audio_processor_config_t *c,
                                         audio_processor_t **out) {
  if (!out)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing audio processor output");
  *out = NULL;
  if (!c || c->channels < 0 || c->channels > 2 || c->sample_rate < 16000 ||
      c->sample_rate > 192000 || c->spectral.sample_rate != c->sample_rate ||
      c->agc_level < 1 || c->agc_level > 32767 || c->agc_max_gain < 0 ||
      c->agc_max_gain > 36 || !isfinite(c->highpass_hz) ||
      c->highpass_hz <= 0 || c->highpass_hz >= c->sample_rate / 2.0f ||
      !isfinite(c->lowpass_hz) || c->lowpass_hz <= 0 ||
      c->lowpass_hz > c->sample_rate / 2.0f || !isfinite(c->comp_ratio) ||
      c->comp_ratio < 1 || c->comp_ratio > 20 ||
      !isfinite(c->comp_threshold_db) || !isfinite(c->comp_makeup_db) ||
      !isfinite(c->gate_threshold) || c->gate_threshold < 0 ||
      c->gate_threshold > 1 || !isfinite(c->gate_hysteresis) ||
      c->gate_hysteresis < 0 || c->gate_hysteresis > 1)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid audio processor configuration");
  audio_processor_t *p = SAFE_CALLOC(1, sizeof(*p), audio_processor_t *);
  p->config = *c;
  if (p->config.channels == 0)
    p->config.channels = 1;
  if (p->config.channels == 2) {
    if (c->spectral_enabled &&
        (c->spectral.auto_gain || c->spectral.compressor ||
         c->spectral.noise_gate))
      log_warn_once("Stereo capture uses linked broadband dynamics; spectral "
                    "AGC, multiband compression and spectral "
                    "gating options are unavailable");
    // Stereo dynamics share one detector after the independent channel filters.
    p->config.spectral.auto_gain = false;
    p->config.spectral.compressor = false;
    p->config.spectral.noise_gate = false;
  }
  p->max_gain = powf(10, c->agc_max_gain / 20.0f);
  p->gain_attack = 1 - powf(0.75f, 100.0f / c->sample_rate);
  p->gain_release = 1 - powf(0.95f, 100.0f / c->sample_rate);
  if (c->spectral_enabled) {
    asciichat_error_t result =
        spectral_create(&p->config.spectral, &p->spectral_left);
    if (result != ASCIICHAT_OK) {
      SAFE_FREE(p);
      return result;
    }
    if (p->config.channels == 2) {
      result = spectral_create(&p->config.spectral, &p->spectral_right);
      if (result != ASCIICHAT_OK) {
        spectral_destroy(p->spectral_left);
        SAFE_FREE(p);
        return result;
      }
    }
  }
  if (audio_processor_reset(p) != ASCIICHAT_OK) {
    SAFE_FREE(p);
    return SET_ERRNO(ERROR_AUDIO, "Failed to initialize audio processor state");
  }
  if (p->config.rnnoise_enabled && p->config.sample_rate == 48000) {
    p->rnnoise = rnnoise_create(NULL);
    if (!p->rnnoise) {
      spectral_destroy(p->spectral_left);
      spectral_destroy(p->spectral_right);
      SAFE_FREE(p);
      return SET_ERRNO(ERROR_AUDIO,
                       "Failed to initialize embedded RNNoise model");
    }
  }
  *out = p;
  return ASCIICHAT_OK;
}

void audio_processor_set_flags(audio_processor_t *p,
                               audio_processor_flags_t flags) {
  if (p)
    p->config.flags = flags;
}

asciichat_error_t audio_processor_process(audio_processor_t *p,
                                          const float *input, float *output,
                                          size_t count) {
  if (!p || (!input && count) || (!output && count))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid audio processor buffers");
  if (!count)
    return ASCIICHAT_OK;
  if (p->config.channels == 2 && count % 2)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Incomplete stereo PCM frame");
  if (p->rnnoise) {
    for (size_t offset = 0; offset < count;
         offset += (size_t)p->config.channels) {
      float left = input[offset];
      float right = p->config.channels == 2 ? input[offset + 1] : 0.0f;
      if (p->rnnoise_pending_count) {
        output[offset] = p->rnnoise_pending[p->rnnoise_pending_pos++];
        if (p->config.channels == 2)
          output[offset + 1] = p->rnnoise_pending[p->rnnoise_pending_pos++];
        p->rnnoise_pending_count--;
      } else {
        output[offset] = 0.0f;
        if (p->config.channels == 2)
          output[offset + 1] = 0.0f;
      }
      p->rnnoise_input[p->rnnoise_fill] =
          (p->config.channels == 2 ? 0.5f * (left + right) : left) * 32768.0f;
      p->rnnoise_left[p->rnnoise_fill] = left;
      p->rnnoise_right[p->rnnoise_fill] = right;
      if (++p->rnnoise_fill == 480) {
        float denoised[480];
        rnnoise_process_frame(p->rnnoise, denoised, p->rnnoise_input);
        if (p->config.channels == 2) {
          double input_energy = 0.0, output_energy = 0.0;
          for (size_t i = 0; i < 480; ++i) {
            input_energy += (double)p->rnnoise_input[i] * p->rnnoise_input[i];
            output_energy += (double)denoised[i] * denoised[i];
          }
          float gain = input_energy > 1e-6
                           ? (float)sqrt(output_energy / input_energy)
                           : 1.0f;
          gain = fminf(1.0f, fmaxf(0.0f, gain));
          for (size_t i = 0; i < 480; ++i) {
            p->rnnoise_pending[i * 2] = p->rnnoise_left[i] * gain;
            p->rnnoise_pending[i * 2 + 1] = p->rnnoise_right[i] * gain;
          }
          p->rnnoise_pending_count = 480;
        } else {
          for (size_t i = 0; i < 480; ++i)
            p->rnnoise_pending[i] = denoised[i] / 32768.0f;
          p->rnnoise_pending_count = 480;
        }
        p->rnnoise_pending_pos = 0;
        p->rnnoise_fill = 0;
      }
    }
    input = output;
  }
  if (p->config.channels == 2) {
    const audio_processor_config_t *c = &p->config;
    for (size_t base = 0; base < count;) {
      size_t frames = (count - base) / 2;
      if (frames > 480)
        frames = 480;
      float left[480], right[480];
      for (size_t i = 0; i < frames; i++) {
        left[i] = input[base + i * 2];
        right[i] = input[base + i * 2 + 1];
      }
      if (p->spectral_left) {
        asciichat_error_t result =
            spectral_process(p->spectral_left, left, left, frames);
        if (result == ASCIICHAT_OK)
          result = spectral_process(p->spectral_right, right, right, frames);
        if (result != ASCIICHAT_OK)
          return result;
      }
      for (size_t i = 0; i < frames; i++) {
        float l = isfinite(left[i]) ? left[i] : 0;
        float r = isfinite(right[i]) ? right[i] : 0;
        if (c->flags.highpass) {
          l = highpass_filter_process_sample(&p->highpass, l);
          r = highpass_filter_process_sample(&p->highpass_right, r);
        }
        if (c->flags.lowpass) {
          l = lowpass_filter_process_sample(&p->lowpass, l);
          r = lowpass_filter_process_sample(&p->lowpass_right, r);
        }
        float gain = 1;
        float peak = fmaxf(fabsf(l), fabsf(r));
        if (c->flags.agc) {
          p->energy += ((double)l * l + (double)r * r) * 0.5;
          if (++p->level_samples == (size_t)c->sample_rate / 100) {
            float rms = (float)sqrt(p->energy / p->level_samples);
            float target = fminf(0.5f, fmaxf(0.05f, c->agc_level / 32768.0f));
            p->target_gain =
                rms > 1e-5f ? fminf(p->max_gain, fmaxf(1, target / rms)) : 1;
            p->energy = 0;
            p->level_samples = 0;
          }
          float coefficient =
              p->target_gain < p->gain ? p->gain_attack : p->gain_release;
          p->gain += coefficient * (p->target_gain - p->gain);
          gain *= p->gain;
        }
        if (c->flags.noise_gate)
          gain *= noise_gate_process_sample(&p->gate, 1, peak * gain);
        if (c->flags.compressor)
          gain *= compressor_process_sample(&p->compressor, peak * gain);
        if (peak > 0)
          gain = fminf(gain, 1.0f / peak);
        output[base + i * 2] = l * gain;
        output[base + i * 2 + 1] = r * gain;
      }
      base += frames * 2;
    }
    return ASCIICHAT_OK;
  }
  if (p->spectral_left) {
    asciichat_error_t result =
        spectral_process(p->spectral_left, input, output, count);
    if (result != ASCIICHAT_OK)
      return result;
  } else if (input != output) {
    memcpy(output, input, count * sizeof(float));
  }
  const audio_processor_config_t *c = &p->config;
  // Accumulate levels on the sample clock, independent of host callback sizes.
  const size_t level_frame = (size_t)c->sample_rate / 100;
  for (size_t i = 0; i < count; ++i) {
    float sample = isfinite(output[i]) ? output[i] : 0;
    if (c->flags.agc && !(p->spectral_left && c->spectral.auto_gain)) {
      p->energy += (double)sample * sample;
      if (++p->level_samples == level_frame) {
        float rms = (float)sqrt(p->energy / level_frame);
        float target = fminf(0.5f, fmaxf(0.05f, c->agc_level / 32768.0f));
        p->target_gain =
            rms > 1e-5f ? fminf(p->max_gain, fmaxf(1, target / rms)) : 1;
        p->energy = 0;
        p->level_samples = 0;
      }
      float coefficient =
          p->target_gain < p->gain ? p->gain_attack : p->gain_release;
      p->gain += coefficient * (p->target_gain - p->gain);
      sample *= p->gain;
    }
    if (c->flags.highpass)
      sample = highpass_filter_process_sample(&p->highpass, sample);
    if (c->flags.lowpass)
      sample = lowpass_filter_process_sample(&p->lowpass, sample);
    if (c->flags.noise_gate)
      sample = noise_gate_process_sample(&p->gate, sample, fabsf(sample));
    if (c->flags.compressor && !(p->spectral_left && c->spectral.compressor)) {
      sample *= compressor_process_sample(&p->compressor, sample);
      sample = soft_clip(sample, 0.7f, 3);
    }
    output[i] = sample;
  }
  return ASCIICHAT_OK;
}

void audio_processor_destroy(audio_processor_t *p) {
  if (!p)
    return;
  spectral_destroy(p->spectral_left);
  spectral_destroy(p->spectral_right);
  if (p->rnnoise)
    rnnoise_destroy(p->rnnoise);
  p->rnnoise = NULL;
  p->spectral_left = NULL;
  SAFE_FREE(p);
}

/** @} */
