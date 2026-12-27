/**
 * @file
 * @brief Native live caption worker and bounded handoff from call audio.
 */
#include "captions.h"
#include "caption_model.h"

#include <ascii-chat/audio/captions/stream.h>
#include <ascii-chat/audio/captions/whisper.h>
#include <ascii-chat/audio/limits.h>
#include <ascii-chat/common.h>
#include <ascii-chat/common/sync.h>
#include <ascii-chat/options/options.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/util/utf8.h>
#include <libavutil/channel_layout.h>
#include <libplatform/atomic.h>
#include <libplatform/cond.h>
#include <libplatform/filesystem.h>
#include <libplatform/mutex.h>
#include <libplatform/thread.h>
#include <libswresample/swresample.h>

#include <string.h>

#define SOURCE_FRAME_SAMPLES (AUDIO_SAMPLE_RATE * AUDIO_CHANNELS / 50)
#define SOURCE_QUEUE_SAMPLES (SOURCE_FRAME_SAMPLES * 100)
#define SOURCE_MAX_PAD_SAMPLES (SOURCE_FRAME_SAMPLES * 5)
#define SNAPSHOT_BYTES 512

typedef struct {
  mutex_t mutex;
  cond_t changed;
  platform_thread_t thread;
  bool started;
  bool prepare_before_audio;
  bool finish_pending;
  atomic_t ready, enabled, stopping, media_track;
  atomic_t generation;
  atomic_t missing_samples;
  float queue[SOURCE_QUEUE_SAMPLES];
  size_t read, count;
  uint64_t queue_epoch;
  char model[OPTIONS_BUFF_SIZE];
  char language[32];
  char text[SNAPSHOT_BYTES];
  char media_text[SNAPSHOT_BYTES];
} native_caption_worker_t;

typedef struct {
  struct whisper_context *model;
  uint64_t generation;
  caption_language_state_t detection;
} caption_inference_t;

static native_caption_worker_t worker;
static static_mutex_t snapshot_mutex = STATIC_MUTEX_INIT;

static int model_cancelled(void *unused) {
  (void)unused;
  return !atomic_load_bool(&worker.enabled) ||
         atomic_load_bool(&worker.stopping) ||
         atomic_load_bool(&worker.media_track);
}

static bool caption_cancelled(void *context) {
  caption_inference_t *inference = context;
  return !atomic_load_bool(&worker.enabled) ||
         atomic_load_bool(&worker.stopping) ||
         inference->generation != atomic_load_u64(&worker.generation);
}

static int decode_caption(void *context, const float *samples, size_t count,
                          uint64_t start_ms, bool first_pass,
                          caption_unit_t units[CAPTION_MAX_UNITS]) {
  caption_inference_t *inference = context;
  if (caption_cancelled(context))
    return -1;
  // Leave CPU time for audio and rendering while inference is running.
  return caption_whisper_decode_live(
      inference->model, samples, count, start_ms, worker.language,
      &inference->detection, first_pass, 2, caption_cancelled, context, units);
}

static void publish_captions(void *context, const caption_unit_t *units,
                             size_t count) {
  static_mutex_lock_named(&snapshot_mutex, "captions text");
  const bool current = !caption_cancelled(context);
  if (current) {
    size_t size =
        worker.text[0] ? strnlen(worker.text, sizeof(worker.text) - 1) : 0;
    for (size_t i = 0; i < count; ++i) {
      const char *part = units[i].text;
      size_t bytes = strlen(part);
      if (bytes >= sizeof(worker.text)) {
        size_t skip =
            utf8_boundary_after(part, bytes, bytes - (sizeof(worker.text) - 1));
        part += skip;
        bytes -= skip;
        size = 0;
      } else if (size + bytes >= sizeof(worker.text)) {
        size_t min_skip = size + bytes - sizeof(worker.text) + 1;
        size_t skip = utf8_boundary_after(worker.text, size, min_skip);
        memmove(worker.text, worker.text + skip, size - skip);
        size -= skip;
      }
      memcpy(worker.text + size, part, bytes);
      size += bytes;
    }
    if (size >= sizeof(worker.text))
      size = sizeof(worker.text) - 1;
    worker.text[size] = '\0';
  }
  static_mutex_unlock(&snapshot_mutex);
  if (current)
    ui_controller_redraw();
}

