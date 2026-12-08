/**
 * @file
 * @brief Offline Whisper transcription of the muxed recording mix.
 */
#include "caption_export.h"
#include "caption_model.h"

#include <ascii-chat/audio/caption_stream.h>
#include <ascii-chat/audio/caption_whisper.h>
#include <ascii-chat/audio/limits.h>
#include <ascii-chat/common.h>
#include <ascii-chat/media/ffmpeg_decoder.h>
#include <libavutil/channel_layout.h>
#include <libavutil/random_seed.h>
#include <libplatform/filesystem.h>
#include <libswresample/swresample.h>
#include <uv.h>

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define EXPORT_STEP (10 * CAPTION_SAMPLE_RATE)
#define EXPORT_OVERLAP (2 * CAPTION_SAMPLE_RATE)
#define EXPORT_WINDOW (EXPORT_STEP + EXPORT_OVERLAP)
#define EXPORT_INPUT_FRAMES (AUDIO_SAMPLE_RATE / 10)
#define CUE_MAX_BYTES 168

typedef struct {
  FILE *file;
  char text[CUE_MAX_BYTES];
  size_t length;
  size_t index;
  uint64_t start;
  uint64_t end;
  uint64_t previous_end;
} subtitle_writer_t;

typedef struct {
  float pcm[EXPORT_WINDOW];
  float input[EXPORT_INPUT_FRAMES * AUDIO_CHANNELS];
  caption_unit_t units[CAPTION_MAX_UNITS];
  caption_agreement_t agreement;
  uint64_t window_start;
  size_t filled;
} caption_export_audio_t;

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
              end, writer->text) < 0)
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
  memcpy(writer->text + writer->length, text, bytes);
  writer->length += bytes;
  writer->text[writer->length] = '\0';
  if (unit->end_ms > writer->end)
    writer->end = unit->end_ms;
  if (writer->end == writer->start)
    ++writer->end;
  return true;
}

static bool decode_window(caption_export_audio_t *audio,
                          struct whisper_context *model, const char *language,
                          subtitle_writer_t *writer, bool final) {
  float power = 0.0f;
  for (size_t i = 0; i < audio->filled; ++i)
    power += audio->pcm[i] * audio->pcm[i];
  if (power < (float)audio->filled * 0.000001f)
    return true;

  const uint64_t start_ms = audio->window_start / (CAPTION_SAMPLE_RATE / 1000);
  const uint64_t end_ms =
      (audio->window_start + audio->filled) / (CAPTION_SAMPLE_RATE / 1000);
  const uint64_t cutoff = start_ms + (EXPORT_STEP + EXPORT_OVERLAP / 2) /
                                         (CAPTION_SAMPLE_RATE / 1000);
  int decoded = caption_whisper_decode(model, audio->pcm, audio->filled,
                                       start_ms, language, 4, audio->units);
  if (decoded < 0)
    return false;
  while (!final && decoded > 0 && audio->units[decoded - 1].start_ms >= cutoff)
    --decoded;

  caption_range_t range = caption_agreement_update(
      &audio->agreement, audio->units, (size_t)decoded, end_ms, true);
  for (size_t i = range.first; i < range.first + range.count; ++i)
    if (!add_cue_unit(writer, &audio->units[i]))
      return false;
  return true;
}

static bool transcribe(ffmpeg_decoder_t *decoder, struct whisper_context *model,
                       const char *language, subtitle_writer_t *writer) {
  caption_export_audio_t *audio =
      SAFE_CALLOC(1, sizeof(*audio), caption_export_audio_t *);
  SwrContext *resampler = NULL;
  AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
  AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
  bool ok = swr_alloc_set_opts2(&resampler, &mono, AV_SAMPLE_FMT_FLT,
                                CAPTION_SAMPLE_RATE, &stereo, AV_SAMPLE_FMT_FLT,
                                AUDIO_SAMPLE_RATE, 0, NULL) >= 0 &&
            swr_init(resampler) >= 0;
  bool eof = false;
  while (ok) {
    const size_t room = EXPORT_WINDOW - audio->filled;
    const size_t frames = room * (AUDIO_SAMPLE_RATE / CAPTION_SAMPLE_RATE);
    const size_t available =
        frames < EXPORT_INPUT_FRAMES ? frames : EXPORT_INPUT_FRAMES;
    const size_t count =
        eof ? 0
            : ffmpeg_decoder_read_audio_samples(decoder, audio->input,
                                                available * AUDIO_CHANNELS);
    if (count == 0 && !eof) {
      eof = ffmpeg_decoder_at_end(decoder);
      if (!eof) {
        ok = false;
        break;
      }
    }
    const uint8_t *in = (const uint8_t *)audio->input;
    uint8_t *out = (uint8_t *)(audio->pcm + audio->filled);
    const int received =
        swr_convert(resampler, &out, (int)room, count ? &in : NULL,
                    (int)(count / AUDIO_CHANNELS));
    if (received < 0) {
      ok = false;
      break;
    }
    audio->filled += (size_t)received;
    if (audio->filled == EXPORT_WINDOW) {
      ok = decode_window(audio, model, language, writer, false);
      memmove(audio->pcm, audio->pcm + EXPORT_STEP,
              EXPORT_OVERLAP * sizeof(float));
      audio->filled = EXPORT_OVERLAP;
      audio->window_start += EXPORT_STEP;
    } else if (eof && received == 0) {
      ok = (audio->filled == 0 ||
            decode_window(audio, model, language, writer, true)) &&
           write_cue(writer);
      break;
    }
  }
  swr_free(&resampler);
  SAFE_FREE(audio);
  return ok;
}

