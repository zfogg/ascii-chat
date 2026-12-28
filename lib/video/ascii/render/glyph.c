/**
 * @file
 * @ingroup video
 */

/**
 * @weakgroup video
 * @{
 */

#include <ascii-chat/common.h>
#include <ascii-chat/video/ascii/common.h>
#include <ascii-chat/video/ascii/render/common.h>
#include <ascii-chat/video/ascii/render/render.h>
#include <ascii-chat/video/terminal/ansi.h>
#include <limits.h>
#include <stdckdint.h>
#include <string.h>
#if defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif

#include "glyph.h"

/* Compare a small spatial image patch against glyph coverage masks.
 * The source is fitted at 8x8 samples per output cell, then averaged to 4x4.
 * ASCII coverage comes from DejaVu Sans Mono; real terminal fonts may differ.
 */
#include "../glyph_masks.h"

#define GLYPH_ASCII_COUNT 95
#define GLYPH_BLOCK_COUNT 20
#define GLYPH_BRAILLE_START (GLYPH_ASCII_COUNT + GLYPH_BLOCK_COUNT)
#define GLYPH_COUNT (GLYPH_BRAILLE_START + 256)

static int glyph_palette_index(const uint8_t *p, size_t *length) {
  if (*p >= 32 && *p <= 126) {
    *length = 1;
    return (int)*p - 32;
  }
  if (*p == 0xe2 && p[1] == 0x96 && p[2] >= 0x80 && p[2] <= 0x93) {
    *length = 3;
    return GLYPH_ASCII_COUNT + (int)(p[2] - 0x80);
  }
  if (*p == 0xe2 && p[1] >= 0xa0 && p[1] <= 0xa3 && p[2] >= 0x80 &&
      p[2] <= 0xbf) {
    *length = 3;
    return GLYPH_BRAILLE_START + (int)(((unsigned int)p[1] & 3U) << 6U) +
           (int)((unsigned int)p[2] & 63U);
  }
  return -1;
}

static uint8_t glyph_block_pixel(int block, int x, int y) {
  if (block >= 17)
    return (uint8_t)((block - 16) * 255 / 4);
  bool set = block == 0    ? y < 4
             : block <= 7  ? y >= 8 - block
             : block == 8  ? true
             : block <= 15 ? x < 16 - block
                           : x >= 4;
  return set ? 255 : 0;
}

// Block elements have font-independent geometry. Coverage is the area of
// each quarter-cell covered by the block, including eighth-cell boundaries.
static void glyph_block_mask(int block, uint8_t mask[16]) {
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      int coverage = 0;
      for (int sy = 0; sy < 2; ++sy) {
        for (int sx = 0; sx < 2; ++sx) {
          int px = 2 * x + sx, py = 2 * y + sy;
          coverage += glyph_block_pixel(block, px, py) == 255 ? 1 : 0;
        }
      }
      mask[y * 4 + x] = block >= 17 ? (uint8_t)((block - 16) * 255 / 4)
                                    : (uint8_t)(coverage * 255 / 4);
    }
  }
}

static uint32_t glyph_key(int index) {
  if (index < GLYPH_ASCII_COUNT)
    return (uint32_t)(index + 32);
  uint32_t cp = index < GLYPH_BRAILLE_START
                    ? 0x2580u + (uint32_t)(index - GLYPH_ASCII_COUNT)
                    : 0x2800u + (uint32_t)(index - GLYPH_BRAILLE_START);
  const uint8_t bytes[4] = {(uint8_t)(0xe0u | (cp >> 12U)),
                            (uint8_t)(0x80u | ((cp >> 6U) & 63U)),
                            (uint8_t)(0x80u | (cp & 63U)), 0};
  uint32_t key = 0;
  memcpy(&key, bytes, sizeof(key));
  return key;
}

// A Braille dot occupies the two center samples of a 4x2 slot in the
// existing fine atlas. Use Unicode's column-major dot numbering.
static uint8_t glyph_braille_pixel(unsigned dots, int x, int y) {
  static const unsigned bits[4][2] = {{1, 8}, {2, 16}, {4, 32}, {64, 128}};
  return (dots & bits[y / 2][x / 4]) && (x % 4 == 1 || x % 4 == 2) ? 255 : 0;
}

bool ascii_glyph_palette_supported_impl(const char *palette) {
  if (!palette || !*palette)
    return false;
  for (const uint8_t *p = (const uint8_t *)palette; *p;) {
    size_t length;
    if (glyph_palette_index(p, &length) < 0)
      return false;
    p += length;
  }
  return true;
}

