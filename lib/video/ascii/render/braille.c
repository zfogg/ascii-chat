#include <ascii-chat/common.h>
#include <ascii-chat/video/ascii/palette.h>
#include <ascii-chat/video/ascii/render/common.h>
#include <ascii-chat/video/terminal/ansi.h>

#include <ascii-chat/video/ascii/render/braille.h>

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

/* In one-dimensional two-cluster least squares, the optimal clusters are
 * contiguous in sorted order. Test every distinct split of the eight values. */
static int braille_contrast_threshold(const unsigned luma[8], unsigned total) {
  unsigned sorted[8];
  for (size_t i = 0; i < 8; ++i) {
    size_t slot = i;
    while (slot > 0 && sorted[slot - 1] > luma[i]) {
      sorted[slot] = sorted[slot - 1];
      --slot;
    }
    sorted[slot] = luma[i];
  }

  unsigned low_sum = 0;
  uint64_t best_score = 0;
  unsigned best_weight = 1;
  int best = 128;
  for (unsigned count = 1; count < 8; ++count) {
    low_sum += sorted[count - 1];
    if (sorted[count - 1] == sorted[count])
      continue;
    uint64_t difference = total * count - low_sum * 8;
    uint64_t score = difference * difference;
    unsigned weight = count * (8 - count);
    if (score * best_weight > best_score * weight) {
      best_score = score;
      best_weight = weight;
      best = (int)((sorted[count - 1] + sorted[count] + 1) / 2);
    }
  }
  return best;
}

char *ascii_braille_render(const image_t *image, ascii_color_t color, terminal_render_mode_t mode, const simd_cells_t *ops) {
  if (!image || !image->pixels || image->w < 2 || image->h < 4 || image->w % 2 || image->h % 4 || !ops || color < ASCII_COLOR_NONE || color > ASCII_COLOR_TRUE) {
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
  const char *patterns = get_builtin_palette(PALETTE_BRAILLE)->chars;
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

      const bool edge = max - min >= 32;
      const int split = edge ? braille_contrast_threshold(luma, total) : 0;
      unsigned pattern = 0, counts[2] = {0}, sums[2][3] = {{0}};
      ascii_temporal_cell_t *history = frame.stabilizer ? &frame.stabilizer->cells[y * frame.width + x] : NULL;
      unsigned char previous_bytes[sizeof(uint32_t)] = {0};
      if (history && history->valid)
        memcpy(previous_bytes, &history->glyph, sizeof(previous_bytes));
      unsigned previous_dots = ((previous_bytes[1] & 3u) << 6) | (previous_bytes[2] & 63u);
      for (size_t i = 0; i < 8; ++i) {
        // Local contrast preserves edges. Ordered thresholds retain tone in flat areas.
        int threshold = edge ? split : tone_thresholds[i];
        if (history && history->valid && edge)
          threshold += previous_dots & dots[i] ? -4 : 4;
        bool lit = (int)luma[i] >= threshold;
        if (lit)
          pattern |= dots[i];
        ++counts[lit];
        sums[lit][0] += samples[i].r;
        sums[lit][1] += samples[i].g;
        sums[lit][2] += samples[i].b;
      }

      frame.glyph[x] = 0;
      memcpy(&frame.glyph[x], patterns + pattern * 3, 3);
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