static void set_caption_status(const char *text) {
  static_mutex_lock_named(&snapshot_mutex, "captions text");
  SAFE_STRNCPY(worker.text, text, sizeof(worker.text));
  static_mutex_unlock(&snapshot_mutex);
  ui_controller_redraw();
}

typedef enum {
  CAPTION_WORK_STOP,
  CAPTION_WORK_LOAD_MODEL,
  CAPTION_WORK_AUDIO,
  CAPTION_WORK_FINISH
} caption_work_t;

static caption_work_t worker_next(bool model_ready, float *block,
                                  uint64_t *generation, uint64_t *queue_epoch,
                                  bool *catch_up) {
  const bool prepare_early = !model_ready && worker.prepare_before_audio;
  mutex_lock(&worker.mutex);
  while (!atomic_load_bool(&worker.stopping) &&
         (!atomic_load_bool(&worker.enabled) ||
          atomic_load_bool(&worker.media_track) ||
          (!prepare_early && !worker.finish_pending &&
           worker.count < SOURCE_FRAME_SAMPLES)))
    cond_wait(&worker.changed, &worker.mutex);
  if (atomic_load_bool(&worker.stopping)) {
    mutex_unlock(&worker.mutex);
    return CAPTION_WORK_STOP;
  }
  *generation = atomic_load_u64(&worker.generation);
  *queue_epoch = worker.queue_epoch;
  if (worker.finish_pending && worker.count == 0) {
    worker.finish_pending = false;
    mutex_unlock(&worker.mutex);
    return CAPTION_WORK_FINISH;
  }
  // Load before consuming PCM, so a cold download cannot split a frame
  // from the rest of the audio after the queue catches up.
  if (!model_ready) {
    mutex_unlock(&worker.mutex);
    return CAPTION_WORK_LOAD_MODEL;
  }
  const size_t take =
      worker.count < SOURCE_FRAME_SAMPLES ? worker.count : SOURCE_FRAME_SAMPLES;
  const size_t first = SOURCE_QUEUE_SAMPLES - worker.read;
  const size_t copied = first < take ? first : take;
  memcpy(block, worker.queue + worker.read, copied * sizeof(float));
  memcpy(block + copied, worker.queue, (take - copied) * sizeof(float));
  memset(block + take, 0, (SOURCE_FRAME_SAMPLES - take) * sizeof(float));
  worker.read = (worker.read + take) % SOURCE_QUEUE_SAMPLES;
  worker.count -= take;
  *catch_up = worker.count > 6 * SOURCE_FRAME_SAMPLES;
  mutex_unlock(&worker.mutex);
  return CAPTION_WORK_AUDIO;
}