typedef struct {
  int16_t mask[16];
  int16_t centered[16];
  int16_t mask_row_sum[4];
  uint8_t fine[64];
  int16_t fine_row_sum[8];
  int sum, tone, energy, fine_mean, fine_energy;
  uint32_t key;
} glyph_candidate_t;

typedef struct {
  size_t best, previous_index;
  uint64_t best_error, previous_error;
} glyph_fit_t;

// Cache only the sufficient statistics used by glyph scoring. The bounded,
// frame-local table never retains source images or temporal history.
#define GLYPH_MATCH_CACHE_SIZE 256
typedef struct {
  uint64_t hash;
  uint32_t previous;
  int chroma_energy;
  uint8_t patch[16];
  int16_t chroma[2][16], fine[64];
  glyph_fit_t fit;
} glyph_match_cache_t;

static bool glyph_match_cached(const glyph_match_cache_t *match,
                               uint32_t previous, const uint8_t patch[16],
                               const int16_t chroma[2][16], int chroma_energy,
                               const int16_t fine[64], bool colored) {
  if (match->previous != previous || match->chroma_energy != chroma_energy ||
      memcmp(match->patch, patch, sizeof(match->patch)))
    return false;
  if (chroma_energy && memcmp(match->chroma, chroma, sizeof(match->chroma)))
    return false;
  return !colored || memcmp(match->fine, fine, sizeof(match->fine)) == 0;
}

// Preserve hue while keeping visible ink against the dark canvas. Color is
// weighted by glyph coverage, so a small feature is not colored by its corner.
static uint32_t glyph_foreground(const glyph_candidate_t *glyph,
                                 const int16_t samples[3][16],
                                 const int sums[3], bool uniform_rows) {
  unsigned channels[3], peak = 0;
  int stride = uniform_rows ? 4 : 1, count = 16 / stride;
  // With constant color, both coverage-weighted estimates equal that color.
  // Upscaled source pixels commonly cover an entire terminal cell.
  bool uniform = true;
  for (int i = stride; uniform && i < 16; i += stride)
    uniform = samples[0][i] == samples[0][0] &&
              samples[1][i] == samples[1][0] && samples[2][i] == samples[2][0];
  if (uniform) {
    for (int c = 0; c < 3; ++c) {
      channels[c] = (unsigned)samples[c][0];
      if (channels[c] > peak)
        peak = channels[c];
    }
  } else {
    int order[16];
    int luminance[16];
    for (int i = 0; i < count; ++i) {
      int index = i * stride;
      luminance[index] = (int)((unsigned int)(77 * samples[0][index] +
                                              150 * samples[1][index] +
                                              29 * samples[2][index]) >>
                               8U);
      int j = i;
      while (j > 0 && luminance[order[j - 1]] > luminance[index]) {
        order[j] = order[j - 1];
        --j;
      }
      order[j] = index;
    }
    int median = order[count / 2];
    int weighted_luma = 0;
    for (int i = 0; i < count; ++i)
      weighted_luma += luminance[i * stride] *
                       (uniform_rows ? glyph->mask_row_sum[i] : glyph->mask[i]);
    if (glyph->sum) {
      int covered = 0;
      for (int i = 0; i < count; ++i) {
        covered += uniform_rows ? glyph->mask_row_sum[order[i] / 4]
                                : glyph->mask[order[i]];
        if (covered * 2 >= glyph->sum) {
          median = order[i];
          break;
        }
      }
    }
    for (int c = 0; c < 3; ++c) {
      int weighted = 0;
      for (int i = 0; i < count; ++i)
        weighted += samples[c][i * stride] *
                    (uniform_rows ? glyph->mask_row_sum[i] : glyph->mask[i]);
      unsigned average =
          glyph->sum ? (unsigned)((weighted + glyph->sum / 2) / glyph->sum)
                     : (unsigned)((sums[c] + 8) / 16);
      // Blend with a covered median pixel to reduce isolated outliers without
      // creating colors by independently taking a median of each channel.
      bool representative =
          !glyph->sum || luminance[median] * glyph->sum * 2 >= weighted_luma;
      channels[c] = representative
                        ? (average + (unsigned)samples[c][median] + 1) / 2
                        : average;
      if (channels[c] > peak)
        peak = channels[c];
    }
  }
  if (peak) {
    unsigned target = 128 + peak / 2;
    for (int c = 0; c < 3; ++c)
      channels[c] = (channels[c] * target + peak / 2) / peak;
  }
  return (channels[0] << 16U) | (channels[1] << 8U) | channels[2];
}

