/**
 * @file
 * @ingroup module_audio
 */
#include <ascii-chat/audio/captions/stream.h>

#include <string.h>

#define CAPTION_FIRST_DECODE_SAMPLES (CAPTION_SAMPLE_RATE * 800 / 1000)
#define CAPTION_STEP_SAMPLES (CAPTION_SAMPLE_RATE * 450 / 1000)
#define CAPTION_PAUSE_SAMPLES (CAPTION_SAMPLE_RATE * 400 / 1000)
#define CAPTION_PREROLL_SAMPLES (CAPTION_SAMPLE_RATE * 160 / 1000)
#define CAPTION_SPEECH_POWER 0.000025f

static uint64_t source_time_ms(const caption_stream_t *stream,
                               uint64_t sample) {
  return stream->origin_ms + sample / (CAPTION_SAMPLE_RATE / 1000);
}

static void caption_stream_decode(caption_stream_t *stream,
                                  caption_decode_fn decode,
                                  caption_publish_fn publish, void *context,
                                  bool final) {
  uint64_t start = stream->utterance_start;
  if (stream->samples_seen - start > CAPTION_WINDOW_SAMPLES)
    start = stream->samples_seen - CAPTION_WINDOW_SAMPLES;

  const size_t count = (size_t)(stream->samples_seen - start);
  const size_t offset = (size_t)(start % CAPTION_WINDOW_SAMPLES);
  const size_t until_wrap = CAPTION_WINDOW_SAMPLES - offset;
  const size_t first = count < until_wrap ? count : until_wrap;
  memcpy(stream->input, stream->ring + offset, first * sizeof(float));
  memcpy(stream->input + first, stream->ring, (count - first) * sizeof(float));

  int decoded =
      decode(context, stream->input, count, source_time_ms(stream, start),
             !stream->utterance_decoded, stream->units);
  if (decoded < 0 || decoded > CAPTION_MAX_UNITS)
    return;
  stream->utterance_decoded = true;
  caption_range_t committed = caption_agreement_update(
      &stream->agreement, stream->units, (size_t)decoded,
      source_time_ms(stream, stream->samples_seen), final);
  if (committed.count > 0)
    publish(context, stream->units + committed.first, committed.count);
}

void caption_stream_reset(caption_stream_t *stream, uint64_t start_ms) {
  stream->agreement = (caption_agreement_t){0};
  stream->origin_ms = start_ms;
  stream->samples_seen = 0;
  stream->utterance_start = 0;
  stream->preceding_end = 0;
  stream->last_speech = 0;
  stream->next_decode = 0;
  stream->speaking = false;
  stream->utterance_decoded = false;
}

void caption_stream_finish(caption_stream_t *stream, caption_decode_fn decode,
                           caption_publish_fn publish, void *context) {
  if (!stream->speaking)
    return;
  caption_stream_decode(stream, decode, publish, context, true);
  stream->preceding_end = stream->samples_seen;
  stream->speaking = false;
  stream->agreement.pending_count = 0;
}

void caption_stream_feed(caption_stream_t *stream,
                         const float samples[CAPTION_FRAME_SAMPLES],
                         bool catch_up, caption_decode_fn decode,
                         caption_publish_fn publish, void *context) {
  const uint64_t frame_start = stream->samples_seen;
  const size_t offset = (size_t)(frame_start % CAPTION_WINDOW_SAMPLES);
  memcpy(stream->ring + offset, samples, CAPTION_FRAME_SAMPLES * sizeof(float));
  stream->samples_seen += CAPTION_FRAME_SAMPLES;

  float power = 0.0f;
  for (size_t i = 0; i < CAPTION_FRAME_SAMPLES; ++i)
    power += samples[i] * samples[i];
  const size_t frame_samples = CAPTION_FRAME_SAMPLES;
  const bool voiced = power >= CAPTION_SPEECH_POWER * (float)frame_samples;

  if (voiced) {
    stream->last_speech = stream->samples_seen;
    if (!stream->speaking) {
      const uint64_t preroll = frame_start - stream->preceding_end;
      stream->utterance_start = frame_start - (preroll < CAPTION_PREROLL_SAMPLES
                                                   ? preroll
                                                   : CAPTION_PREROLL_SAMPLES);
      stream->next_decode = frame_start + CAPTION_FIRST_DECODE_SAMPLES;
      stream->speaking = true;
      stream->utterance_decoded = false;
    }
  }
  if (!stream->speaking)
    return;
  if (stream->samples_seen - stream->last_speech >= CAPTION_PAUSE_SAMPLES) {
    caption_stream_finish(stream, decode, publish, context);
  } else if (!catch_up && stream->samples_seen >= stream->next_decode) {
    caption_stream_decode(stream, decode, publish, context, false);
    stream->next_decode = stream->samples_seen + CAPTION_STEP_SAMPLES;
  }
}
