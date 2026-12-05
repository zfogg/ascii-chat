#include <ascii-chat/common.h>
#include <ascii-chat/video/ascii/render/render.h>
#include "glyph.h"
#include "luminance.h"
#include <ascii-chat/video/ascii/render/common.h>
#include <ascii-chat/video/terminal/ansi.h>

char *ascii_render_image(const image_t *image, const ascii_render_options_t *options) {
  if (!options) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Missing ASCII rendering options");
    return NULL;
  }
  const simd_cells_t *backend = options->backend ? options->backend : simd_cells_backend();
  switch (options->kind) {
  case ASCII_RENDERER_LUMINANCE:
    return ascii_luminance_render(image, options->palette, options->color, options->background, options->dither, backend);
  case ASCII_RENDERER_GLYPH:
    return ascii_glyph_render(image, options->color, backend, options->palette, options->background);
  }
  SET_ERRNO(ERROR_INVALID_PARAM, "Unknown ASCII renderer");
  return NULL;
}

bool ascii_render_palette_supported(ascii_renderer_t kind, const char *palette) {
  if (kind == ASCII_RENDERER_GLYPH)
    return ascii_glyph_palette_supported_impl(palette);
  return kind == ASCII_RENDERER_LUMINANCE && palette && *palette;
}

char *ascii_render(const image_t *image, const char *palette, ascii_color_t color, bool background, bool dither, const simd_cells_t *ops) {
  if (!ops) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Missing ASCII rendering backend");
    return NULL;
  }
  const ascii_render_options_t options = {.kind = ASCII_RENDERER_LUMINANCE, .color = color, .palette = palette, .backend = ops, .background = background, .dither = dither};
  return ascii_render_image(image, &options);
}

char *ascii_render_halfblocks(const uint8_t *rgb, int width, int height, int stride, ascii_color_t color, const simd_cells_t *ops) {
  return ascii_luminance_halfblocks(rgb, width, height, stride, color, ops);
}

static uint32_t braille_color(const unsigned rgb[3], unsigned count, ascii_color_t mode) {
  uint8_t r = (uint8_t)(rgb[0] / count);
  uint8_t g = (uint8_t)(rgb[1] / count);
  uint8_t b = (uint8_t)(rgb[2] / count);
  if (mode == ASCII_COLOR_16)
    return rgb_to_16color(r, g, b);
  if (mode == ASCII_COLOR_256)
    return rgb_to_256color(r, g, b);
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

char *ascii_render_braille(const image_t *image, ascii_color_t color, terminal_render_mode_t mode, const simd_cells_t *ops) {
  if (!image || !image->pixels || image->w < 2 || image->h < 4 || image->w % 2 || image->h % 4 || !ops ||
      color < ASCII_COLOR_NONE || color > ASCII_COLOR_TRUE) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Braille rendering requires complete 2x4 pixel cells and a valid color mode");
    return NULL;
  }

  image_t cells = {.w = image->w / 2, .h = image->h / 4, .pixels = image->pixels};
  ascii_frame_t frame;
  if (ascii_frame_init(&frame, &cells, " ") != ASCIICHAT_OK)
    return NULL;

  // The fourth row is dots 7 and 8. The first three rows are column-major.
  static const uint8_t dots[8] = {1, 8, 2, 16, 4, 32, 64, 128};
  static const uint8_t tone_thresholds[8] = {16, 144, 208, 80, 112, 240, 176, 48};
  for (size_t y = 0; y < (size_t)cells.h; ++y) {
    for (size_t x = 0; x < frame.width; ++x) {
      rgb_pixel_t samples[8];
      unsigned luma[8], min = 255, max = 0, total = 0;
      for (size_t row = 0; row < 4; ++row) {
        const rgb_pixel_t *source = image->pixels + (y * 4 + row) * (size_t)image->w + x * 2;
        for (size_t col = 0; col < 2; ++col) {
          size_t i = row * 2 + col;
          rgb_pixel_t p = samples[i] = source[col];
          unsigned value = (77u * p.r + 150u * p.g + 29u * p.b) >> 8;
          luma[i] = value;
          total += value;
          if (value < min)
            min = value;
          if (value > max)
            max = value;
        }
      }

      unsigned pattern = 0, counts[2] = {0}, sums[2][3] = {{0}};
      ascii_temporal_cell_t *history = frame.stabilizer ? &frame.stabilizer->cells[y * frame.width + x] : NULL;
      unsigned char previous_bytes[sizeof(uint32_t)] = {0};
      if (history && history->valid)
        memcpy(previous_bytes, &history->glyph, sizeof(previous_bytes));
      unsigned previous_dots = ((previous_bytes[1] & 3u) << 6) | (previous_bytes[2] & 63u);
      for (size_t i = 0; i < 8; ++i) {
        // Local contrast preserves edges. Ordered thresholds retain tone in flat areas.
        int threshold = max - min >= 32 ? (int)((max + min + 1) / 2) : tone_thresholds[i];
        if (history && history->valid && max - min >= 32)
          threshold += previous_dots & dots[i] ? -4 : 4;
        bool lit = (int)luma[i] >= threshold;
        if (lit)
          pattern |= dots[i];
        ++counts[lit];
        sums[lit][0] += samples[i].r;
        sums[lit][1] += samples[i].g;
        sums[lit][2] += samples[i].b;
      }

      unsigned char utf8[4] = {0xe2, (unsigned char)(0xa0u | (pattern >> 6)), (unsigned char)(0x80u | (pattern & 63u)), 0};
      memcpy(&frame.glyph[x], utf8, sizeof(utf8));
      if (history) {
        history->glyph = frame.glyph[x];
        history->valid = true;
      }

      frame.fg[x] = frame.bg[x] = UINT32_MAX;
      if (color == ASCII_COLOR_NONE)
        continue;
      unsigned average[3] = {sums[0][0] + sums[1][0], sums[0][1] + sums[1][1], sums[0][2] + sums[1][2]};
      for (size_t channel = 0; channel < 3; ++channel) {
        if (counts[0] == 0)
          sums[0][channel] = sums[1][channel];
        if (counts[1] == 0)
          sums[1][channel] = sums[0][channel];
      }
      if (mode == RENDER_MODE_BACKGROUND) {
        frame.bg[x] = braille_color(average, 8, color);
        frame.fg[x] = ascii_background_contrast(color, frame.bg[x], (uint8_t)(total / 8));
      } else {
        frame.fg[x] = braille_color(sums[1], counts[1] ? counts[1] : 8, color);
        if (mode == RENDER_MODE_HALF_BLOCK)
          frame.bg[x] = braille_color(sums[0], counts[0] ? counts[0] : 8, color);
      }
    }
    ascii_emit_prepared_row(&frame.output, color, ops, frame.glyph, frame.fg, frame.bg, frame.width);
    emit_row_end(&frame.output, color != ASCII_COLOR_NONE, y + 1 < (size_t)cells.h);
  }
  return ascii_frame_finish(&frame);
}
