/* Private C ABI shared by libasciichat and the Rust crate. */
#include <ascii-chat/audio/processor.h>
#include <ascii-chat/common.h>
#include <ascii-chat/font.h>
#include <ascii-chat/media/render/renderer.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/options/options.h>
#include <ascii-chat/options/runtime.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/video/anim/digital_rain.h>
#include <ascii-chat/video/ascii/palette.h>
#include <ascii-chat/video/ascii/render/render.h>
#include <ascii-chat/video/ascii/rle.h>
#include <ascii-chat/video/ascii/zalgo.h>
#include <ascii-chat/video/rgba/color_filter.h>
#include <libplatform/font.h>
#include <libplatform/terminal.h>

#include <limits.h>

#include "../../lib/video/ascii/resize.h"
#include "../../src/common/session/frame_validation.h"

/* The viewport can sample beyond the capture limits without allowing a
 * resized RGB allocation of 4 GiB or larger. */
#define RUST_VIEWPORT_SAMPLE_WIDTH (16 * IMAGE_MAX_WIDTH)
#define RUST_VIEWPORT_SAMPLE_HEIGHT (16 * IMAGE_MAX_HEIGHT)

/* Keep the fixed-width fields in sync with rust/src/ffi.rs. */
typedef struct {
  int32_t cols, rows, renderer, color, mode, fit, filter, backend, zalgo;
  bool dither, stabilize, matrix;
} rust_render_options_t;

typedef struct {
  rust_render_options_t options;
  const char *palette;
  char custom_palette[257];
  image_t resize;
  outbuf_t text;
  ascii_stabilizer_t history;
  int source_width, source_height;
  digital_rain_t *rain;
  uint64_t rain_timestamp;
  char *expanded;
  char *rain_frame;
  char *decorated;
} rust_renderer_t;

ASCIICHAT_API rust_renderer_t *asciichat_rust_v1_new(void) {
  return SAFE_CALLOC(1, sizeof(rust_renderer_t), rust_renderer_t *);
}

ASCIICHAT_API void asciichat_rust_v1_destroy(rust_renderer_t *renderer) {
  if (!renderer)
    return;
  SAFE_FREE(renderer->resize.pixels);
  ascii_stabilizer_reset(&renderer->history);
  if (renderer->rain)
    digital_rain_destroy(renderer->rain);
  SAFE_FREE(renderer->expanded);
  SAFE_FREE(renderer->rain_frame);
  SAFE_FREE(renderer->text.buf);
  SAFE_FREE(renderer->decorated);
  SAFE_FREE(renderer);
}

static int sample_x(const rust_render_options_t *opts) {
  return opts->mode != RENDER_MODE_HALF_BLOCK &&
                 opts->renderer == ASCII_RENDERER_GLYPH
             ? 8
             : 1;
}

static int sample_y(const rust_render_options_t *opts) {
  return opts->mode == RENDER_MODE_HALF_BLOCK ? 2 : sample_x(opts);
}

