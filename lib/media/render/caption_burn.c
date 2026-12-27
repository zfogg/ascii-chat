/** @file Paint the recorder's timed subtitles with the native terminal
 * renderer. */
#include <ascii-chat/audio/captions/rollup.h>

#include <ascii-chat/audio/limits.h>
#include <ascii-chat/common.h>
#include <ascii-chat/font.h>
#include <ascii-chat/media/ffmpeg_decoder.h>
#include <ascii-chat/media/ffmpeg_encoder.h>
#include <ascii-chat/media/render/renderer.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/util/utf8.h>
#include <ascii-chat/video/rgba/image.h>
#include <libavutil/random_seed.h>
#include <libplatform/filesystem.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#define BURN_COLS (CAPTION_ROLLUP_COLS + 2)

static asciichat_error_t paint_caption_rows(terminal_renderer_t *renderer,
                                            const caption_rollup_t *layout) {
  char ansi[768];
  size_t used = 0;
  for (int row = 0; row < CAPTION_ROLLUP_ROWS; ++row) {
    const char *text = layout->rows[row];
    const int cells = utf8_display_width(text);
    const int written = safe_snprintf(ansi + used, sizeof(ansi) - used,
                                      "\033[%d;1H\033[97;40m %s%*s", row + 1,
                                      text, BURN_COLS - cells - 1, "");
    if (written < 0 || (size_t)written >= sizeof(ansi) - used)
      return SET_ERRNO(ERROR_INVALID_PARAM,
                       "Subtitle did not fit the renderer");
    used += (size_t)written;
  }
  return term_renderer_feed(renderer, ansi, used);
}

static void composite_caption(uint8_t *rgba, const image_t *image,
                              terminal_renderer_t *renderer) {
  const size_t count = (size_t)image->w * (size_t)image->h;
  for (size_t i = 0; i < count; ++i) {
    const rgb_pixel_t pixel = image->pixels[i];
    rgba[4 * i] = pixel.r;
    rgba[4 * i + 1] = pixel.g;
    rgba[4 * i + 2] = pixel.b;
    rgba[4 * i + 3] = 255;
  }
  if (!renderer)
    return;
  const int width = term_renderer_width_px(renderer);
  const int height = term_renderer_height_px(renderer);
  const int x = (image->w - width) / 2;
  const int y = image->h - height - (image->h / 24);
  const uint8_t *pixels = term_renderer_pixels(renderer);
  const size_t pitch = (size_t)term_renderer_pitch(renderer);
  for (int row = 0; row < height; ++row)
    memcpy(rgba + 4 * ((size_t)(y + row) * (size_t)image->w + (size_t)x),
           pixels + (size_t)row * pitch, (size_t)width * 4);
}

static asciichat_error_t create_cue_renderer(int width, int height,
                                             terminal_renderer_t **renderer) {
  term_renderer_config_t config = {
      .cols = BURN_COLS,
      .rows = CAPTION_ROLLUP_ROWS,
      .font_size_pt = fmin(14.0, fmin(width / 61.0, height / 8.0)),
      .theme = TERM_RENDERER_THEME_DARK,
      .font_data = g_font_default,
      .font_data_size = g_font_default_size,
  };
  asciichat_error_t error = term_renderer_create(&config, renderer);
  if (error == ASCIICHAT_OK &&
      (term_renderer_width_px(*renderer) > width ||
       term_renderer_height_px(*renderer) > height - height / 24))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Recording is too small to render captions");
  return error;
}