static int glyph_lift_luma(int luma) {
  return luma + (luma * (255 - luma) + 256) / 512;
}

static uint32_t glyph_ordered_dither(uint32_t rgb, int x, int y,
                                     ascii_color_t mode) {
  static const uint8_t bayer[4][4] = {
      {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  int amplitude = mode == ASCII_COLOR_16 ? 32 : 16;
  int offset =
      ((int)bayer[(unsigned int)y & 3U][(unsigned int)x & 3U] * 2 - 15) *
      amplitude / 16;
  uint32_t result = 0;
  for (unsigned int shift = 0U; shift <= 16U; shift += 8U) {
    int channel = (int)((rgb >> shift) & 255U);
    if (channel > 0 && channel < 255) {
      channel += offset;
      if (channel < 0)
        channel = 0;
      if (channel > 255)
        channel = 255;
    }
    result |= (uint32_t)channel << shift;
  }
  return result;
}

typedef struct {
  glyph_candidate_t glyphs[GLYPH_COUNT];
  size_t tone_order[GLYPH_COUNT], tone_start[256];
  size_t count;
  int (*shape_correlation)(const int16_t[16], const int16_t[16]);
} glyph_atlas_t;

typedef struct {
  int16_t samples[3][16], centered_samples[16], chroma[2][16], fine_samples[64];
  int sums[3], sample_mean, sample_energy, chroma_energy;
  uint8_t patch[16];
  uint64_t hash;
  bool uniform_rows;
} glyph_cell_t;

typedef struct {
  glyph_match_cache_t matches[GLYPH_MATCH_CACHE_SIZE];
  uint8_t recent_way[GLYPH_MATCH_CACHE_SIZE / 2];
} glyph_frame_cache_t;

typedef struct {
  glyph_atlas_t atlas;
  glyph_frame_cache_t cache;
  int cached_candidates[GLYPH_COUNT];
  size_t cached_candidate_count;
  bool atlas_valid;
} glyph_render_workspace_t;

// Keep scratch storage out of the render thread's stack and reuse it across
// frames. Concurrent render threads each get their own workspace.
static _Thread_local glyph_render_workspace_t glyph_workspace;

static size_t glyph_palette_candidates(const char *palette,
                                       int candidates[GLYPH_COUNT]) {
  bool allowed[GLYPH_COUNT] = {false};
  // Restrict the atlas to unique palette entries before scoring any cells.
  size_t candidate_count = 0;
  if (palette) {
    if (!ascii_glyph_palette_supported_impl(palette)) {
      SET_ERRNO(ERROR_INVALID_PARAM,
                "Glyph palette contains an unsupported character");
      return 0;
    }
    for (const uint8_t *p = (const uint8_t *)palette; *p;) {
      size_t length = 1;
      int index = glyph_palette_index(p, &length);
      if (!allowed[index]) {
        allowed[index] = true;
        candidates[candidate_count++] = index;
      }
      p += length;
    }
  } else {
    for (int i = 0; i < GLYPH_ASCII_COUNT; ++i) {
      candidates[candidate_count++] = i;
    }
  }
  // The scoring pass needs at least one candidate.
  if (candidate_count == 0) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Glyph renderer has no candidate glyphs");
    return 0;
  }
  return candidate_count;
}

static void glyph_atlas_prepare(glyph_atlas_t *atlas,
                                const int candidates[GLYPH_COUNT]) {
  const size_t candidate_count = atlas->count;
  // Precompute each mask's brightness and centered shape for correlation.
  for (size_t c = 0; c < candidate_count; ++c) {
    int g = candidates[c];
    glyph_candidate_t *glyph = &atlas->glyphs[c];
    glyph->key = glyph_key(g);
    uint8_t generated_mask[16];
    const uint8_t *mask =
        g < GLYPH_ASCII_COUNT ? glyph_masks[g] : generated_mask;
    const bool braille = g >= GLYPH_BRAILLE_START;
    if (g >= GLYPH_ASCII_COUNT && !braille)
      glyph_block_mask(g - GLYPH_ASCII_COUNT, generated_mask);
    glyph->fine_mean = 0;
    for (int i = 0; i < 64; ++i) {
      glyph->fine[i] =
          braille ? glyph_braille_pixel((unsigned)(g - GLYPH_BRAILLE_START),
                                        i % 8, i / 8)
          : g < GLYPH_ASCII_COUNT
              ? glyph_masks_fine[g][i]
              : glyph_block_pixel(g - GLYPH_ASCII_COUNT, i % 8, i / 8);
      glyph->fine_mean += glyph->fine[i];
    }
    if (braille) {
      for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
          const int i = y * 16 + x * 2;
          generated_mask[y * 4 + x] =
              (uint8_t)((glyph->fine[i] + glyph->fine[i + 1] +
                         glyph->fine[i + 8] + glyph->fine[i + 9]) /
                        4);
        }
      }
    }
    glyph->fine_mean /= 64;
    glyph->fine_energy = 0;
    for (int y = 0; y < 8; ++y) {
      glyph->fine_row_sum[y] = 0;
      for (int x = 0; x < 8; ++x) {
        int centered = (int)glyph->fine[y * 8 + x] - glyph->fine_mean;
        glyph->fine_row_sum[y] = (int16_t)(glyph->fine_row_sum[y] + centered);
        glyph->fine_energy += centered * centered;
      }
    }
    glyph->sum = glyph->energy = 0;
    for (int i = 0; i < 16; ++i) {
      glyph->mask[i] = mask[i];
      glyph->sum += mask[i];
    }
    for (int row = 0; row < 4; ++row) {
      glyph->mask_row_sum[row] = 0;
      for (int x = 0; x < 4; ++x)
        glyph->mask_row_sum[row] += glyph->mask[row * 4 + x];
    }
    int mean = glyph->sum / 16;
    // A full Braille cell has gaps between the dots. Give it the top tone
    // while keeping those gaps in the fine shape mask.
    glyph->tone = glyph->sum * 255 /
                  (braille                 ? 16 * 127
                   : g < GLYPH_ASCII_COUNT ? GLYPH_MASK_MAX_SUM
                                           : 16 * 255);
    for (int i = 0; i < 16; ++i) {
      glyph->centered[i] = (int16_t)((int)mask[i] - mean);
      glyph->energy += glyph->centered[i] * glyph->centered[i];
    }
  }
  // Visit nearby tones first so the existing brightness lower bound can
  // reject distant candidates sooner. Canonical indices still break ties.
  for (size_t c = 0; c < candidate_count; ++c) {
    size_t position = c;
    while (position && atlas->glyphs[atlas->tone_order[position - 1]].tone >
                           atlas->glyphs[c].tone) {
      atlas->tone_order[position] = atlas->tone_order[position - 1];
      --position;
    }
    atlas->tone_order[position] = c;
  }
  size_t position = 0;
  for (int tone = 0; tone < 256; ++tone) {
    while (position < candidate_count &&
           atlas->glyphs[atlas->tone_order[position]].tone < tone)
      ++position;
    atlas->tone_start[tone] = position;
  }
}