ASCIICHAT_API int asciichat_rust_v1_configure(rust_renderer_t *renderer,
                                              const rust_render_options_t *opts,
                                              int builtin, const char *custom) {
  if (opts->cols <= 0 || opts->rows <= 0 ||
      opts->cols > RUST_VIEWPORT_SAMPLE_WIDTH / sample_x(opts) ||
      opts->rows > RUST_VIEWPORT_SAMPLE_HEIGHT / sample_y(opts))
    return ERROR_INVALID_PARAM;
  uint64_t bytes = (uint64_t)opts->cols * sample_x(opts) * opts->rows *
                   sample_y(opts) * sizeof(rgb_pixel_t);
  if (bytes > UINT32_MAX || bytes > PTRDIFF_MAX)
    return ERROR_INVALID_PARAM;

  const char *palette = custom;
  if (custom && !validate_palette_chars(custom, strlen(custom)))
    return ERROR_INVALID_PARAM;

  if (!custom && builtin != PALETTE_UNSET) {
    const palette_def_t *named = get_builtin_palette((palette_type_t)builtin);
    if (!named)
      return ERROR_INVALID_PARAM;
    palette =
        opts->renderer == ASCII_RENDERER_GLYPH
            ? ascii_palette_for_glyphs((palette_type_t)builtin, named->chars)
            : named->chars;
  }
  if (!palette && opts->renderer == ASCII_RENDERER_LUMINANCE)
    palette = PALETTE_CHARS_STANDARD;

  if (opts->mode != RENDER_MODE_HALF_BLOCK && palette &&
      !ascii_render_palette_supported((ascii_renderer_t)opts->renderer,
                                      palette))
    return ERROR_INVALID_PARAM;

  if (custom) {
    memcpy(renderer->custom_palette, custom, strlen(custom) + 1);
    palette = renderer->custom_palette;
  }
  renderer->palette = palette;
  if (renderer->rain &&
      (!opts->matrix || opts->cols != renderer->options.cols ||
       opts->rows != renderer->options.rows)) {
    digital_rain_destroy(renderer->rain);
    renderer->rain = NULL;
    renderer->rain_timestamp = 0;
  }
  renderer->options = *opts;
  if (opts->color == TERM_COLOR_AUTO) {
    const terminal_options_t terminal = {.color_mode = TERM_COLOR_AUTO};
    renderer->options.color =
        terminal_get_effective_color_mode(&terminal) == TERM_COLOR_NONE
            ? ASCII_COLOR_NONE
            : detect_terminal_capabilities(&terminal).color_level;
  }
  ascii_stabilizer_reset(&renderer->history);
  return ASCIICHAT_OK;
}

ASCIICHAT_API void asciichat_rust_v1_reset_history(rust_renderer_t *renderer) {
  ascii_stabilizer_reset(&renderer->history);
  if (renderer->rain)
    digital_rain_reset(renderer->rain);
  renderer->rain_timestamp = 0;
}