static void *caption_worker_main(void *unused) {
  (void)unused;
  // The worker owns the inference state. Producers only enqueue stereo PCM.
  caption_stream_t *stream = SAFE_MALLOC(sizeof(*stream), caption_stream_t *);
  // Whisper consumes mono floats at CAPTION_SAMPLE_RATE.
  SwrContext *resampler = NULL;
  AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
  AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
  const int status = swr_alloc_set_opts2(
      &resampler, &mono, AV_SAMPLE_FMT_FLT, CAPTION_SAMPLE_RATE, &stereo,
      AV_SAMPLE_FMT_FLT, AUDIO_SAMPLE_RATE, 0, NULL);
  if (status < 0 || swr_init(resampler) < 0) {
    set_caption_status("Captions: audio conversion failed");
    swr_free(&resampler);
    SAFE_FREE(stream);
    return NULL;
  }

  caption_inference_t inference = {0};
  caption_stream_reset(stream, 0);
  float block[SOURCE_FRAME_SAMPLES];
  float converted[2 * CAPTION_FRAME_SAMPLES];
  size_t filled = 0;
  uint64_t generation;
  uint64_t queue_epoch, previous_queue_epoch = 0;
  bool catch_up;
  for (;;) {
    const caption_work_t work = worker_next(
        inference.model != NULL, block, &generation, &queue_epoch, &catch_up);
    if (work == CAPTION_WORK_STOP)
      break;
    if (work == CAPTION_WORK_LOAD_MODEL) {
      char path[PLATFORM_MAX_PATH_LENGTH];
      set_caption_status(worker.model[0]
                             ? "Captions: loading model"
                             : "Captions: preparing multilingual model");
      if (caption_model_resolve(worker.model, true, path, sizeof(path),
                                model_cancelled, NULL) == 0)
        inference.model = caption_whisper_load_file(path);
      if (!inference.model) {
        if (!model_cancelled(NULL))
          set_caption_status(
              "Captions: model unavailable. Press t twice to retry.");
        mutex_lock(&worker.mutex);
        while (!atomic_load_bool(&worker.stopping) &&
               generation == atomic_load_u64(&worker.generation))
          cond_wait(&worker.changed, &worker.mutex);
        mutex_unlock(&worker.mutex);
        continue;
      }
      set_caption_status("");
      continue;
    }
    // A seek, toggle, or queue drop creates an audio discontinuity. Clear
    // both Whisper's overlap window and any PCM buffered by the resampler.
    if (inference.generation != generation ||
        previous_queue_epoch != queue_epoch) {
      inference.generation = generation;
      previous_queue_epoch = queue_epoch;
      caption_stream_reset(stream, 0);
      filled = 0;
      swr_close(resampler);
      if (swr_init(resampler) < 0) {
        set_caption_status("Captions: audio conversion failed");
        break;
      }
    }
    if (work == CAPTION_WORK_FINISH) {
      // At media EOF, drain delayed samples and pad the final partial frame
      // so the streamed transcript includes the end of the last word.
      if (inference.model) {
        uint8_t *out = (uint8_t *)(converted + filled);
        const int tail =
            swr_convert(resampler, &out,
                        (int)(2 * CAPTION_FRAME_SAMPLES - filled), NULL, 0);
        if (tail < 0) {
          set_caption_status("Captions: audio conversion failed");
          break;
        }
        filled += (size_t)tail;
        const size_t padded = (filled + CAPTION_FRAME_SAMPLES - 1) /
                              CAPTION_FRAME_SAMPLES * CAPTION_FRAME_SAMPLES;
        memset(converted + filled, 0, (padded - filled) * sizeof(float));
        for (size_t i = 0; i < padded; i += CAPTION_FRAME_SAMPLES)
          caption_stream_feed(stream, converted + i, true, decode_caption,
                              publish_captions, &inference);
        caption_stream_finish(stream, decode_caption, publish_captions,
                              &inference);
      }
      filled = 0;
      continue;
    }
    uint8_t *out = (uint8_t *)(converted + filled);
    const uint8_t *in = (const uint8_t *)block;
    const int received =
        swr_convert(resampler, &out, (int)(2 * CAPTION_FRAME_SAMPLES - filled),
                    &in, SOURCE_FRAME_SAMPLES / AUDIO_CHANNELS);
    if (received < 0) {
      set_caption_status("Captions: audio conversion failed");
      break;
    }
    filled += (size_t)received;
    // Keep any resampler remainder for the next block. During catch-up the
    // stream retains the PCM while deferring expensive intermediate decodes.
    if (filled >= CAPTION_FRAME_SAMPLES) {
      caption_stream_feed(stream, converted, catch_up, decode_caption,
                          publish_captions, &inference);
      filled -= CAPTION_FRAME_SAMPLES;
      memmove(converted, converted + CAPTION_FRAME_SAMPLES,
              filled * sizeof(*converted));
    }
  }
  caption_whisper_free(inference.model);
  swr_free(&resampler);
  SAFE_FREE(stream);
  return NULL;
}

