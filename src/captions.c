/**
 * @file
 * @brief Native live caption worker and bounded handoff from call audio.
 */
#include "captions.h"

#include <ascii-chat/audio/caption_stream.h>
#include <ascii-chat/audio/caption_whisper.h>
#include <ascii-chat/audio/limits.h>
#include <ascii-chat/common.h>
#include <ascii-chat/common/sync.h>
#include <ascii-chat/options/options.h>
#include <ascii-chat/tui/controller.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
#include <libplatform/cond.h>
#include <libplatform/mutex.h>
#include <libplatform/thread.h>

#include <stdatomic.h>
#include <string.h>

#define SOURCE_FRAME_SAMPLES (AUDIO_SAMPLE_RATE * AUDIO_CHANNELS / 50)
#define SOURCE_QUEUE_SAMPLES (SOURCE_FRAME_SAMPLES * 30)
#define SNAPSHOT_BYTES 512

typedef struct {
  mutex_t mutex;
  cond_t changed;
  platform_thread_t thread;
  _Atomic bool ready, enabled, stopping, lost_audio;
  _Atomic uint64_t generation;
  float queue[SOURCE_QUEUE_SAMPLES];
  size_t read, count;
  char model[OPTIONS_BUFF_SIZE];
  char language[32];
  char text[SNAPSHOT_BYTES];
} native_caption_worker_t;

typedef struct {
  struct whisper_context *model;
  uint64_t generation;
} caption_inference_t;

static native_caption_worker_t worker;
static static_mutex_t snapshot_mutex = STATIC_MUTEX_INIT;

static bool caption_cancelled(void *context) {
  caption_inference_t *inference = context;
  return !atomic_load(&worker.enabled) || atomic_load(&worker.stopping) || inference->generation != atomic_load(&worker.generation);
}

static int decode_caption(void *context, const float *samples, size_t count, uint64_t start_ms, caption_unit_t units[CAPTION_MAX_UNITS]) {
  caption_inference_t *inference = context;
  if (caption_cancelled(context))
    return -1;
  return caption_whisper_decode_interruptible(inference->model, samples, count, start_ms, worker.language, 4, caption_cancelled, context, units);
}

static void publish_captions(void *context, const caption_unit_t *units, size_t count) {
  mutex_lock(&worker.mutex);
  const bool current = !caption_cancelled(context);
  if (current) {
    size_t size = worker.text[0] ? strlen(worker.text) : 0;
    for (size_t i = 0; i < count; ++i) {
      const size_t bytes = strlen(units[i].text);
      if (size + bytes >= sizeof(worker.text)) {
        size_t skip = size + bytes - sizeof(worker.text) + 1;
        while (skip < size && ((unsigned char)worker.text[skip] & 0xc0) == 0x80)
          ++skip;
        memmove(worker.text, worker.text + skip, size - skip);
        size -= skip;
      }
      memcpy(worker.text + size, units[i].text, bytes);
      size += bytes;
    }
    worker.text[size] = '\0';
  }
  mutex_unlock(&worker.mutex);
  if (current)
    ui_controller_redraw();
}

static void set_caption_status(const char *text) {
  mutex_lock(&worker.mutex);
  SAFE_STRNCPY(worker.text, text, sizeof(worker.text));
  mutex_unlock(&worker.mutex);
  ui_controller_redraw();
}

static bool worker_read(float *block, uint64_t *generation) {
  mutex_lock(&worker.mutex);
  while (!atomic_load(&worker.stopping) && (!atomic_load(&worker.enabled) || worker.count < SOURCE_FRAME_SAMPLES))
    cond_wait(&worker.changed, &worker.mutex);
  if (atomic_load(&worker.stopping)) {
    mutex_unlock(&worker.mutex);
    return false;
  }
  const size_t first = SOURCE_QUEUE_SAMPLES - worker.read;
  const size_t copied = first < SOURCE_FRAME_SAMPLES ? first : SOURCE_FRAME_SAMPLES;
  memcpy(block, worker.queue + worker.read, copied * sizeof(float));
  memcpy(block + copied, worker.queue, (SOURCE_FRAME_SAMPLES - copied) * sizeof(float));
  worker.read = (worker.read + SOURCE_FRAME_SAMPLES) % SOURCE_QUEUE_SAMPLES;
  worker.count -= SOURCE_FRAME_SAMPLES;
  *generation = atomic_load(&worker.generation);
  mutex_unlock(&worker.mutex);
  return true;
}

