/**
 * @file
 * @ingroup video
 */

/**
 * @weakgroup video
 * @{
 */

/* Archived experiment: the standalone spatial Braille renderer is not built
 * into ascii-chat. The Braille palette uses luminance and glyph matching. */
#include <ascii-chat/common.h>
#include <ascii-chat/video/ascii/palette.h>
#include <ascii-chat/video/ascii/render/braille.h>
#include <ascii-chat/video/ascii/render/common.h>
#include <ascii-chat/video/terminal/ansi.h>
#include <stdlib.h>

enum { DOT_COUNT = 8, RGB_CHANNELS = 3 };
static const unsigned tone_threshold[DOT_COUNT] = {16,  144, 208, 80,
                                                   112, 240, 176, 48};
typedef struct {
  int v[RGB_CHANNELS];
} rgb_sum_t;
typedef struct {
  unsigned pattern;
  rgb_sum_t fg, bg;
} braille_fit_t;

// The fourth row is dots 7 and 8. The first three rows are column-major.
static const unsigned dot_bit[DOT_COUNT] = {1, 8, 2, 16, 4, 32, 64, 128};

static int dot_product(rgb_sum_t a, rgb_sum_t b) {
  return a.v[0] * b.v[0] + a.v[1] * b.v[1] + a.v[2] * b.v[2];
}

static int distance_squared(rgb_sum_t a, rgb_sum_t b) {
  for (size_t channel = 0; channel < RGB_CHANNELS; ++channel)
    a.v[channel] -= b.v[channel];
  return dot_product(a, a);
}

static rgb_sum_t average(rgb_sum_t sum, unsigned count) {
  for (size_t channel = 0; channel < RGB_CHANNELS; ++channel)
    sum.v[channel] /= (int)count;
  return sum;
}