static void discard_audio_locked(void) {
  // Reset the stream when the worker reaches the next audio block. A decode
  // already running can still finish with the audio it has.
  worker.read = worker.count = 0;
  ++worker.queue_epoch;
}

static void reset_locked(void) {
  discard_audio_locked();
  worker.finish_pending = false;
  atomic_fetch_add_u64(&worker.generation, 1);
  atomic_store_u64(&worker.missing_samples, 0);
  static_mutex_lock_named(&snapshot_mutex, "captions text");
  worker.text[0] = '\0';
  static_mutex_unlock(&snapshot_mutex);
}

static bool start_locked(void) {
  if (!worker.started)
    worker.started = platform_thread_create(&worker.thread, "captions",
                                            caption_worker_main, NULL) == 0;
  return worker.started;
}

bool native_captions_init(const char *model, const char *language, bool enabled,
                          bool prepare_before_audio) {
  if (mutex_init(&worker.mutex, "captions") != 0)
    return false;
  if (cond_init(&worker.changed, "captions") != 0) {
    mutex_destroy(&worker.mutex);
    return false;
  }
  SAFE_STRNCPY(worker.model, model, sizeof(worker.model));
  SAFE_STRNCPY(worker.language, language, sizeof(worker.language));
  atomic_store_bool(&worker.stopping, false);
  atomic_store_bool(&worker.enabled, enabled);
  atomic_store_bool(&worker.media_track, false);
  worker.media_text[0] = '\0';
  reset_locked();
  worker.started = false;
  worker.prepare_before_audio = prepare_before_audio;
  if (enabled && !start_locked()) {
    cond_destroy(&worker.changed);
    mutex_destroy(&worker.mutex);
    return false;
  }
  atomic_store_bool(&worker.ready, true);
  return true;
}

void native_captions_destroy(void) {
  static_mutex_lock_named(&snapshot_mutex, "captions snapshot");
  const bool was_ready = atomic_exchange_bool(&worker.ready, false);
  static_mutex_unlock(&snapshot_mutex);
  if (!was_ready)
    return;
  mutex_lock(&worker.mutex);
  atomic_store_bool(&worker.stopping, true);
  cond_signal(&worker.changed);
  mutex_unlock(&worker.mutex);
  if (worker.started && thread_join(&worker.thread, NULL) != 0)
    return;
  cond_destroy(&worker.changed);
  mutex_destroy(&worker.mutex);
}

bool native_captions_enabled(void) {
  return atomic_load_bool(&worker.ready) && atomic_load_bool(&worker.enabled);
}

bool native_captions_toggle(void) {
  if (!atomic_load_bool(&worker.ready))
    return false;
  mutex_lock(&worker.mutex);
  const bool enabled = !atomic_load_bool(&worker.enabled);
  if (enabled && !start_locked()) {
    mutex_unlock(&worker.mutex);
    return false;
  }
  atomic_store_bool(&worker.enabled, enabled);
  reset_locked();
  cond_signal(&worker.changed);
  mutex_unlock(&worker.mutex);
  ui_controller_redraw();
  return true;
}

void native_captions_reset(void) {
  if (!atomic_load_bool(&worker.ready))
    return;
  mutex_lock(&worker.mutex);
  reset_locked();
  cond_signal(&worker.changed);
  mutex_unlock(&worker.mutex);
  ui_controller_redraw();
}

void native_captions_media_text(const char *cue) {
  if (!atomic_load_bool(&worker.ready))
    return;
  const bool track = cue != NULL;
  const bool track_changed = track != atomic_load_bool(&worker.media_track);
  if (track_changed) {
    mutex_lock(&worker.mutex);
    atomic_store_bool(&worker.media_track, track);
    reset_locked();
    cond_signal(&worker.changed);
    mutex_unlock(&worker.mutex);
  }
  if (track || track_changed) {
    static_mutex_lock_named(&snapshot_mutex, "media caption text");
    const char *text = cue ? cue : "";
    const bool changed = strcmp(worker.media_text, text) != 0;
    if (changed)
      SAFE_STRNCPY(worker.media_text, text, sizeof(worker.media_text));
    static_mutex_unlock(&snapshot_mutex);
    if (track_changed || changed)
      ui_controller_redraw();
  }
}

