#include <ascii-chat/audio/captions/stream.h>
#include <ascii-chat/audio/captions/whisper.h>
#include <ascii-chat/log/log.h>
#include <emscripten/emscripten.h>
#include <string.h>
#include <whisper.h>

#define CAPTION_TEXT_BYTES 512

/* This module is instantiated per worker. The owning JS thread calls it
 * serially, and ggml's threads never mutate the session or output state. */
static struct whisper_context *model;
static caption_stream_t stream;
static char language[32];
static caption_language_state_t detection;
static char text[CAPTION_TEXT_BYTES];
static size_t text_length;
static unsigned revision;
static int threads;

static int decode(void *unused, const float *pcm, size_t count,
                  uint64_t start_ms, bool first_pass,
                  caption_unit_t units[CAPTION_MAX_UNITS]) {
  (void)unused;
  return caption_whisper_decode_live(model, pcm, count, start_ms, language,
                                     &detection, first_pass, threads, NULL,
                                     NULL, units);
}

static void publish(void *unused, const caption_unit_t *units, size_t count) {
  (void)unused;
  for (size_t i = 0; i < count; ++i) {
    const size_t length = strlen(units[i].text);
    if (text_length + length >= sizeof(text)) {
      size_t drop = text_length + length - sizeof(text) + 1;
      while (drop < text_length && ((unsigned char)text[drop] & 0xc0) == 0x80)
        ++drop;
      memmove(text, text + drop, text_length - drop);
      text_length -= drop;
    }
    memcpy(text + text_length, units[i].text, length);
    text_length += length;
  }
  text[text_length] = '\0';
  ++revision;
}

EMSCRIPTEN_KEEPALIVE void caption_reset(void) {
  caption_stream_reset(&stream, 0);
  text_length = 0;
  text[0] = '\0';
  ++revision;
}

EMSCRIPTEN_KEEPALIVE void caption_close(void) {
  caption_whisper_free(model);
  model = NULL;
  caption_reset();
}

EMSCRIPTEN_KEEPALIVE int caption_begin(void *weights, size_t size,
                                       const char *selected_language,
                                       int thread_count) {
  caption_close();
  if (!weights || !size || !selected_language ||
      strlen(selected_language) >= sizeof(language))
    return -1;
  threads = thread_count < 1 ? 1 : thread_count > 3 ? 3 : thread_count;
  static bool logging_initialized;
  if (!logging_initialized) {
    log_init(NULL, DEFAULT_LOG_LEVEL, false, false);
    logging_initialized = true;
  }
  const char *recognized = strcmp(selected_language, "auto") != 0 &&
                                   whisper_lang_id(selected_language) >= 0
                               ? selected_language
                               : "auto";
  memcpy(language, recognized, strlen(recognized) + 1);
  model = caption_whisper_load_buffer(weights, size);
  return model ? 0 : -1;
}

EMSCRIPTEN_KEEPALIVE unsigned caption_feed(const float *pcm, size_t count,
                                           int catch_up) {
  if (!model || !pcm || count % CAPTION_FRAME_SAMPLES)
    return revision;
  for (size_t index = 0; index < count; index += CAPTION_FRAME_SAMPLES)
    caption_stream_feed(&stream, pcm + index,
                        catch_up || index + CAPTION_FRAME_SAMPLES < count,
                        decode, publish, NULL);
  return revision;
}

EMSCRIPTEN_KEEPALIVE unsigned caption_finish(void) {
  if (model)
    caption_stream_finish(&stream, decode, publish, NULL);
  return revision;
}

EMSCRIPTEN_KEEPALIVE const char *caption_text(void) { return text; }