ASCIICHAT_API int asciichat_rust_v1_render(rust_renderer_t *renderer,
                                           const uint8_t *pixels, int width,
                                           int height, uint64_t timestamp,
                                           bool decorate, const char **text,
                                           size_t *length) {
  const rust_render_options_t *opts = &renderer->options;
  if (width <= 0 || height <= 0 || width > IMAGE_MAX_WIDTH ||
      height > IMAGE_MAX_HEIGHT)
    return ERROR_INVALID_PARAM;

  _Static_assert(sizeof(rgb_pixel_t) == 3, "RGB888 requires packed pixels");
  const image_t source = {width, height, (rgb_pixel_t *)pixels};
  const image_t *image = &source;
  const int target_w = opts->cols * sample_x(opts);
  const int target_h = opts->rows * sample_y(opts);
  if (opts->fit || opts->filter || width != target_w || height != target_h) {
    image_t *resized = &renderer->resize;
    const size_t bytes = (size_t)target_w * target_h * sizeof(rgb_pixel_t);
    if (resized->pixels && (resized->w != target_w || resized->h != target_h))
      SAFE_FREE(resized->pixels);
    if (!resized->pixels) {
      resized->pixels = ALLOC_MALLOC(bytes);
      if (!resized->pixels)
        return ERROR_MEMORY;
      resized->w = target_w;
      resized->h = target_h;
    }

    if (opts->fit == 1)
      memset(resized->pixels, 0, bytes);
    if (opts->fit)
      ascii_resize_viewport(&source, resized, opts->cols, opts->rows,
                            opts->fit == 1);
    else
      image_resize(&source, resized);
    image = resized;
    if (opts->filter &&
        apply_color_filter((uint8_t *)image->pixels, (uint32_t)image->w,
                           (uint32_t)image->h, (uint32_t)image->w * 3,
                           (color_filter_t)opts->filter,
                           (float)((double)timestamp / 1e9)) != 0)
      return ERROR_INVALID_STATE;
  }

  ascii_stabilizer_t *history = NULL;
  if (opts->stabilize) {
    history = &renderer->history;
    if (width != renderer->source_width || height != renderer->source_height)
      ascii_stabilizer_reset(history);
    int result = ascii_stabilizer_prepare(
        history, (size_t)opts->cols,
        (size_t)opts->rows * (opts->mode == RENDER_MODE_HALF_BLOCK ? 2u : 1u),
        0);
    if (result != ASCIICHAT_OK)
      return result;
    renderer->source_width = width;
    renderer->source_height = height;
    history->elapsed_ns =
        history->last_timestamp_ns && timestamp >= history->last_timestamp_ns
            ? timestamp - history->last_timestamp_ns
            : UINT64_MAX;
    history->last_timestamp_ns = timestamp;
  }

  const simd_cells_t *backend =
      opts->backend ? &simd_cells_scalar : simd_cells_backend();
  const ascii_render_options_t render = {
      .kind = (ascii_renderer_t)opts->renderer,
      .color = (ascii_color_t)opts->color,
      .palette = renderer->palette,
      .backend = backend,
      .background = opts->mode == RENDER_MODE_BACKGROUND,
      .dither = opts->dither,
  };
  ascii_stabilizer_t *prior_history = ascii_stabilizer_set_target(history);
  outbuf_t *prior_output = ascii_render_set_output_target(&renderer->text);
  const char *frame = opts->mode == RENDER_MODE_HALF_BLOCK
                          ? ascii_render_halfblocks(
                                (const uint8_t *)image->pixels, image->w,
                                image->h, image->w * 3, render.color, backend)
                          : ascii_render_image(image, &render);
  ascii_render_set_output_target(prior_output);
  ascii_stabilizer_set_target(prior_history);
  if (!frame)
    return ERROR_INVALID_STATE;

  SAFE_FREE(renderer->decorated);
  SAFE_FREE(renderer->rain_frame);
  SAFE_FREE(renderer->expanded);
  *length = renderer->text.len;
  /* Monochrome text is often consumed as a grid of glyphs. Rain also needs
   * every cell so it can apply the effect at the correct positions. */
  if ((opts->matrix || (decorate && render.color == ASCII_COLOR_NONE)) &&
      memchr(frame, '\x1b', *length)) {
    renderer->expanded = ansi_expand_rle(frame, *length);
    if (!renderer->expanded)
      return ERROR_MEMORY;
    frame = renderer->expanded;
    *length = strlen(frame);
  }
  *text = frame;
  if (opts->matrix) {
    if (!renderer->rain)
      renderer->rain = digital_rain_init(opts->cols, opts->rows);
    if (!renderer->rain)
      return ERROR_MEMORY;
    float delta =
        renderer->rain_timestamp
            ? (float)((double)(timestamp - renderer->rain_timestamp) / 1e9)
            : 0.0f;
    renderer->rain_timestamp = timestamp;
    digital_rain_set_color_from_filter(renderer->rain,
                                       (color_filter_t)opts->filter);
    renderer->rain_frame = digital_rain_apply(renderer->rain, frame, delta);
    if (!renderer->rain_frame)
      return ERROR_INVALID_STATE;
    *text = renderer->rain_frame;
    *length = strlen(*text);
  }
  if (decorate && opts->zalgo) {
    int result = zalgo_apply_animated(*text, *length, opts->zalgo,
                                      UI_CONTROLLER_MAX_FRAME_BYTES, timestamp,
                                      &renderer->decorated);
    if (result != ASCIICHAT_OK)
      return result;
    *text = renderer->decorated;
    *length = strlen(*text);
  }
  return ASCIICHAT_OK;
}

