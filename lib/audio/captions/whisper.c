/**
 * @file
 * @ingroup module_audio
 */
#include <ascii-chat/audio/captions/whisper.h>
#include <ascii-chat/common/sync.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/utf8.h>

#include <ascii-chat-deps/utf8proc/utf8proc.h>
#include <whisper.h>

#include <limits.h>
#include <string.h>

#define CAPTION_SEGMENT_BYTES 4096

static void caption_whisper_log(enum ggml_log_level level, const char *text,
                                void *context) {
  (void)context;
  static _Thread_local log_level_t previous = LOG_DEBUG;
  switch (level) {
  case GGML_LOG_LEVEL_CONT:
    break;
  case GGML_LOG_LEVEL_ERROR:
    previous = LOG_ERROR;
    break;
  case GGML_LOG_LEVEL_WARN:
    previous = LOG_WARN;
    break;
  case GGML_LOG_LEVEL_INFO:
    previous = LOG_INFO;
    break;
  default:
    previous = LOG_DEBUG;
    break;
  }

  // GGML supplies its own line endings. Each record gets one from our logger.
  while (text && *text) {
    const size_t length = strcspn(text, "\r\n");
    if (length)
      log_as(previous, "[Whisper] %.*s", (int)length, text);
    text += length;
    text += strspn(text, "\r\n");
  }
}

static void caption_whisper_configure_logging(void) {
  static static_mutex_t lock = STATIC_MUTEX_INIT;
  static bool installed;
  static_mutex_lock_named(&lock, "Whisper logging");
  if (!installed) {
    whisper_log_set(caption_whisper_log, NULL);
    installed = true;
  }
  static_mutex_unlock(&lock);
}

struct whisper_context *caption_whisper_load_file(const char *path) {
  caption_whisper_configure_logging();
  return whisper_init_from_file_with_params(path,
                                            whisper_context_default_params());
}

struct whisper_context *caption_whisper_load_buffer(void *bytes, size_t size) {
  caption_whisper_configure_logging();
  return whisper_init_from_buffer_with_params(bytes, size,
                                              whisper_context_default_params());
}

void caption_whisper_free(struct whisper_context *model) {
  if (model)
    whisper_free(model);
}

static uint64_t token_ms(int64_t time, uint64_t fallback, uint64_t duration) {
  if (time < 0)
    return fallback;
  const uint64_t ms = (uint64_t)time * 10;
  return ms < duration ? ms : duration;
}

static size_t caption_segment(struct whisper_context *model, int segment,
                              uint64_t origin, uint64_t duration,
                              caption_unit_t *units, size_t capacity) {
  char text[CAPTION_SEGMENT_BYTES];
  uint32_t start[CAPTION_SEGMENT_BYTES], end[CAPTION_SEGMENT_BYTES];
  size_t length = 0;
  const uint64_t segment_start =
      token_ms(whisper_full_get_segment_t0(model, segment), 0, duration);
  const uint64_t segment_end =
      token_ms(whisper_full_get_segment_t1(model, segment), duration, duration);
  const int count = whisper_full_n_tokens(model, segment);
  for (int token = 0; token < count; ++token) {
    if (whisper_full_get_token_id(model, segment, token) >=
        whisper_token_eot(model))
      continue;
    const char *part = whisper_full_get_token_text(model, segment, token);
    const size_t bytes = strlen(part);
    if (bytes >= sizeof(text) - length)
      break;
    const uint64_t token_start =
        token_ms(whisper_full_get_token_t0(model, segment, token),
                 segment_start, duration);
    const uint64_t token_end =
        token_ms(whisper_full_get_token_t1(model, segment, token), segment_end,
                 duration);
    memcpy(text + length, part, bytes);
    text[length + bytes] = '\0';
    for (size_t byte = 0; byte < bytes; ++byte) {
      start[length + byte] = (uint32_t)token_start;
      end[length + byte] =
          (uint32_t)(token_end > token_start ? token_end : token_start);
    }
    length += bytes;
  }

  caption_unit_t unit = {0};
  size_t emitted = 0, pos = 0, visible = 0, key = 0;
  bool unspaced = false, have_base = false;
  while (pos < length && emitted < capacity) {
    int32_t cp;
    const utf8proc_ssize_t bytes = utf8proc_iterate(
        (const uint8_t *)text + pos, (utf8proc_ssize_t)(length - pos), &cp);
    if (bytes <= 0) {
      ++pos;
      continue;
    }
    const utf8proc_category_t category = utf8proc_category(cp);
    const bool space = utf8_is_whitespace((uint32_t)cp);
    const bool base =
        (category >= UTF8PROC_CATEGORY_LU &&
         category <= UTF8PROC_CATEGORY_LO) ||
        (category >= UTF8PROC_CATEGORY_ND && category <= UTF8PROC_CATEGORY_NO);
    const bool codepoint_unspaced =
        base && utf8_is_unspaced_script((uint32_t)cp);
    const bool split =
        have_base && (space || (base && (unspaced || codepoint_unspaced)));
    if (split || visible + (size_t)bytes >= CAPTION_UNIT_BYTES) {
      if (have_base)
        units[emitted++] = unit;
      if (emitted == capacity)
        break;
      unit = (caption_unit_t){0};
      visible = key = 0;
      unspaced = have_base = false;
    }

    if (space) {
      if (visible == 0)
        unit.text[visible++] = ' ';
    } else if (category != UTF8PROC_CATEGORY_CC &&
               category != UTF8PROC_CATEGORY_CF) {
      if (base && !have_base) {
        unit.start_ms = origin + start[pos];
        have_base = true;
        unspaced = codepoint_unspaced;
      }
      memcpy(unit.text + visible, text + pos, (size_t)bytes);
      visible += (size_t)bytes;
      unit.end_ms = origin + end[pos];
      if (unit.end_ms < unit.start_ms)
        unit.end_ms = unit.start_ms;
      if (base || (category >= UTF8PROC_CATEGORY_MN &&
                   category <= UTF8PROC_CATEGORY_ME)) {
        uint8_t folded[4];
        const utf8proc_ssize_t n =
            utf8proc_encode_char(utf8proc_tolower(cp), folded);
        if (n > 0 && key + (size_t)n < CAPTION_UNIT_BYTES) {
          memcpy(unit.key + key, folded, (size_t)n);
          key += (size_t)n;
        }
      } else if (have_base && (cp == 0x27 || cp == 0x2019) &&
                 key + 1 < CAPTION_UNIT_BYTES) {
        unit.key[key++] = '\'';
      }
    }
    pos += (size_t)bytes;
  }
  if (have_base && emitted < capacity)
    units[emitted++] = unit;
  return emitted;
}