static asciichat_error_t burn_frames(const char *source, const char *output,
                                     FILE *words) {
  ffmpeg_decoder_t *video = ffmpeg_decoder_create(source);
  ffmpeg_decoder_t *audio = ffmpeg_decoder_create(source);
  terminal_renderer_t *renderer = NULL;
  ffmpeg_encoder_t *encoder = NULL;
  uint8_t *rgba = NULL;
  asciichat_error_t error = ASCIICHAT_OK;
  int width = 0, height = 0;
  if (!video || !audio || !ffmpeg_decoder_has_video(video)) {
    error = SET_ERRNO(ERROR_MEDIA_INIT,
                      "Could not open recording for caption rendering");
    goto done;
  }
  error = ffmpeg_decoder_get_video_dimensions(video, &width, &height);
  if (error != ASCIICHAT_OK)
    goto done;
  const int fps = (int)lround(ffmpeg_decoder_get_video_nominal_fps(video));
  if (fps < 1 || width < 1 || height < 1) {
    error = SET_ERRNO(ERROR_MEDIA_INIT,
                      "Invalid recording dimensions or frame rate");
    goto done;
  }
  error = ffmpeg_decoder_start_prefetch(video);
  if (error != ASCIICHAT_OK)
    goto done;
  caption_rollup_t layout;
  caption_rollup_init(&layout, words, CAPTION_ROLLUP_COLS);
  if (layout.has_next) {
    error = create_cue_renderer(width, height, &renderer);
    if (error != ASCIICHAT_OK)
      goto done;
  }
  error = ffmpeg_encoder_create(output, width, height, fps, &encoder);
  if (error != ASCIICHAT_OK)
    goto done;
  ffmpeg_encoder_set_live_timing(encoder);
  rgba = SAFE_MALLOC((size_t)width * (size_t)height * 4, uint8_t *);
  float samples[4096];
  uint64_t audio_written = 0;
  uint64_t frame_index = 0;
  uint64_t previous_tick = 0;
  double first_seconds = 0;
  bool audio_available = ffmpeg_decoder_has_audio(audio);
  for (;;) {
    image_t *frame = NULL;
    asciichat_error_context_t failure;
    const ffmpeg_frame_status_t status =
        ffmpeg_decoder_poll_video(video, &frame, &failure);
    if (status == FFMPEG_FRAME_WAITING) {
      platform_sleep_ms(1);
      continue;
    }
    if (status == FFMPEG_FRAME_EOF)
      break;
    if (status == FFMPEG_FRAME_FAILED) {
      errno_import(&failure);
      error = failure.code ? failure.code : ERROR_MEDIA_INIT;
      break;
    }
    double seconds = ffmpeg_decoder_get_video_position(video);
    if (seconds < 0)
      seconds = (double)frame_index / fps;
    if (!frame_index)
      first_seconds = seconds;
    const uint64_t tick =
        (uint64_t)llround(fmax(0.0, seconds - first_seconds) * fps);
    if (frame_index && tick <= previous_tick)
      continue;
    previous_tick = tick;
    seconds = (double)tick / fps;
    const uint64_t ms = (uint64_t)llround(seconds * 1000);
    const bool changed = caption_rollup_advance(&layout, ms);
    const bool visible = layout.rows[0][0] != '\0';
    if (layout.read_failed)
      error =
          SET_ERRNO(ERROR_FILE_OPERATION, "Could not read timed caption words");
    if (error == ASCIICHAT_OK && visible && changed)
      error = paint_caption_rows(renderer, &layout);
    if (error == ASCIICHAT_OK && (frame->w != width || frame->h != height))
      error =
          SET_ERRNO(ERROR_MEDIA_INIT,
                    "Recording dimensions changed during caption rendering");
    if (error == ASCIICHAT_OK) {
      composite_caption(rgba, frame, visible ? renderer : NULL);
      // The encoder floors the timestamp to a frame slot.
      const uint64_t nanoseconds = (tick * 1000000000ULL + fps - 1) / fps;
      error = ffmpeg_encoder_write_frame(encoder, rgba, width * 4,
                                         1000000000ULL + nanoseconds);
    }
    if (error != ASCIICHAT_OK)
      break;
    ++frame_index;

    const uint64_t target =
        (uint64_t)llround((seconds + 1.0 / fps) * AUDIO_SAMPLE_RATE) *
        AUDIO_CHANNELS;
    while (audio_available && audio_written < target) {
      const size_t capacity = sizeof(samples) / sizeof(*samples);
      const uint64_t remaining = target - audio_written;
      const size_t count = ffmpeg_decoder_read_audio_samples(
          audio, samples, remaining < capacity ? (size_t)remaining : capacity);
      if (!count) {
        audio_available = false;
        break;
      }
      error = ffmpeg_encoder_write_audio(encoder, samples, (int)count);
      if (error != ASCIICHAT_OK)
        break;
      audio_written += count;
    }
    if (error != ASCIICHAT_OK)
      break;
  }
  if (error == ASCIICHAT_OK && (!frame_index || !ffmpeg_decoder_at_end(video)))
    error =
        SET_ERRNO(ERROR_MEDIA_INIT, "Could not read the complete recording");

done:
  if (encoder) {
    const asciichat_error_t final = ffmpeg_encoder_destroy(encoder);
    if (error == ASCIICHAT_OK)
      error = final;
  }
  if (renderer)
    term_renderer_destroy(renderer);
  if (audio)
    ffmpeg_decoder_destroy(audio);
  if (video)
    ffmpeg_decoder_destroy(video);
  SAFE_FREE(rgba);
  return error;
}

asciichat_error_t caption_burn_recording(const char *output,
                                         const char *staging,
                                         const char *words) {
  FILE *cues = platform_fopen("timed caption words", words, "rb");
  if (!cues)
    return SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                         "Could not read recorded captions");
  if (staging[0]) {
    const asciichat_error_t error = burn_frames(staging, "-", cues);
    fclose(cues);
    return error;
  }

  char temporary[PLATFORM_MAX_PATH_LENGTH];
  const char *extension = strrchr(output, '.');
  const int length =
      safe_snprintf(temporary, sizeof(temporary), "%.*s.%08x.caption%s",
                    (int)(extension - output), output,
                    (unsigned)av_get_random_seed(), extension);
  if (length < 0 || (size_t)length >= sizeof(temporary)) {
    fclose(cues);
    return SET_ERRNO(ERROR_INVALID_PARAM, "Captioned video path is too long");
  }
  FILE *reserved = platform_fopen("caption video", temporary, "wbx");
  if (!reserved) {
    fclose(cues);
    return SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                         "Could not stage captioned video");
  }
  fclose(reserved);
  const char *source = output;
  asciichat_error_t error = burn_frames(source, temporary, cues);
  fclose(cues);
  if (error == ASCIICHAT_OK && platform_replace_file(temporary, output) != 0)
    error = SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                          "Could not replace recording with captioned video");
  if (error != ASCIICHAT_OK)
    platform_unlink(temporary);
  return error;
}