static void glyph_sample_cell(const rgb_pixel_t *pixels, size_t stride,
                              ascii_color_t mode, glyph_cell_t *cell) {
  rgb_pixel_t row_colors[8];
  bool uniform_rows = true;
  for (int sy = 0; uniform_rows && sy < 8; ++sy) {
    const rgb_pixel_t *row = pixels + (size_t)sy * stride;
    row_colors[sy] = row[0];
    for (int sx = 1; uniform_rows && sx < 8; ++sx)
      uniform_rows = memcmp(row, row + sx, sizeof(*row)) == 0;
  }
  memset(cell->sums, 0, sizeof(cell->sums));
  cell->sample_mean = 0;
  cell->sample_energy = 0;
  cell->chroma_energy = 0;
  uint64_t patch_hash = UINT64_C(0xcbf29ce484222325);
  for (int sy = 0; sy < 4; ++sy) {
    const rgb_pixel_t *top = pixels + (size_t)(sy * 2) * stride;
    const rgb_pixel_t *bottom = top + stride;
    int red = 0, green = 0, blue = 0;
    if (uniform_rows) {
      red = (row_colors[sy * 2].r + row_colors[sy * 2 + 1].r) / 2;
      green = (row_colors[sy * 2].g + row_colors[sy * 2 + 1].g) / 2;
      blue = (row_colors[sy * 2].b + row_colors[sy * 2 + 1].b) / 2;
    }
    for (int sx = 0; sx < 4; ++sx) {
      if (!uniform_rows) {
        const rgb_pixel_t a = top[sx * 2], b = top[sx * 2 + 1];
        const rgb_pixel_t c = bottom[sx * 2], d = bottom[sx * 2 + 1];
        red = (a.r + b.r + c.r + d.r) / 4;
        green = (a.g + b.g + c.g + d.g) / 4;
        blue = (a.b + b.b + c.b + d.b) / 4;
      }
      int i = sy * 4 + sx;
      cell->patch[i] = (uint8_t)glyph_lift_luma(
          (int)((unsigned int)(77 * red + 150 * green + 29 * blue) >> 8U));
      // FNV-1a uses the low 64 bits of the product. The cast explicitly
      // discards the overflow flag returned by ckd_mul.
      (void)ckd_mul(&patch_hash, patch_hash ^ cell->patch[i],
                    UINT64_C(0x100000001b3));
      cell->samples[0][i] = (int16_t)red;
      cell->samples[1][i] = (int16_t)green;
      cell->samples[2][i] = (int16_t)blue;
      cell->sample_mean += cell->patch[i];
      for (int channel = 0; channel < 3; ++channel)
        cell->sums[channel] += cell->samples[channel][i];
    }
  }
  // Compare local shape independently of the patch's average brightness.
  cell->sample_mean /= 16;
  for (int i = 0; i < 16; ++i) {
    int centered = (int)cell->patch[i] - cell->sample_mean;
    cell->centered_samples[i] = (int16_t)centered;
    cell->sample_energy += centered * centered;
  }
  // Compare chromatic structure as well as luminance: red and green can
  // have the same brightness while forming a visible edge.
  for (int i = 0; i < 16; ++i) {
    cell->chroma[0][i] = (int16_t)((cell->samples[0][i] - cell->samples[1][i]) -
                                   (cell->sums[0] - cell->sums[1]) / 16);
    cell->chroma[1][i] = (int16_t)((cell->samples[2][i] - cell->samples[1][i]) -
                                   (cell->sums[2] - cell->sums[1]) / 16);
    cell->chroma_energy += cell->chroma[0][i] * cell->chroma[0][i] +
                           cell->chroma[1][i] * cell->chroma[1][i];
  }
  if (mode != ASCII_COLOR_NONE) {
    for (int sy = 0; sy < 8; ++sy) {
      const rgb_pixel_t *row = pixels + (size_t)sy * stride;
      int luma =
          uniform_rows
              ? glyph_lift_luma((int)((unsigned int)(77 * row_colors[sy].r +
                                                     150 * row_colors[sy].g +
                                                     29 * row_colors[sy].b) >>
                                      8U))
              : 0;
      for (int sx = 0; sx < 8; ++sx) {
        if (!uniform_rows) {
          rgb_pixel_t p = row[sx];
          luma = glyph_lift_luma(
              (int)((unsigned int)(77 * p.r + 150 * p.g + 29 * p.b) >> 8U));
        }
        cell->fine_samples[sy * 8 + sx] = (int16_t)(luma - cell->sample_mean);
      }
    }
  }
  cell->hash = patch_hash;
  cell->uniform_rows = uniform_rows;
}