static void *caption_worker_main(void *unused) {
  (void)unused;
  caption_stream_t *stream = SAFE_MALLOC(sizeof(*stream), caption_stream_t *);
  SwrContext *resampler = NULL;
  AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
  AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
  const int status = swr_alloc_set_opts2(&resampler, &mono, AV_SAMPLE_FMT_FLT, CAPTION_SAMPLE_RATE, &stereo, AV_SAMPLE_FMT_FLT, AUDIO_SAMPLE_RATE, 0, NULL);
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
  while (worker_read(block, &generation)) {
    if (!inference.model) {
      set_caption_status("Captions: loading model");
      inference.model = caption_whisper_load_file(worker.model);
      if (!inference.model) {
        set_caption_status("Captions: loading model");
        set_caption_status("Captions: could not open model");
        break;
      }
      set_caption_status("");
    }
    if (inference.generation != generation) {
      inference.generation = generation;
      caption_stream_reset(stream, 0);
      filled = 0;
      swr_close(resampler);
      if (swr_init(resampler) < 0) {
        set_caption_status("Captions: audio conversion failed");
        break;
      }
    }
    uint8_t *out = (uint8_t *)(converted + filled);
    const uint8_t *in = (const uint8_t *)block;
    const int received = swr_convert(resampler, &out, (int)(2 * CAPTION_FRAME_SAMPLES - filled), &in, SOURCE_FRAME_SAMPLES / AUDIO_CHANNELS);
    if (received < 0) {
      set_caption_status("Captions: audio conversion failed");
      break;
    }
    filled += (size_t)received;
    if (filled >= CAPTION_FRAME_SAMPLES) {
      caption_stream_feed(stream, converted, decode_caption, publish_captions, &inference);
      filled -= CAPTION_FRAME_SAMPLES;
      memmove(converted, converted + CAPTION_FRAME_SAMPLES, filled * sizeof(*converted));
    }
  }
  caption_whisper_free(inference.model);
  swr_free(&resampler);
  SAFE_FREE(stream);
  return NULL;
}

static void reset_locked(void) {
  worker.read = worker.count = 0;
  worker.text[0] = '\0';
  atomic_fetch_add(&worker.generation, 1);
}

bool native_captions_init(const char *model, const char *language, bool enabled) {
  if (!model || !model[0])
    return false;
  if (mutex_init(&worker.mutex, "captions") != 0)
    return false;
  if (cond_init(&worker.changed, "captions") != 0) {
    mutex_destroy(&worker.mutex);
    return false;
  }
  SAFE_STRNCPY(worker.model, model, sizeof(worker.model));
  SAFE_STRNCPY(worker.language, language, sizeof(worker.language));
  atomic_store(&worker.stopping, false);
  atomic_store(&worker.enabled, enabled);
  atomic_store(&worker.lost_audio, false);
  reset_locked();
  if (platform_thread_create(&worker.thread, "captions", caption_worker_main, NULL) != 0) {
    cond_destroy(&worker.changed);
    mutex_destroy(&worker.mutex);
    return false;
  }
  atomic_store(&worker.ready, true);
  return true;
}

void native_captions_destroy(void) {
  static_mutex_lock_named(&snapshot_mutex, "captions snapshot");
  const bool was_ready = atomic_exchange(&worker.ready, false);
  static_mutex_unlock(&snapshot_mutex);
  if (!was_ready)
    return;
  mutex_lock(&worker.mutex);
  atomic_store(&worker.stopping, true);
  cond_signal(&worker.changed);
  mutex_unlock(&worker.mutex);
  if (thread_join(&worker.thread, NULL) != 0)
    return;
  cond_destroy(&worker.changed);
  mutex_destroy(&worker.mutex);
}

bool native_captions_toggle(void) {
  if (!atomic_load(&worker.ready))
    return false;
  mutex_lock(&worker.mutex);
  atomic_store(&worker.enabled, !atomic_load(&worker.enabled));
  reset_locked();
  cond_signal(&worker.changed);
  mutex_unlock(&worker.mutex);
  ui_controller_redraw();
  return true;
}

void native_captions_reset(void) {
  if (!atomic_load(&worker.ready))
    return;
  mutex_lock(&worker.mutex);
  reset_locked();
  mutex_unlock(&worker.mutex);
  ui_controller_redraw();
}

void native_captions_submit(const float *samples, size_t count) {
  if (!atomic_load(&worker.ready) || !atomic_load(&worker.enabled) || !samples || !count || count % AUDIO_CHANNELS != 0)
    return;
  if (mutex_trylock(&worker.mutex) != 0) {
    atomic_store(&worker.lost_audio, true);
    return;
  }
  if (!atomic_load(&worker.enabled))
    goto unlock;
  if (count > SOURCE_QUEUE_SAMPLES) {
    samples += count - SOURCE_QUEUE_SAMPLES;
    count = SOURCE_QUEUE_SAMPLES;
    atomic_store(&worker.lost_audio, true);
  }
  if (atomic_exchange(&worker.lost_audio, false) || worker.count + count > SOURCE_QUEUE_SAMPLES)
    reset_locked();
  const size_t offset = (worker.read + worker.count) % SOURCE_QUEUE_SAMPLES;
  const size_t first = SOURCE_QUEUE_SAMPLES - offset;
  const size_t copied = first < count ? first : count;
  memcpy(worker.queue + offset, samples, copied * sizeof(float));
  memcpy(worker.queue, samples + copied, (count - copied) * sizeof(float));
  worker.count += count;
  cond_signal(&worker.changed);
unlock:
  mutex_unlock(&worker.mutex);
}

bool native_captions_snapshot(char *buffer, size_t capacity) {
  if (!capacity || !atomic_load(&worker.ready) || !atomic_load(&worker.enabled))
    return false;
  static_mutex_lock_named(&snapshot_mutex, "captions snapshot");
  const bool available = atomic_load(&worker.ready) && atomic_load(&worker.enabled);
  if (available) {
    mutex_lock(&worker.mutex);
    SAFE_STRNCPY(buffer, worker.text[0] ? worker.text : "Captions: listening", capacity);
    mutex_unlock(&worker.mutex);
  }
  static_mutex_unlock(&snapshot_mutex);
  return available;
}