static void queue_audio_locked(const float *samples, size_t count) {
  const size_t offset = (worker.read + worker.count) % SOURCE_QUEUE_SAMPLES;
  const size_t first = SOURCE_QUEUE_SAMPLES - offset;
  const size_t copied = first < count ? first : count;
  if (samples) {
    memcpy(worker.queue + offset, samples, copied * sizeof(float));
    memcpy(worker.queue, samples + copied, (count - copied) * sizeof(float));
  } else {
    memset(worker.queue + offset, 0, copied * sizeof(float));
    memset(worker.queue, 0, (count - copied) * sizeof(float));
  }
  worker.count += count;
}

void native_captions_submit(const float *samples, size_t count) {
  if (!atomic_load_bool(&worker.ready) || !atomic_load_bool(&worker.enabled) ||
      atomic_load_bool(&worker.media_track) || !samples || !count ||
      count % AUDIO_CHANNELS != 0)
    return;
  if (mutex_trylock(&worker.mutex) != 0) {
    const size_t missed =
        count < SOURCE_QUEUE_SAMPLES ? count : SOURCE_QUEUE_SAMPLES;
    atomic_fetch_add_u64(&worker.missing_samples, missed);
    return;
  }
  if (!atomic_load_bool(&worker.enabled) ||
      atomic_load_bool(&worker.media_track))
    goto unlock;
  const size_t missing = atomic_exchange_u64(&worker.missing_samples, 0);
  const bool clipped = count > SOURCE_QUEUE_SAMPLES;
  if (clipped) {
    samples += count - SOURCE_QUEUE_SAMPLES;
    count = SOURCE_QUEUE_SAMPLES;
  }
  if (clipped || missing > SOURCE_MAX_PAD_SAMPLES ||
      count + missing > SOURCE_QUEUE_SAMPLES) {
    discard_audio_locked();
  } else {
    const size_t total = worker.count + count + missing;
    if (total > SOURCE_QUEUE_SAMPLES) {
      const size_t incoming = count + missing;
      const size_t retain = incoming > SOURCE_QUEUE_SAMPLES / 2
                                ? incoming
                                : SOURCE_QUEUE_SAMPLES / 2;
      const size_t dropped = total - retain;
      worker.read = (worker.read + dropped) % SOURCE_QUEUE_SAMPLES;
      worker.count -= dropped;
      ++worker.queue_epoch;
    }
    if (missing) {
      // Brief lock contention drops a packet, not the whole phrase.
      queue_audio_locked(NULL, missing);
    }
  }
  queue_audio_locked(samples, count);
  cond_signal(&worker.changed);
unlock:
  mutex_unlock(&worker.mutex);
}

void native_captions_finish(void) {
  if (!atomic_load_bool(&worker.ready))
    return;
  mutex_lock(&worker.mutex);
  if (atomic_load_bool(&worker.enabled) &&
      !atomic_load_bool(&worker.media_track)) {
    worker.finish_pending = true;
    cond_signal(&worker.changed);
  }
  mutex_unlock(&worker.mutex);
}

bool native_captions_snapshot(char *buffer, size_t capacity) {
  if (!capacity || !atomic_load_bool(&worker.ready) ||
      !atomic_load_bool(&worker.enabled))
    return false;
  static_mutex_lock_named(&snapshot_mutex, "captions snapshot");
  const bool available =
      atomic_load_bool(&worker.ready) && atomic_load_bool(&worker.enabled);
  if (available) {
    SAFE_STRNCPY(buffer,
                 atomic_load_bool(&worker.media_track) ? worker.media_text
                 : worker.text[0]                      ? worker.text
                                                       : "Captions: listening",
                 capacity);
  }
  static_mutex_unlock(&snapshot_mutex);
  return available;
}