static int decode(struct whisper_context *model, const float *samples,
                  size_t count, uint64_t start_ms, const char *language,
                  int threads, bool live, bool (*abort)(void *),
                  void *abort_context,
                  caption_unit_t units[CAPTION_MAX_UNITS]) {
  if (count == 0 || count > INT_MAX)
    return -1;
  struct whisper_full_params params =
      whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
  params.language = language && language[0] ? language : "auto";
  params.n_threads = threads > 0 ? threads : 1;
  params.no_context = true;
  params.print_progress = false;
  params.print_realtime = false;
  params.print_special = false;
  params.print_timestamps = false;
  params.token_timestamps = true;
  params.abort_callback = abort;
  params.abort_callback_user_data = abort_context;
  params.temperature = 0.0f;
  params.temperature_inc = 0.0f;
  if (live) {
    /* Each rolling window can produce one short hypothesis. Bounding the
     * token search keeps a bad hypothesis from backing up the audio queue. */
    params.single_segment = true;
    params.max_tokens = 48;
  }

  /* Whisper uses one encoder position per 20 ms of PCM. Keep
   * two seconds of padding so short live windows avoid the full
   * 30-second encoder pass. */
  const size_t positions = count / (WHISPER_SAMPLE_RATE / 50) + 100;
  const int model_positions = whisper_n_audio_ctx(model);
  if (positions < (size_t)model_positions)
    params.audio_ctx = (int)positions;

  if (whisper_full(model, params, samples, (int)count) != 0)
    return -1;

  const uint64_t duration = count * UINT64_C(1000) / WHISPER_SAMPLE_RATE;
  const int segments = whisper_full_n_segments(model);
  size_t emitted = 0;
  for (int segment = 0; segment < segments && emitted < CAPTION_MAX_UNITS;
       ++segment)
    emitted += caption_segment(model, segment, start_ms, duration,
                               units + emitted, CAPTION_MAX_UNITS - emitted);
  return (int)emitted;
}

int caption_whisper_decode(struct whisper_context *model, const float *samples,
                           size_t count, uint64_t start_ms,
                           const char *language, int threads,
                           caption_unit_t units[CAPTION_MAX_UNITS]) {
  return decode(model, samples, count, start_ms, language, threads, false, NULL,
                NULL, units);
}

int caption_whisper_decode_live(struct whisper_context *model,
                                const float *samples, size_t count,
                                uint64_t start_ms, const char *language,
                                caption_language_state_t *detection,
                                bool first_pass, int threads,
                                bool (*abort)(void *), void *abort_context,
                                caption_unit_t units[CAPTION_MAX_UNITS]) {
  if (first_pass)
    *detection = (caption_language_state_t){.candidate = -1};
  const bool automatic =
      !language || !language[0] || strcmp(language, "auto") == 0;
  const char *resolved = automatic && detection->confirmed
                             ? whisper_lang_str(detection->candidate)
                             : language;
  const int decoded = decode(model, samples, count, start_ms, resolved, threads,
                             true, abort, abort_context, units);
  if (automatic && !detection->confirmed && decoded > 0) {
    const int detected = whisper_full_lang_id(model);
    if (detected >= 0) {
      detection->confirmed = detection->candidate == detected;
      detection->candidate = detected;
    }
  }
  return decoded;
}