static glyph_fit_t glyph_score_cell(const glyph_atlas_t *atlas,
                                    const glyph_cell_t *cell,
                                    uint32_t previous_key, ascii_color_t mode) {
  const glyph_candidate_t *glyphs = atlas->glyphs;
  const size_t *tone_order = atlas->tone_order;
  const size_t *tone_start = atlas->tone_start;
  const size_t candidate_count = atlas->count;
  int (*shape_correlation)(const int16_t[16], const int16_t[16]) =
      atlas->shape_correlation;
  size_t best = 0, previous_index = 0;
  uint64_t best_error = UINT64_MAX, previous_error = UINT64_MAX;
  enum { GLYPH_SHORTLIST = 8 };
  size_t shortlist[GLYPH_SHORTLIST];
  uint64_t shortlist_error[GLYPH_SHORTLIST];
  size_t shortlist_count = 0;
  uint64_t prior_coarse_error = UINT64_MAX;
  size_t lower = tone_start[cell->sample_mean], upper = lower;
  while (lower || upper < candidate_count) {
    size_t c;
    if (!lower || (upper < candidate_count &&
                   glyphs[tone_order[upper]].tone - cell->sample_mean <
                       cell->sample_mean - glyphs[tone_order[lower - 1]].tone))
      c = tone_order[upper++];
    else
      c = tone_order[--lower];
    bool is_previous = previous_key == glyphs[c].key;
    int tone_delta = cell->sample_mean - glyphs[c].tone;
    int tone_error = 16 * tone_delta * tone_delta;
    // Shape and color residuals cannot lower the brightness error.
    if (!is_previous && shortlist_count == GLYPH_SHORTLIST &&
        (uint64_t)tone_error > shortlist_error[shortlist_count - 1]) {
      // A previous temporal choice must still receive its full score.
      if (previous_key && prior_coarse_error == UINT64_MAX)
        continue;
      break;
    }
    int dot = cell->sample_energy ? shape_correlation(cell->centered_samples,
                                                      glyphs[c].centered)
                                  : 0;
    uint64_t error = (uint64_t)(tone_error + cell->sample_energy +
                                glyphs[c].energy - 2 * dot);
    // Chroma residuals are nonnegative too. Avoid their correlations and
    // division once the luminance fit alone cannot enter the shortlist.
    if (!is_previous && shortlist_count == GLYPH_SHORTLIST &&
        error > shortlist_error[shortlist_count - 1])
      continue;
    // A cell->chroma residual below eight contributes zero after division.
    if (mode != ASCII_COLOR_NONE && cell->chroma_energy >= 8 &&
        glyphs[c].energy) {
      int64_t red_dot = shape_correlation(cell->chroma[0], glyphs[c].centered);
      int64_t blue_dot = shape_correlation(cell->chroma[1], glyphs[c].centered);
      int64_t explained =
          (red_dot * red_dot + blue_dot * blue_dot) / glyphs[c].energy;
      int64_t residual = cell->chroma_energy - explained;
      if (residual > 0)
        error += (uint64_t)residual / 8;
    } else if (mode != ASCII_COLOR_NONE) {
      error += (uint64_t)cell->chroma_energy / 8;
    }
    if (is_previous) {
      prior_coarse_error = error;
      previous_index = c;
    }
    size_t shortlist_position = 0;
    while (shortlist_position < shortlist_count &&
           (shortlist_error[shortlist_position] < error ||
            (shortlist_error[shortlist_position] == error &&
             shortlist[shortlist_position] < c)))
      ++shortlist_position;
    if (shortlist_position < GLYPH_SHORTLIST) {
      size_t end = shortlist_count < GLYPH_SHORTLIST ? shortlist_count++
                                                     : GLYPH_SHORTLIST - 1;
      for (size_t j = end; j > shortlist_position; --j) {
        shortlist[j] = shortlist[j - 1];
        shortlist_error[j] = shortlist_error[j - 1];
      }
      shortlist[shortlist_position] = c;
      shortlist_error[shortlist_position] = error;
    }
  }
  // The second pass resolves near-ties with the original 8x8 samples.
  // Keep monochrome's established glyph scoring and its reference
  // behavior.
  bool previous_scored = false;
  for (size_t n = 0;
       n < shortlist_count + (prior_coarse_error != UINT64_MAX ? 1u : 0u);
       ++n) {
    bool prior = n == shortlist_count;
    size_t index = prior ? previous_index : shortlist[n];
    if (prior && previous_scored)
      continue;
    uint64_t error = prior ? prior_coarse_error : shortlist_error[n];
    bool is_previous = previous_key == glyphs[index].key;
    if (!is_previous && error >= best_error)
      continue;
    if (mode != ASCII_COLOR_NONE) {
      // Both centered values are in [-255, 255], so the complete squared
      // residual is at most 64 * 510 * 510 and fits in a signed int.
      int fine_error = 0;
      if (cell->uniform_rows) {
        // Each source value occurs eight times. Expand the squared
        // residual using the mask's precomputed row sums and energy.
        fine_error = glyphs[index].fine_energy;
        for (int sy = 0; sy < 8; ++sy) {
          int value = cell->fine_samples[sy * 8];
          fine_error +=
              8 * value * value - 2 * value * glyphs[index].fine_row_sum[sy];
        }
      } else {
#if defined(__wasm_simd128__)
        v128_t mean_vec = wasm_i16x8_splat((int16_t)glyphs[index].fine_mean);
        v128_t acc = wasm_i32x4_const_splat(0);
        for (int i = 0; i < 64; i += 8) {
          v128_t sample_v = wasm_v128_load(cell->fine_samples + i);
          v128_t mask_v = wasm_u16x8_load8x8(glyphs[index].fine + i);
          v128_t centered_mask = wasm_i16x8_sub(mask_v, mean_vec);
          v128_t delta = wasm_i16x8_sub(sample_v, centered_mask);
          acc = wasm_i32x4_add(acc, wasm_i32x4_dot_i16x8(delta, delta));
        }
        fine_error =
            wasm_i32x4_extract_lane(acc, 0) + wasm_i32x4_extract_lane(acc, 1) +
            wasm_i32x4_extract_lane(acc, 2) + wasm_i32x4_extract_lane(acc, 3);
#else
        for (int i = 0; i < 64; ++i) {
          int delta = cell->fine_samples[i] -
                      ((int)glyphs[index].fine[i] - glyphs[index].fine_mean);
          fine_error += delta * delta;
        }
#endif
      }
      error += (uint64_t)fine_error / 16;
    }
    if (is_previous) {
      previous_error = error;
      previous_scored = true;
    }
    if (!prior && error < best_error) {
      best_error = error;
      best = index;
    }
  }
  return (glyph_fit_t){best, previous_index, best_error, previous_error};
}