static int keep_exporting(void *context) {
  (void)context;
  // The session can end via Ctrl+C. Export starts after the video is finalized.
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
                     "--render-captions requires a subtitle path when "
                     "--render-file writes to stdout");
  if (!stdout_video && !caption_export_supported(video_path))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "--render-captions requires --render-file video output");
  if (strcmp(requested_path, "-") == 0 ||
      strcmp(requested_path, "pipe:") == 0 || strstr(requested_path, "://"))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "--render-captions requires a local subtitle path");
  if (requested_path[0] && strcmp(requested_path, video_path) == 0)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Video and subtitles require different output paths");

  int size;
  if (requested_path[0]) {
    size = safe_snprintf(sidecar, capacity, "%s", requested_path);
  } else {
    const char *ext = strrchr(video_path, '.');
    size = safe_snprintf(sidecar, capacity, "%.*s.srt",
                         (int)(ext - video_path), video_path);
  }
  if (size < 0 || (size_t)size >= capacity)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Subtitle output path is too long");
  return check_sidecar_destination(sidecar);
}

asciichat_error_t caption_export_recording(const char *video_path,
                                           const char *sidecar,
                                           const char *model_path,
                                           const char *language) {
  char temporary[PLATFORM_MAX_PATH_LENGTH];
  asciichat_error_t check = check_sidecar_destination(sidecar);
  if (check != ASCIICHAT_OK)
    return check;
  int size = safe_snprintf(temporary, sizeof(temporary), "%s.%08x.part",
                           sidecar, (unsigned)av_get_random_seed());
  if (size < 0 || (size_t)size >= sizeof(temporary))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Staging subtitle path is too long");

  char model_file[PLATFORM_MAX_PATH_LENGTH];
  if (caption_model_resolve(model_path, false, model_file, sizeof(model_file),
                            keep_exporting, NULL) != 0)
    return SET_ERRNO(ERROR_MEDIA_INIT, "Could not resolve the subtitle model");
  struct whisper_context *model = caption_whisper_load_file(model_file);
  if (!model)
    return SET_ERRNO(ERROR_MEDIA_INIT, "Could not load subtitle model: %s",
                     model_file);

  ffmpeg_decoder_t *decoder = ffmpeg_decoder_create(video_path);
  if (!decoder || !ffmpeg_decoder_has_audio(decoder)) {
    if (decoder)
      ffmpeg_decoder_destroy(decoder);
    caption_whisper_free(model);
    return SET_ERRNO(ERROR_MEDIA_INIT, "Recording has no usable audio: %s",
                     video_path);
  }

  subtitle_writer_t writer = {
      .file = platform_fopen("subtitle export", temporary, "wbx")};
  bool ok = false;
  if (writer.file) {
    ok = transcribe(decoder, model, language, &writer);
    if (fclose(writer.file) != 0)
      ok = false;
    if (ok) {
      uv_fs_t request;
      ok = uv_fs_link(NULL, &request, temporary, sidecar, NULL) == 0;
      uv_fs_req_cleanup(&request);
    }
    platform_unlink(temporary);
  }
  ffmpeg_decoder_destroy(decoder);
  caption_whisper_free(model);
  if (!ok)
    return SET_ERRNO(ERROR_FILE_OPERATION, "Could not write subtitles: %s",
                     sidecar);
  return ASCIICHAT_OK;
}
