/**
 * @file
 * @brief Incremental transcription of the recording mix.
 */
#include "caption_export.h"
#include "caption_model.h"
#include <ascii-chat/audio/captions/rollup.h>

#include <ascii-chat/audio/captions/stream.h>
#include <ascii-chat/audio/captions/whisper.h>
#include <ascii-chat/audio/limits.h>
#include <ascii-chat/common.h>
#include <ascii-chat/media/render/renderer.h>
#include <libavutil/channel_layout.h>
#include <libplatform/filesystem.h>
#include <libswresample/swresample.h>
#include <uv.h>

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define EXPORT_STEP (8 * CAPTION_SAMPLE_RATE)
#define EXPORT_OVERLAP (4 * CAPTION_SAMPLE_RATE)
#define EXPORT_WINDOW (EXPORT_STEP + EXPORT_OVERLAP)
// Two 62-cell subtitle rows plus a terminator.
#define CUE_MAX_BYTES 125

typedef struct {
  FILE *file;
  FILE *word_file;
  char text[CUE_MAX_BYTES];
  size_t length;
  size_t index;
  uint64_t start;
  uint64_t end;
  uint64_t previous_end;
  uint64_t last_word_start;
} subtitle_writer_t;

typedef struct {
  float pcm[EXPORT_WINDOW];
  caption_unit_t units[CAPTION_MAX_UNITS];
  caption_agreement_t agreement;
  uint64_t window_start;
  size_t filled;
} caption_export_audio_t;

static struct {
  struct whisper_context *model;
  SwrContext *resampler;
  caption_export_audio_t *audio;
  subtitle_writer_t writer;
  char language[32];
  char subtitle_path[PLATFORM_MAX_PATH_LENGTH];
  char word_path[PLATFORM_MAX_PATH_LENGTH];
  char staging_video[PLATFORM_MAX_PATH_LENGTH];
  bool failed;
} recording;

static bool caption_export_supported(const char *video_path) {
  const char *ext = strrchr(video_path, '.');
  return ext && !strstr(video_path, "://") &&
         (platform_strcasecmp(ext, ".mp4") == 0 ||
          platform_strcasecmp(ext, ".mov") == 0 ||
          platform_strcasecmp(ext, ".webm") == 0 ||
          platform_strcasecmp(ext, ".avi") == 0);
}

static void format_timestamp(char text[32], uint64_t ms) {
  safe_snprintf(text, 32,
                "%02" PRIu64 ":%02" PRIu64 ":%02" PRIu64 ",%03" PRIu64,
                ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000);
}

static bool write_cue(subtitle_writer_t *writer) {
  if (!writer->length)
    return true;
  char start[32], end[32];
  format_timestamp(start, writer->start);
  format_timestamp(end, writer->end);
  if (fprintf(writer->file, "%zu\n%s --> %s\n%s\n\n", ++writer->index, start,
              end, writer->text) < 0 ||
      fflush(writer->file) != 0 ||
      platform_fsync(platform_fileno(writer->file)) != 0)
    return false;
  writer->length = 0;
  writer->previous_end = writer->end;
  return true;
}

static bool add_cue_unit(subtitle_writer_t *writer,
                         const caption_unit_t *unit) {
  size_t bytes = strlen(unit->text);
  if (writer->length &&
      (writer->length + bytes >= sizeof(writer->text) ||
       unit->start_ms > writer->end + 500 ||
       unit->end_ms > writer->start + 3500) &&
      !write_cue(writer))
    return false;

  const char *text = unit->text;
  if (!writer->length) {
    while (*text == ' ') {
      ++text;
      --bytes;
    }
    writer->start = unit->start_ms > writer->previous_end
                        ? unit->start_ms
                        : writer->previous_end;
    writer->end = writer->start;
  }
  for (size_t i = 0; i < bytes && writer->length + 1 < sizeof(writer->text);
       ++i) {
    const unsigned char value = (unsigned char)text[i];
    writer->text[writer->length++] =
        value < ' ' || value == 127 ? ' ' : text[i];
  }
  if (writer->length >= sizeof(writer->text))
    writer->length = sizeof(writer->text) - 1;
  writer->text[writer->length] = '\0';
  if (unit->end_ms > writer->end)
    writer->end = unit->end_ms;
  if (writer->end == writer->start)
    ++writer->end;
  return true;
}