static glyph_fit_t glyph_match_cell(glyph_frame_cache_t *cache,
                                    const glyph_atlas_t *atlas,
                                    const glyph_cell_t *cell,
                                    uint32_t previous_key, ascii_color_t mode) {
  // Residuals below eight contribute zero for every candidate. Otherwise
  // compare the complete cell->chroma vectors, including their integer
  // centering.
  int contributing_chroma = mode != ASCII_COLOR_NONE && cell->chroma_energy >= 8
                                ? cell->chroma_energy
                                : 0;
  uint64_t patch_hash =
      cell->hash ^ previous_key ^ ((uint64_t)contributing_chroma << 32U);
  // Zero marks an empty entry; full comparisons still guard collisions.
  uint64_t cache_hash = patch_hash ? patch_hash : 1;
  size_t set = ((patch_hash ^ (patch_hash >> 32U)) &
                ((uint64_t)GLYPH_MATCH_CACHE_SIZE - 1U)) /
               2;
  unsigned way = cache->recent_way[set];
  glyph_match_cache_t *match = &cache->matches[set * 2 + way];
  bool repeated =
      match->hash == cache_hash &&
      glyph_match_cached(match, previous_key, cell->patch, cell->chroma,
                         contributing_chroma, cell->fine_samples,
                         mode != ASCII_COLOR_NONE);
  if (!repeated) {
    way ^= 1U;
    match = &cache->matches[set * 2 + way];
    repeated = match->hash == cache_hash &&
               glyph_match_cached(match, previous_key, cell->patch,
                                  cell->chroma, contributing_chroma,
                                  cell->fine_samples, mode != ASCII_COLOR_NONE);
  }
  cache->recent_way[set] = (uint8_t)way;
  if (repeated)
    return match->fit;

  glyph_fit_t fit = glyph_score_cell(atlas, cell, previous_key, mode);
  match->hash = cache_hash;
  match->previous = previous_key;
  match->chroma_energy = contributing_chroma;
  match->fit = fit;
  memcpy(match->patch, cell->patch, sizeof(match->patch));
  if (contributing_chroma)
    memcpy(match->chroma, cell->chroma, sizeof(match->chroma));
  if (mode != ASCII_COLOR_NONE)
    memcpy(match->fine, cell->fine_samples, sizeof(match->fine));
  return fit;
}