ASCIICHAT_API int asciichat_rust_v1_raster_new(int cols, int rows,
                                               double points, int theme,
                                               const char *font,
                                               const uint8_t *data, size_t size,
                                               terminal_renderer_t **out) {
  if (!(points >= 0.0 && points < (double)(LONG_MAX / 64)))
    return ERROR_INVALID_PARAM;
  if (theme == TERM_RENDERER_THEME_AUTO)
    theme = terminal_has_dark_background() ? TERM_RENDERER_THEME_DARK
                                           : TERM_RENDERER_THEME_LIGHT;
  term_renderer_config_t config = {
      .cols = cols,
      .rows = rows,
      .font_size_pt = points == 0.0 ? 12.0 : points,
      .theme = (term_renderer_theme_t)theme,
      .font_data = data,
      .font_data_size = size,
  };
  if (!data &&
      (strcmp(font, "default") == 0 || strcmp(font, "DejaVu Sans Mono") == 0)) {
    config.font_data = g_font_default;
    config.font_data_size = g_font_default_size;
  } else if (!data &&
             (strcmp(font, "matrix") == 0 || strcmp(font, "Matrix") == 0)) {
    SAFE_STRNCPY(config.font_spec, "Matrix", sizeof(config.font_spec));
    config.font_data = g_font_matrix_resurrected;
    config.font_data_size = g_font_matrix_resurrected_size;
  } else if (!data) {
    int result = platform_font_resolve(
        font, config.font_spec, sizeof(config.font_spec), &config.font_is_path,
        &config.font_data, &config.font_data_size);
    if (result != ASCIICHAT_OK)
      return result;
  }
  return term_renderer_create(&config, out);
}

ASCIICHAT_API int asciichat_rust_v1_raster_feed(terminal_renderer_t *raster,
                                                const char *text, size_t length,
                                                int zalgo, const uint8_t **rgba,
                                                int *width, int *height,
                                                int *stride) {
  int result = term_renderer_set_zalgo(raster, zalgo);
  if (result == ASCIICHAT_OK)
    result = term_renderer_feed(raster, text, length);
  if (result != ASCIICHAT_OK)
    return result;
  *rgba = term_renderer_pixels(raster);
  *width = term_renderer_width_px(raster);
  *height = term_renderer_height_px(raster);
  *stride = term_renderer_pitch(raster);
  return ASCIICHAT_OK;
}

ASCIICHAT_API void
asciichat_rust_v1_raster_destroy(terminal_renderer_t *raster) {
  term_renderer_destroy(raster);
}

ASCIICHAT_API const char *asciichat_rust_v1_palette_chars(int preset,
                                                          bool glyph) {
  const palette_def_t *palette = get_builtin_palette((palette_type_t)preset);
  if (!palette)
    return NULL;
  return glyph
             ? ascii_palette_for_glyphs((palette_type_t)preset, palette->chars)
             : palette->chars;
}

ASCIICHAT_API int
asciichat_rust_v1_audio_processor_new(int sample_rate, int channels,
                                      bool bypass, audio_processor_t **out) {
  audio_processor_config_t config = audio_processor_default_config(sample_rate);
  config.channels = channels;
  if (bypass) {
    config.spectral_enabled = false;
    config.rnnoise_enabled = false;
    config.flags = (audio_processor_flags_t){0};
  }
  return audio_processor_create(&config, out);
}

ASCIICHAT_API int asciichat_rust_v1_validate_frame(
    const char *text, size_t length, uint32_t width, uint32_t height,
    uint32_t checksum, const void *metadata, size_t metadata_length) {
  if (asciichat_crc32(text, length) != checksum)
    return ERROR_INVALID_FRAME;
  if (!metadata_length)
    return session_frame_validate(text, length, width, height);

  acip_render_settings_t settings;
  uint32_t effects = 0;
  size_t consumed = 0;
  asciichat_error_t result = frame_render_contract_decode(
      metadata, metadata_length, &settings, &effects, &consumed);
  if (result != ASCIICHAT_OK)
    return result;
  if (consumed != metadata_length)
    return ERROR_INVALID_FRAME;
  return session_frame_validate_contract(text, length, width, height, &settings,
                                         effects);
}

ASCIICHAT_API void asciichat_rust_v1_text_free(char *text) { SAFE_FREE(text); }

ASCIICHAT_API bool asciichat_rust_v1_fps_counter(void) {
  return GET_OPTION(fps_counter);
}

ASCIICHAT_API double asciichat_rust_v1_speaker_volume(void) {
  return GET_OPTION(speakers_volume);
}

ASCIICHAT_API char *asciichat_rust_v1_options_values(void) {
  return options_values_json(options_get(), false);
}