static bool write_caption_unit(subtitle_writer_t *writer,
                               const caption_unit_t *unit) {
  if (writer->word_file) {
    caption_rollup_word_t word = {.start_ms = unit->start_ms,
                                  .end_ms = unit->end_ms};
    if (word.start_ms < writer->last_word_start)
      word.start_ms = writer->last_word_start;
    if (word.end_ms < word.start_ms)
      word.end_ms = word.start_ms;
    memcpy(word.text, unit->text, sizeof(word.text));
    if (fwrite(&word, sizeof(word), 1, writer->word_file) != 1)
      return false;
    writer->last_word_start = word.start_ms;
  }
  return !writer->file || add_cue_unit(writer, unit);
}

static size_t voiced_window_end(const caption_export_audio_t *audio) {
  const size_t block = CAPTION_SAMPLE_RATE / 100;
  for (size_t end = audio->filled; end > 0;) {
    const size_t start = end > block ? end - block : 0;
    float power = 0.0f;
    for (size_t i = start; i < end; ++i)
      power += audio->pcm[i] * audio->pcm[i];
    if (power >= (float)(end - start) * 0.000001f)
      return end;
    end = start;
  }
  return 0;
}

static bool decode_window(caption_export_audio_t *audio,
                          struct whisper_context *model, const char *language,
                          subtitle_writer_t *writer, bool final) {
  const size_t voiced_end = voiced_window_end(audio);
  if (!voiced_end)
    return true;

  const uint64_t start_ms = audio->window_start / (CAPTION_SAMPLE_RATE / 1000);
  const uint64_t end_ms =
      (audio->window_start + audio->filled) / (CAPTION_SAMPLE_RATE / 1000);
  // Keep a small tail for the last phoneme without asking Whisper to decode
  // several seconds of silence after speech or an overlapping final window.
  const size_t padded_end = voiced_end + CAPTION_SAMPLE_RATE / 10;
  const size_t decode_end =
      padded_end < audio->filled ? padded_end : audio->filled;
  const uint64_t cutoff = start_ms + (EXPORT_STEP + EXPORT_OVERLAP / 2) /
                                         (CAPTION_SAMPLE_RATE / 1000);
  const uint64_t speech_end_ms =
      start_ms + decode_end / (CAPTION_SAMPLE_RATE / 1000);
  const uint64_t limit =
      final || speech_end_ms < cutoff ? speech_end_ms : cutoff;
  int decoded = caption_whisper_decode(model, audio->pcm, decode_end, start_ms,
                                       language, 4, audio->units);
  if (decoded < 0)
    return false;
  while (decoded > 0 && audio->units[decoded - 1].start_ms >= limit)
    --decoded;

  caption_range_t range = caption_agreement_update(
      &audio->agreement, audio->units, (size_t)decoded, end_ms, true);
  for (size_t i = range.first; i < range.first + range.count; ++i)
    if (!write_caption_unit(writer, &audio->units[i]))
      return false;
  return true;
}

static int keep_exporting(void *context) {
  (void)context;
  return 0;
}

static asciichat_error_t check_sidecar_destination(const char *sidecar) {
  uv_fs_t request;
  const int status = uv_fs_lstat(NULL, &request, sidecar, NULL);
  uv_fs_req_cleanup(&request);
  if (status == 0)
    return SET_ERRNO(ERROR_FILE_OPERATION, "Subtitle output already exists: %s",
                     sidecar);
  if (status != UV_ENOENT)
    return SET_ERRNO(ERROR_FILE_OPERATION,
                     "Could not inspect subtitle output: %s", sidecar);
  return ASCIICHAT_OK;
}