static void glyph_prepare_cell(ascii_frame_t *frame, int x,
                               const glyph_atlas_t *atlas,
                               const glyph_cell_t *cell, glyph_fit_t fit,
                               ascii_temporal_cell_t *previous,
                               ascii_color_t mode, bool background) {
  const glyph_candidate_t *glyphs = atlas->glyphs;
  uint32_t rgb = glyph_foreground(&glyphs[fit.best], cell->samples, cell->sums,
                                  cell->uniform_rows);
  uint32_t bg_rgb = ((uint32_t)(cell->sums[0] / 16) << 16U) |
                    ((uint32_t)(cell->sums[1] / 16) << 8U) |
                    (uint32_t)(cell->sums[2] / 16);
  uint32_t selected = glyphs[fit.best].key;
  if (previous) {
    uint32_t previous_color = rgb;
    uint64_t margin = fit.best_error / 8 + 128;
    if (previous->glyph != selected && fit.previous_error != UINT64_MAX &&
        (fit.previous_error <= fit.best_error ||
         fit.previous_error - fit.best_error <= margin))
      previous_color =
          glyph_foreground(&glyphs[fit.previous_index], cell->samples,
                           cell->sums, cell->uniform_rows);
    selected = ascii_stabilizer_glyph(
        previous, cell->patch, cell->samples, mode != ASCII_COLOR_NONE,
        selected, fit.best_error, fit.previous_error, previous_color,
        frame->stabilizer->elapsed_ns, &rgb, &bg_rgb);
  }
  frame->glyph[x] = selected;
  frame->packed[x] = rgb;
  frame->index[x] = bg_rgb;
  uint32_t color = background ? bg_rgb : rgb;
  frame->luma[x] =
      (uint8_t)((77U * ((color >> 16U) & 255U) + 150U * ((color >> 8U) & 255U) +
                 29U * (color & 255U)) >>
                8U);
}

