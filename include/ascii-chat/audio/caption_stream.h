/**
 * @file
 * @ingroup module_audio
 * @brief Rolling 16 kHz speech recognition, owned by a caption worker.
 */
#pragma once

#include <ascii-chat/api.h>

#include "caption_agreement.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CAPTION_SAMPLE_RATE 16000
#define CAPTION_FRAME_SAMPLES (CAPTION_SAMPLE_RATE / 50)
#define CAPTION_WINDOW_SAMPLES (6 * CAPTION_SAMPLE_RATE)

/** Decode contiguous mono PCM into chronological units on the source clock. */
typedef int (*caption_decode_fn)(void *context, const float *samples,
                                 size_t count, uint64_t start_ms,
                                 bool first_pass,
                                 caption_unit_t units[CAPTION_MAX_UNITS]);
/** Receive new stable units. The input expires when the callback returns. */
typedef void (*caption_publish_fn)(void *context, const caption_unit_t *units,
                                   size_t count);

/** Allocate on the owning worker's heap and initialize with
 * caption_stream_reset. */
typedef struct {
  float ring[CAPTION_WINDOW_SAMPLES];
  float input[CAPTION_WINDOW_SAMPLES];
  caption_unit_t units[CAPTION_MAX_UNITS];
  caption_agreement_t agreement;
  uint64_t origin_ms;
  uint64_t samples_seen;
  uint64_t utterance_start;
  uint64_t preceding_end;
  uint64_t last_speech;
  uint64_t next_decode;
  bool speaking;
  bool utterance_decoded;
} caption_stream_t;

/** Discard pending work and start a new source timeline. */
ASCIICHAT_API void caption_stream_reset(caption_stream_t *stream,
                                        uint64_t start_ms);

/**
 * Accept exactly 20 ms of 16 kHz float mono PCM on the worker thread.
 * Set catch_up when newer audio is already queued to defer interim decodes.
 */
ASCIICHAT_API void
caption_stream_feed(caption_stream_t *stream,
                    const float samples[CAPTION_FRAME_SAMPLES], bool catch_up,
                    caption_decode_fn decode, caption_publish_fn publish,
                    void *context);

/** Finish the pending phrase on EOF. Repeated calls are safe. */
ASCIICHAT_API void caption_stream_finish(caption_stream_t *stream,
                                         caption_decode_fn decode,
                                         caption_publish_fn publish,
                                         void *context);

#ifdef __cplusplus
}
#endif