asciichat_error_t caption_export_preflight(const char *video_path,
                                           const char *requested_path,
                                           char *sidecar, size_t capacity) {
  const bool stdout_video =
      strcmp(video_path, "-") == 0 || strcmp(video_path, "pipe:") == 0;
  if (stdout_video && !requested_path[0])
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "--captions-file requires a subtitle path when "
                     "--render-file writes to stdout");
  if (!stdout_video && !caption_export_supported(video_path))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "--captions-file requires --render-file video output");
  if (strcmp(requested_path, "-") == 0 ||
      strcmp(requested_path, "pipe:") == 0 || strstr(requested_path, "://"))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "--captions-file requires a local subtitle path");
  if (requested_path[0] && strcmp(requested_path, video_path) == 0)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Video and subtitles require different output paths");

  int size;
  if (requested_path[0]) {
    size = safe_snprintf(sidecar, capacity, "%s", requested_path);
  } else {
    const char *ext = strrchr(video_path, '.');
    size = safe_snprintf(sidecar, capacity, "%.*s.srt", (int)(ext - video_path),
                         video_path);
  }
  if (size < 0 || (size_t)size >= capacity)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Subtitle output path is too long");
  return check_sidecar_destination(sidecar);
}

static bool prepare_temp(char path[PLATFORM_MAX_PATH_LENGTH],
                         const char *prefix) {
  int fd = -1;
  if (platform_create_temp_file(path, PLATFORM_MAX_PATH_LENGTH, prefix, &fd) !=
      0)
    return false;
  if (fd >= 0)
    platform_close(fd);
  return true;
}

static bool transcribe_samples(const float *samples, size_t frames) {
  caption_export_audio_t *audio = recording.audio;
  do {
    const size_t room = EXPORT_WINDOW - audio->filled;
    const size_t capacity = room * (AUDIO_SAMPLE_RATE / CAPTION_SAMPLE_RATE);
    const size_t count = frames < capacity ? frames : capacity;
    const uint8_t *in = (const uint8_t *)samples;
    uint8_t *out = (uint8_t *)(audio->pcm + audio->filled);
    const int received = swr_convert(recording.resampler, &out, (int)room,
                                     samples ? &in : NULL, (int)count);
    if (received < 0)
      return false;
    audio->filled += (size_t)received;
    if (audio->filled == EXPORT_WINDOW) {
      if (!decode_window(audio, recording.model, recording.language,
                         &recording.writer, false) ||
          !write_cue(&recording.writer))
        return false;
      memmove(audio->pcm, audio->pcm + EXPORT_STEP,
              EXPORT_OVERLAP * sizeof(float));
      audio->filled = EXPORT_OVERLAP;
      audio->window_start += EXPORT_STEP;
    }
    if (!samples && received == 0)
      return !audio->filled ||
             decode_window(audio, recording.model, recording.language,
                           &recording.writer, true);
    if (samples)
      samples += count * AUDIO_CHANNELS;
    frames -= count;
  } while (frames || !samples);
  return true;
}

static asciichat_error_t record_samples(const float *samples, size_t count) {
  if (!recording.failed)
    recording.failed = !transcribe_samples(samples, count / AUDIO_CHANNELS);
  if (recording.failed)
    return SET_ERRNO(ERROR_FILE_OPERATION,
                     "Could not stream recording captions");
  return ASCIICHAT_OK;
}