static void glyph_emit_row(ascii_frame_t *frame, int y, const simd_cells_t *ops,
                           ascii_color_t mode, bool background, bool has_next) {
  const int width = (int)frame->width;
  // Anchor the ordered pattern to terminal cells so stationary video does
  // not shimmer; truecolor and monochrome output remain unchanged.
  if (mode == ASCII_COLOR_16 || mode == ASCII_COLOR_256) {
    for (int x = 0; x < width; ++x) {
      frame->packed[x] = glyph_ordered_dither(frame->packed[x], x, y, mode);
      if (background)
        frame->index[x] = glyph_ordered_dither(frame->index[x], x, y, mode);
    }
  }
  if (background && mode != ASCII_COLOR_NONE) {
    if (mode == ASCII_COLOR_TRUE) {
      memcpy(frame->bg, frame->index, frame->width * sizeof(uint32_t));
    } else {
      ops->quantize(frame->index, frame->bg, frame->width,
                    mode == ASCII_COLOR_16 ? 16 : 256);
    }
    for (size_t x = 0; x < frame->width; ++x)
      frame->fg[x] =
          ascii_background_contrast(mode, frame->bg[x], frame->luma[x]);
    ascii_emit_prepared_row(&frame->output, mode, ops, frame->glyph, frame->fg,
                            frame->bg, frame->width);
    emit_row_end(&frame->output, true, has_next);
    ++frame->row;
  } else {
    if (mode == ASCII_COLOR_16 || mode == ASCII_COLOR_256)
      ops->quantize(frame->packed, frame->index, frame->width,
                    mode == ASCII_COLOR_16 ? 16 : 256);
    ascii_frame_emit_row(frame, mode, false, has_next, ops);
  }
}

char *ascii_glyph_render(const image_t *image, ascii_color_t mode,
                         const simd_cells_t *ops, const char *palette,
                         bool background) {
  if (!image || !image->pixels || image->w <= 0 || image->h <= 0 ||
      image->w % 8 || image->h % 8 || mode < ASCII_COLOR_NONE ||
      mode > ASCII_COLOR_TRUE) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid glyph matching input");
    return NULL;
  }
  if (!ops)
    ops = simd_cells_backend();
  int candidates[GLYPH_COUNT];
  size_t candidate_count = glyph_palette_candidates(palette, candidates);
  if (!candidate_count)
    return NULL;

  glyph_render_workspace_t *workspace = &glyph_workspace;
  glyph_atlas_t *atlas = &workspace->atlas;
  atlas->shape_correlation = ops->glyph_shape_correlation
                                 ? ops->glyph_shape_correlation
                                 : glyph_shape_correlation_scalar;
  if (!workspace->atlas_valid ||
      workspace->cached_candidate_count != candidate_count ||
      memcmp(workspace->cached_candidates, candidates,
             candidate_count * sizeof(candidates[0])) != 0) {
    atlas->count = candidate_count;
    glyph_atlas_prepare(atlas, candidates);
    memcpy(workspace->cached_candidates, candidates,
           candidate_count * sizeof(candidates[0]));
    workspace->cached_candidate_count = candidate_count;
    workspace->atlas_valid = true;
  }
  // Cached matches hold indices into this frame's palette-specific atlas.
  memset(&workspace->cache, 0, sizeof(workspace->cache));
  image_t cells = *image;
  cells.w /= 8;
  cells.h /= 8;
  ascii_frame_t frame;
  if (ascii_frame_init(&frame, &cells, " .") != ASCIICHAT_OK)
    return NULL;
  frame.temporal_preselected = true;

  for (int y = 0; y < cells.h; ++y) {
    for (int x = 0; x < cells.w; ++x) {
      const rgb_pixel_t *pixels =
          image->pixels + (size_t)y * 8 * (size_t)image->w + (size_t)x * 8;
      glyph_cell_t cell;
      glyph_sample_cell(pixels, (size_t)image->w, mode, &cell);
      ascii_temporal_cell_t *previous =
          frame.stabilizer
              ? &frame.stabilizer->cells[(size_t)y * frame.width + x]
              : NULL;
      uint32_t previous_key = previous && previous->valid ? previous->glyph : 0;
      glyph_fit_t fit =
          glyph_match_cell(&workspace->cache, atlas, &cell, previous_key, mode);
      glyph_prepare_cell(&frame, x, atlas, &cell, fit, previous, mode,
                         background);
    }
    glyph_emit_row(&frame, y, ops, mode, background, y + 1 < cells.h);
  }
  return ascii_frame_finish(&frame);
}

/** @} */