static uint32_t color_code(rgb_sum_t rgb, ascii_color_t mode) {
  const uint8_t r = (uint8_t)rgb.v[0], g = (uint8_t)rgb.v[1],
                b = (uint8_t)rgb.v[2];
  if (mode == ASCII_COLOR_16)
    return rgb_to_16color(r, g, b);
  if (mode == ASCII_COLOR_256)
    return rgb_to_256color(r, g, b);
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

static unsigned luma(rgb_sum_t pixel) {
  return (unsigned)(77 * pixel.v[0] + 150 * pixel.v[1] + 29 * pixel.v[2]) >> 8;
}

// The input energy is constant across masks. Maximizing these scores
// minimizes RGB squared error. The scale is divisible by all eight counts.
static int64_t free_color_score(rgb_sum_t sum, unsigned count) {
  static const int scale[DOT_COUNT + 1] = {0,   840, 420, 280, 210,
                                           168, 140, 120, 105};
  return (int64_t)dot_product(sum, sum) * scale[count];
}

static int foreground_coverage(rgb_sum_t pixel, rgb_sum_t terminal_bg,
                               bool light) {
  rgb_sum_t contrast = {{0, 0, 0}};
  int peak = 0;
  for (size_t channel = 0; channel < RGB_CHANNELS; ++channel) {
    const int delta = light ? terminal_bg.v[channel] - pixel.v[channel]
                            : pixel.v[channel] - terminal_bg.v[channel];
    contrast.v[channel] = delta > 0 ? delta : 0;
    if (contrast.v[channel] > peak)
      peak = contrast.v[channel];
  }
  // Keep saturated colors visible while luminance drives neutral dot coverage.
  return (2 * (int)luma(contrast) + peak + 1) / 3;
}

static braille_fit_t fit_foreground(const rgb_sum_t samples[DOT_COUNT],
                                    rgb_sum_t terminal_bg, bool light,
                                    unsigned previous, unsigned phase) {
  int coverages[DOT_COUNT], total = 0;
  for (unsigned i = 0; i < DOT_COUNT; ++i) {
    coverages[i] = foreground_coverage(samples[i], terminal_bg, light);
    total += coverages[i];
  }
  const int mean = (total + DOT_COUNT / 2) / DOT_COUNT;
  braille_fit_t fit = {.fg = terminal_bg, .bg = terminal_bg};
  rgb_sum_t ink = {{0, 0, 0}};
  unsigned count = 0;
  for (unsigned i = 0; i < DOT_COUNT; ++i) {
    // Boost edges inside the cell. Vary threshold placement with cell position
    // so smooth regions use multiple masks at the same density, without
    // flicker.
    const int coverage = coverages[i] + 3 * (coverages[i] - mean) / 2;
    int threshold = (int)tone_threshold[i ^ phase];
    if (previous < 256)
      threshold += (previous & dot_bit[i]) ? -4 : 4;
    if (coverage < threshold)
      continue;
    fit.pattern |= dot_bit[i];
    ++count;
    for (size_t channel = 0; channel < RGB_CHANNELS; ++channel)
      ink.v[channel] += samples[i].v[channel];
  }
  if (!count)
    return fit;

  // Sparse dots need stronger ink. Approximate sqrt(8 / count) in 8.8 fixed
  // point and limit the shared gain at the RGB gamut boundary to keep the hue.
  static const int ink_gain[DOT_COUNT + 1] = {0,   724, 512, 418, 362,
                                              324, 296, 274, 256};
  ink = average(ink, count);
  int gain = ink_gain[count];
  for (size_t channel = 0; channel < RGB_CHANNELS; ++channel) {
    const int delta = ink.v[channel] - terminal_bg.v[channel];
    if (delta) {
      const int room =
          delta > 0 ? 255 - terminal_bg.v[channel] : terminal_bg.v[channel];
      const int limit = room * 256 / abs(delta);
      if (limit < gain)
        gain = limit;
    }
  }
  for (size_t channel = 0; channel < RGB_CHANNELS; ++channel)
    fit.fg.v[channel] += (ink.v[channel] - terminal_bg.v[channel]) * gain / 256;
  return fit;
}

static braille_fit_t fit_rgb(const rgb_sum_t samples[DOT_COUNT],
                             rgb_sum_t total, rgb_sum_t terminal_bg,
                             terminal_render_mode_t mode, unsigned previous,
                             bool uniform) {
  const rgb_sum_t mean = average(total, DOT_COUNT);
  const rgb_sum_t ink[2] = {{{0, 0, 0}}, {{255, 255, 255}}};
  if (uniform)
    return (braille_fit_t){.fg = ink[luma(mean) < 128], .bg = mean};

  braille_fit_t best = {0};
  int64_t best_score = INT64_MIN;
  // Equal samples can choose the same output color without increasing error.
  // Group them to reduce the search in flat areas and along sharp edges.
  struct {
    rgb_sum_t total;
    uint32_t rgb;
    unsigned pattern, count;
  } groups[DOT_COUNT] = {0};
  unsigned group_count = 0;
  for (unsigned i = 0; i < DOT_COUNT; ++i) {
    const uint32_t rgb = color_code(samples[i], ASCII_COLOR_TRUE);
    unsigned group = 0;
    while (group < group_count && groups[group].rgb != rgb)
      ++group;
    if (group == group_count)
      groups[group_count++].rgb = rgb;
    ++groups[group].count;
    groups[group].pattern |= dot_bit[i];
    for (size_t channel = 0; channel < RGB_CHANNELS; ++channel)
      groups[group].total.v[channel] += samples[i].v[channel];
  }

  // Gray order moves one color group at a time. Dual-color fits are
  // symmetric, so one representative per complementary pair suffices.
  const unsigned limit = 1u << (group_count - 1u);
  rgb_sum_t on = {{0, 0, 0}}, off = total;
  unsigned count = 0, pattern = 0;

  for (unsigned step = 0; step < limit; ++step) {
    if (step) {
      // The bit that changes at each Gray-code step is its lowest set bit.
      unsigned position = 0;
      while (!(step & (1u << position)))
        ++position;
      pattern ^= groups[position].pattern;
      const bool lit = (pattern & groups[position].pattern) != 0;
      count =
          lit ? count + groups[position].count : count - groups[position].count;
      for (size_t channel = 0; channel < RGB_CHANNELS; ++channel) {
        const int delta = lit ? groups[position].total.v[channel]
                              : -groups[position].total.v[channel];
        on.v[channel] += delta;
        off.v[channel] -= delta;
      }
    }

    const unsigned off_count = DOT_COUNT - count;
    const int64_t score =
        free_color_score(on, count) + free_color_score(off, off_count);
    if (score < best_score)
      continue;

    braille_fit_t fit = {
        .pattern = pattern,
        .fg = count ? average(on, count) : mean,
        .bg = average(off, off_count),
    };
    // Background mode favors filling most of the cell. For equal coverage
    // or half-block mode, keep the previous orientation or favor contrasting
    // dots.
    const bool prefer_complement =
        mode == RENDER_MODE_BACKGROUND && count != off_count
            ? count > off_count
            : (pattern ^ 255u) == previous ||
                  (pattern != previous &&
                   distance_squared(fit.bg, terminal_bg) >
                       distance_squared(fit.fg, terminal_bg));
    if (prefer_complement) {
      const rgb_sum_t swap = fit.fg;
      fit.fg = fit.bg;
      fit.bg = swap;
      fit.pattern ^= 255u;
    }

    // Retain the previous pattern whenever it still attains the optimal score.
    if (score == best_score && fit.pattern != previous)
      continue;
    best_score = score;
    best = fit;
  }
  return best;
}

char *ascii_braille_render(const image_t *image, ascii_color_t color,
                           terminal_render_mode_t mode, bool light,
                           const simd_cells_t *ops) {
  if (!image || !image->pixels || image->w < 2 || image->h < 4 ||
      image->w % 2 || image->h % 4 || !ops || color < ASCII_COLOR_NONE ||
      color > ASCII_COLOR_TRUE) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Braille rendering requires complete 2x4 "
                                   "pixel cells and a valid color mode");
    return NULL;
  }

  image_t cells = {
      .w = image->w / 2, .h = image->h / 4, .pixels = image->pixels};
  ascii_frame_t frame;
  if (ascii_frame_init(&frame, &cells, " ") != ASCIICHAT_OK)
    return NULL;

  uint8_t r, g, b;
  terminal_get_default_background_color(light ? 1 : 0, &r, &g, &b);
  const rgb_sum_t terminal_bg = {{r, g, b}};
  for (size_t y = 0; y < (size_t)cells.h; ++y) {
    for (size_t x = 0; x < frame.width; ++x) {
      ascii_temporal_cell_t *history =
          frame.stabilizer ? &frame.stabilizer->cells[y * frame.width + x]
                           : NULL;
      unsigned previous = 256;
      if (history && history->valid) {
        unsigned char utf8[sizeof(uint32_t)];
        memcpy(utf8, &history->glyph, sizeof(utf8));
        previous = ((utf8[1] & 3u) << 6) | (utf8[2] & 63u);
      }

      rgb_sum_t samples[DOT_COUNT];
      rgb_sum_t total = {{0, 0, 0}};
      unsigned mono_pattern = 0;
      bool uniform = true;
      for (size_t row = 0; row < 4; ++row) {
        const rgb_pixel_t *source =
            image->pixels + (y * 4 + row) * (size_t)image->w + x * 2;
        for (size_t col = 0; col < 2; ++col) {
          const size_t i = row * 2 + col;
          const rgb_pixel_t pixel = source[col];
          const rgb_sum_t sample = {{pixel.r, pixel.g, pixel.b}};
          if (color == ASCII_COLOR_NONE) {
            const unsigned brightness = luma(sample);
            const unsigned coverage = light ? 255 - brightness : brightness;
            int threshold = (int)tone_threshold[i];
            if (previous < 256)
              threshold += (previous & dot_bit[i]) ? -4 : 4;
            if ((int)coverage >= threshold)
              mono_pattern |= dot_bit[i];
          } else {
            samples[i] = sample;
            if (mode != RENDER_MODE_FOREGROUND) {
              for (size_t channel = 0; channel < RGB_CHANNELS; ++channel) {
                total.v[channel] += sample.v[channel];
                uniform &= sample.v[channel] == samples[0].v[channel];
              }
            }
          }
        }
      }

      frame.fg[x] = frame.bg[x] = UINT32_MAX;
      unsigned pattern = mono_pattern;
      if (color != ASCII_COLOR_NONE) {
        const unsigned phase =
            (unsigned)(x ^ (x >> 1) ^ (y * 3) ^ (y >> 2)) & (DOT_COUNT - 1u);
        const braille_fit_t fit =
            mode == RENDER_MODE_FOREGROUND
                ? fit_foreground(samples, terminal_bg, light, previous, phase)
                : fit_rgb(samples, total, terminal_bg, mode, previous, uniform);
        pattern = fit.pattern;
        frame.fg[x] = color_code(fit.fg, color);
        if (mode != RENDER_MODE_FOREGROUND)
          frame.bg[x] = color_code(fit.bg, color);
      }
      const uint8_t glyph[4] = {0xe2, (uint8_t)(0xa0 | (pattern >> 6)),
                                (uint8_t)(0x80 | (pattern & 63)), 0};
      memcpy(&frame.glyph[x], glyph, sizeof(glyph));
      if (history) {
        history->glyph = frame.glyph[x];
        history->valid = true;
      }
    }
    ascii_emit_prepared_row(&frame.output, color, ops, frame.glyph, frame.fg,
                            frame.bg, frame.width);
    emit_row_end(&frame.output, color != ASCII_COLOR_NONE,
                 y + 1 < (size_t)cells.h);
  }
  return ascii_frame_finish(&frame);
}

/** @} */