asciichat_error_t caption_export_start(const char *video_path,
                                       const char *requested_sidecar, bool burn,
                                       const char *model_path,
                                       const char *language) {
  const bool stdout_video =
      strcmp(video_path, "-") == 0 || strcmp(video_path, "pipe:") == 0;
  if (requested_sidecar) {
    asciichat_error_t error = caption_export_preflight(
        video_path, requested_sidecar, recording.subtitle_path,
        sizeof(recording.subtitle_path));
    if (error != ASCIICHAT_OK)
      return error;
  } else if (!stdout_video && !caption_export_supported(video_path)) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "--captions with --render-file requires video output");
  }

  char model_file[PLATFORM_MAX_PATH_LENGTH];
  if (caption_model_resolve(model_path, false, model_file, sizeof(model_file),
                            keep_exporting, NULL) != 0)
    return SET_ERRNO(ERROR_MEDIA_INIT, "Could not resolve the subtitle model");
  recording.model = caption_whisper_load_file(model_file);
  if (!recording.model)
    return SET_ERRNO(ERROR_MEDIA_INIT, "Could not load subtitle model: %s",
                     model_file);

  asciichat_error_t error = ASCIICHAT_OK;
  AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
  AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
  if (swr_alloc_set_opts2(&recording.resampler, &mono, AV_SAMPLE_FMT_FLT,
                          CAPTION_SAMPLE_RATE, &stereo, AV_SAMPLE_FMT_FLT,
                          AUDIO_SAMPLE_RATE, 0, NULL) < 0 ||
      swr_init(recording.resampler) < 0)
    error = SET_ERRNO(ERROR_MEDIA_INIT,
                      "Could not initialize subtitle audio resampling");
  if (error == ASCIICHAT_OK && burn && stdout_video &&
      !prepare_temp(recording.staging_video, "asc-video"))
    error = SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                          "Could not stage the captioned MP4");
  if (error == ASCIICHAT_OK && burn) {
    if (prepare_temp(recording.word_path, "asc-cues"))
      recording.writer.word_file =
          platform_fopen("timed caption words", recording.word_path, "wb");
    if (!recording.writer.word_file)
      error = SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                            "Could not stage the timed caption words");
  }
  if (error == ASCIICHAT_OK && requested_sidecar) {
    recording.writer.file =
        platform_fopen("subtitle export", recording.subtitle_path, "wbx");
    if (!recording.writer.file)
      error =
          SET_ERRNO_SYS(ERROR_FILE_OPERATION, "Could not open subtitles: %s",
                        recording.subtitle_path);
  }
  if (error != ASCIICHAT_OK) {
    caption_export_close(video_path, false);
    return error;
  }

  recording.audio =
      SAFE_CALLOC(1, sizeof(*recording.audio), caption_export_audio_t *);
  SAFE_STRNCPY(recording.language, language, sizeof(recording.language));
  render_file_set_caption_export(record_samples, recording.staging_video[0]
                                                     ? recording.staging_video
                                                     : NULL);
  return ASCIICHAT_OK;
}

asciichat_error_t caption_export_close(const char *video_path, bool burn) {
  render_file_set_caption_export(NULL, NULL);
  bool ok = !recording.failed;
  if (ok && recording.audio)
    ok = transcribe_samples(NULL, 0) && write_cue(&recording.writer);
  if (recording.writer.word_file && fclose(recording.writer.word_file) != 0)
    ok = false;
  if (recording.writer.file) {
    if (fflush(recording.writer.file) != 0 ||
        platform_fsync(platform_fileno(recording.writer.file)) != 0)
      ok = false;
    if (fclose(recording.writer.file) != 0)
      ok = false;
  }
  swr_free(&recording.resampler);
  SAFE_FREE(recording.audio);
  if (recording.model)
    caption_whisper_free(recording.model);

  asciichat_error_t result = ASCIICHAT_OK;
  if (!ok)
    result = SET_ERRNO(ERROR_FILE_OPERATION,
                       "Could not finalize recording captions");
  else if (burn)
    result = caption_burn_recording(video_path, recording.staging_video,
                                    recording.word_path);
  if (recording.word_path[0])
    platform_delete_temp_file(recording.word_path);
  if (recording.staging_video[0])
    platform_delete_temp_file(recording.staging_video);
  memset(&recording, 0, sizeof(recording));
  return result;
}
