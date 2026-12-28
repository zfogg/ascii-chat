/**
 * @file
 * @ingroup video
 * @brief Matrix-style digital rain effect implementation
 */

/**
 * @weakgroup video
 * @{
 */

#include "backends.h"
#include <ascii-chat/debug/memory.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/options/options.h>
#include <ascii-chat/util/random.h>
#include <ascii-chat/util/utf8.h>
#include <ascii-chat/video/anim/digital_rain.h>
#include <ascii-chat/video/ascii/output_buffer.h>
#include <ascii-chat/video/rgba/color_filter.h>
#include <math.h>
#include <recast/defer.h>
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Math Helpers
 * ============================================================================
 */

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static uint64_t rain_cell_index(int col, int row) {
  return ((uint64_t)(uint32_t)row << 32) | (uint32_t)col;
}

/* ============================================================================
 * Core Algorithm
 * ============================================================================
 */

/**
 * Calculate rain brightness for a given position and time
 *
 * This is the heart of the Matrix rain effect. It creates a sawtooth wave
 * pattern that repeats, producing multiple "raindrops" per column.
 *
 * @param rain Digital rain context
 * @param col Column index (x position)
 * @param row Row index (y position)
 * @param sim_time Current simulation time
 * @return Brightness value (0.0 to 1.0)
 */
typedef struct {
  float period;
  float inv_period;
  float length;
  float inv_length;
  float travel;
  float depth;
} rain_column_frame_t;

static inline float rain_column_brightness(const rain_column_frame_t *col_frame,
                                           int row, float *head,
                                           float *out_distance,
                                           int64_t *out_generation) {
  float wave = (col_frame->travel - (float)row) * col_frame->inv_period;
  float gen_f = floorf(wave);
  int64_t gen = (int64_t)gen_f;
  float distance = (wave - gen_f) * col_frame->period;
  // Crisp leading edge: cells below the head stay pure black until the drop
  // reaches them (no blurry pre-glow bleeding ahead of the tip).
  float leading = distance < 1.35f ? expf(-1.8f * distance * distance) : 0.0f;
  *head = leading * col_frame->depth;
  *out_distance = distance;
  *out_generation = gen;
  if (distance >= col_frame->length)
    return 0.0f;
  float tail = powf(1.0f - distance * col_frame->inv_length, 1.45f);
  return tail * col_frame->depth;
}

// Ordered by approximate ink coverage in a monospace terminal. Every printable
// non-space ASCII character (33..126) is assigned so both luminance and glyph
// renderers animate smoothly without frozen bands or density jumps while
// keeping spaces and Unicode untouched.
static const char *glyph_groups[] = {".,'`^~\"",
                                     ":;-_<>",
                                     "!|/\\()[]{}=17I",
                                     "iltfrxnvczjsuyXYUJLCTVF235",
                                     "oahkbdpqwmegZO0QADEGHKNPRS469",
                                     "*+?%&$#@MWB8"};
static const size_t glyph_group_lens[] = {7, 6, 14, 26, 29, 12};

static int8_t glyph_group_lut[128];
static bool glyph_group_lut_ready = false;

static void init_glyph_group_lut(void) {
  if (glyph_group_lut_ready)
    return;
  memset(glyph_group_lut, -1, sizeof(glyph_group_lut));
  for (size_t i = 0; i < sizeof(glyph_groups) / sizeof(glyph_groups[0]); i++) {
    for (const char *p = glyph_groups[i]; *p; p++)
      glyph_group_lut[(unsigned char)*p] = (int8_t)i;
  }
  glyph_group_lut_ready = true;
}

int digital_rain_glyph_group(uint32_t codepoint) {
  if (codepoint > 126 || codepoint <= 32)
    return -1;
  init_glyph_group_lut();
  return glyph_group_lut[codepoint];
}

static uint32_t mutate_glyph(const digital_rain_t *rain, uint32_t codepoint,
                             int col, int row, float time, float distance,
                             int64_t drop_gen, float face_weight) {
  int group = glyph_group_lut[codepoint];
  if (group < 0)
    return codepoint;
  // Stamp a glyph when each drop head passes (col, row, drop_gen) and hold it
  // steady down the fading tail, with rapid ticks at the glowing tip and sparse
  // Matrix-style mid-trail glitch flips.
  uint64_t cell = rain_cell_index(col, row);
  uint32_t gen_u = (uint32_t)(uint64_t)drop_gen;
  uint64_t gen_mix =
      ((uint64_t)ascii_random_at(rain->glyph_stream, gen_u) << 32) |
      (uint64_t)ascii_random_at(cell, gen_u);
  uint64_t stamp_key = rain->glyph_stream ^ cell ^ gen_mix;
  uint32_t cycle = 0;
  if (distance < 1.5f) {
    cycle = (uint32_t)floorf(time * 10.0f);
  } else {
    float glitch_roll = ascii_random_unit(stamp_key, 1);
    float glitch_prob = face_weight > 0.35f ? 0.05f : 0.14f;
    if (glitch_roll < glitch_prob) {
      float rate = 0.6f + 0.9f * ascii_random_unit(stamp_key, 2);
      float offset = ascii_random_unit(stamp_key, 3) * 11.0f;
      cycle = 1u + (uint32_t)floorf(time * rate + offset);
    }
  }
  uint32_t hash = ascii_random_at(stamp_key, cycle);
  const char *choices = glyph_groups[group];
  return (uint8_t)choices[hash % glyph_group_lens[group]];
}

static void init_rain_column(digital_rain_column_t *column,
                             uint64_t column_stream, int col) {
  uint64_t index = (uint64_t)col * 7u;
  column->time_offset = ascii_random_unit(column_stream, index) * 1000.0f;
  column->phase_offset =
      ascii_random_unit(column_stream, index + 2) * (float)M_PI * 2.0f;
  float layer_roll = ascii_random_unit(column_stream, index + 5);
  float depth_roll = ascii_random_unit(column_stream, index + 6);
  if (col == 0 || layer_roll >= 0.48f) {
    // Foreground layer: faster, brighter emerald with phosphor-bloom tips.
    column->depth = col == 0 ? 1.0f : (0.86f + 0.14f * depth_roll);
    column->speed_multiplier =
        0.82f + 0.40f * ascii_random_unit(column_stream, index + 1);
    column->length_multiplier =
        0.75f + 0.55f * ascii_random_unit(column_stream, index + 3);
    column->gap_multiplier =
        1.30f + 0.95f * ascii_random_unit(column_stream, index + 4);
  } else {
    // Distant parallax layer: slower, dimmer deep-green curtains with wider
    // black negative space between streaks.
    column->depth = 0.42f + 0.22f * depth_roll;
    column->speed_multiplier =
        0.58f + 0.28f * ascii_random_unit(column_stream, index + 1);
    column->length_multiplier =
        0.58f + 0.38f * ascii_random_unit(column_stream, index + 3);
    column->gap_multiplier =
        1.55f + 0.95f * ascii_random_unit(column_stream, index + 4);
  }
}

static void free_subject_masks(digital_rain_t *rain) {
  SAFE_FREE(rain->bg_r);
  SAFE_FREE(rain->bg_g);
  SAFE_FREE(rain->bg_b);
  SAFE_FREE(rain->cell_luma);
  SAFE_FREE(rain->subject_mask);
  SAFE_FREE(rain->face_mask);
  SAFE_FREE(rain->edge_mask);
  SAFE_FREE(rain->mask_scratch);
  rain->has_subject_masks = false;
  rain->bg_initialized = false;
}

static bool ensure_subject_masks(digital_rain_t *rain) {
  if (rain->bg_r && rain->subject_mask && rain->face_mask && rain->edge_mask &&
      rain->mask_scratch) {
    return true;
  }
  size_t grid_size = (size_t)rain->num_columns * (size_t)rain->num_rows;
  if (grid_size == 0)
    return false;
  rain->bg_r = SAFE_CALLOC(grid_size, sizeof(float), float *);
  rain->bg_g = SAFE_CALLOC(grid_size, sizeof(float), float *);
  rain->bg_b = SAFE_CALLOC(grid_size, sizeof(float), float *);
  rain->cell_luma = SAFE_CALLOC(grid_size, sizeof(float), float *);
  rain->subject_mask = SAFE_CALLOC(grid_size, sizeof(float), float *);
  rain->face_mask = SAFE_CALLOC(grid_size, sizeof(float), float *);
  rain->edge_mask = SAFE_CALLOC(grid_size, sizeof(float), float *);
  rain->mask_scratch = SAFE_CALLOC(grid_size, sizeof(float), float *);
  if (!rain->bg_r || !rain->bg_g || !rain->bg_b || !rain->cell_luma ||
      !rain->subject_mask || !rain->face_mask || !rain->edge_mask ||
      !rain->mask_scratch) {
    free_subject_masks(rain);
    return false;
  }
  rain->bg_initialized = false;
  return true;
}

static void blur_grid_3x3(float *data, float *scratch, int cols, int rows) {
  if (cols <= 2 || rows <= 2)
    return;
  // Horizontal 3-tap pass [1, 2, 1] / 4
  for (int r = 0; r < rows; r++) {
    size_t base = (size_t)r * (size_t)cols;
    scratch[base] = (data[base] * 3.0f + data[base + 1]) * 0.25f;
    for (int c = 1; c < cols - 1; c++) {
      scratch[base + (size_t)c] =
          (data[base + (size_t)c - 1] + data[base + (size_t)c] * 2.0f +
           data[base + (size_t)c + 1]) *
          0.25f;
    }
    scratch[base + (size_t)cols - 1] =
        (data[base + (size_t)cols - 2] + data[base + (size_t)cols - 1] * 3.0f) *
        0.25f;
  }
  // Vertical 3-tap pass [1, 2, 1] / 4
  for (int r = 0; r < rows; r++) {
    int r_up = r > 0 ? r - 1 : 0;
    int r_dn = r + 1 < rows ? r + 1 : rows - 1;
    size_t dst_base = (size_t)r * (size_t)cols;
    size_t up_base = (size_t)r_up * (size_t)cols;
    size_t dn_base = (size_t)r_dn * (size_t)cols;
    for (int c = 0; c < cols; c++) {
      data[dst_base + (size_t)c] =
          (scratch[up_base + (size_t)c] + scratch[dst_base + (size_t)c] * 2.0f +
           scratch[dn_base + (size_t)c]) *
          0.25f;
    }
  }
}

/* ============================================================================
 * Initialization and Cleanup
 * ============================================================================
 */

digital_rain_t *digital_rain_init(int num_columns, int num_rows) {
  if (num_columns <= 0 || num_rows <= 0) {
    log_error("invalid dimensions %dx%d", num_columns, num_rows);
    return NULL;
  }

  digital_rain_t *rain =
      SAFE_CALLOC(1, sizeof(digital_rain_t), digital_rain_t *);
  if (!rain) {
    log_error("failed to allocate context");
    return NULL;
  }
  defer_named(release_rain, SAFE_FREE(rain));

  rain->num_columns = num_columns;
  rain->num_rows = num_rows;

  // Allocate column state array
  rain->columns =
      SAFE_CALLOC((size_t)num_columns, sizeof(digital_rain_column_t),
                  digital_rain_column_t *);
  if (!rain->columns) {
    log_error("failed to allocate column array");
    return NULL;
  }
  defer_named(release_columns, SAFE_FREE(rain->columns));

  // Allocate previous brightness array
  size_t grid_size = (size_t)num_columns * (size_t)num_rows;
  rain->previous_brightness = SAFE_CALLOC(grid_size, sizeof(float), float *);
  if (!rain->previous_brightness) {
    log_error("failed to allocate brightness array");
    return NULL;
  }

  rain->column_stream = ascii_random_stream(UINT64_C(0x5241494e));
  rain->glyph_stream = ascii_random_stream(UINT64_C(0x5241494e474c5950));
  // Initialize per-column random offsets and depth layers
  for (int col = 0; col < num_columns; col++) {
    init_rain_column(&rain->columns[col], rain->column_stream, col);
  }

  // Set default parameters
  rain->fall_speed = DIGITAL_RAIN_DEFAULT_FALL_SPEED;
  rain->raindrop_length = DIGITAL_RAIN_DEFAULT_RAINDROP_LENGTH;
  rain->brightness_decay = DIGITAL_RAIN_DEFAULT_BRIGHTNESS_DECAY;
  rain->animation_speed = DIGITAL_RAIN_DEFAULT_ANIMATION_SPEED;
  rain->color_r = DIGITAL_RAIN_DEFAULT_COLOR_R;
  rain->color_g = DIGITAL_RAIN_DEFAULT_COLOR_G;
  rain->color_b = DIGITAL_RAIN_DEFAULT_COLOR_B;
  rain->cursor_brightness = DIGITAL_RAIN_DEFAULT_CURSOR_BRIGHTNESS;
  rain->rainbow_mode = false;
  rain->first_frame = true;
  rain->time = 0.0f;

  animation_init(
      &rain->animation, "digital_rain",
      (animation_config_t){.type = ANIMATION_DIGITAL_RAIN,
                           .fps = 60,
                           .speed = 1,
                           .hidden_policy = ANIMATION_HIDDEN_CONTINUE});
  animation_sample_t initial;
  animation_update(&rain->animation, 0, &initial);
  log_info("Digital rain initialized: %dx%d grid", num_columns, num_rows);
  defer_cancel(release_columns);
  defer_cancel(release_rain);
  return rain;
}

void digital_rain_destroy(digital_rain_t *rain) {
  if (!rain) {
    return;
  }

  animation_destroy(&rain->animation);
  free_subject_masks(rain);
  SAFE_FREE(rain->columns);
  SAFE_FREE(rain->previous_brightness);
  SAFE_FREE(rain);
}

bool digital_rain_resize(digital_rain_t *rain, int num_columns, int num_rows) {
  if (!rain || num_columns <= 0 || num_rows <= 0) {
    return false;
  }
  if (rain->num_columns == num_columns && rain->num_rows == num_rows) {
    return true;
  }

  size_t new_grid_size = 0;
  if (ckd_mul(&new_grid_size, (size_t)num_columns, (size_t)num_rows)) {
    return false;
  }

  digital_rain_column_t *new_columns =
      SAFE_CALLOC((size_t)num_columns, sizeof(digital_rain_column_t),
                  digital_rain_column_t *);
  if (!new_columns) {
    return false;
  }
  float *new_brightness = SAFE_CALLOC(new_grid_size, sizeof(float), float *);
  if (!new_brightness) {
    SAFE_FREE(new_columns);
    return false;
  }

  int copy_cols =
      num_columns < rain->num_columns ? num_columns : rain->num_columns;
  int copy_rows = num_rows < rain->num_rows ? num_rows : rain->num_rows;
  if (copy_cols > 0 && rain->columns) {
    memcpy(new_columns, rain->columns,
           (size_t)copy_cols * sizeof(digital_rain_column_t));
  }
  for (int col = copy_cols; col < num_columns; col++) {
    init_rain_column(&new_columns[col], rain->column_stream, col);
  }
  if (copy_cols > 0 && copy_rows > 0 && rain->previous_brightness) {
    for (int r = 0; r < copy_rows; r++) {
      memcpy(new_brightness + (size_t)r * (size_t)num_columns,
             rain->previous_brightness + (size_t)r * (size_t)rain->num_columns,
             (size_t)copy_cols * sizeof(float));
    }
  }

  SAFE_FREE(rain->columns);
  SAFE_FREE(rain->previous_brightness);
  rain->columns = new_columns;
  rain->previous_brightness = new_brightness;
  rain->num_columns = num_columns;
  rain->num_rows = num_rows;

  // Release subject workspaces so they reallocate cleanly at the new size.
  free_subject_masks(rain);
  return true;
}

void digital_rain_update_subject(digital_rain_t *rain, const rgb_pixel_t *rgb,
                                 int src_w, int src_h,
                                 const face_follow_rect_t *faces,
                                 size_t num_faces, bool flip_x, bool flip_y) {
  if (!rain)
    return;
  if (!rgb || src_w <= 0 || src_h <= 0) {
    rain->has_subject_masks = false;
    return;
  }
  if (!ensure_subject_masks(rain))
    return;

  const int cols = rain->num_columns;
  const int rows = rain->num_rows;
  const size_t grid_size = (size_t)cols * (size_t)rows;

  // 1. Sample RGB onto the rain grid and estimate room-wall color from borders.
  float border_r = 0.0f, border_g = 0.0f, border_b = 0.0f;
  int border_count = 0;
  for (int r = 0; r < rows; r++) {
    int sy = (int)(((int64_t)r * (int64_t)src_h + src_h / 2) / rows);
    if (sy >= src_h)
      sy = src_h - 1;
    if (flip_y)
      sy = src_h - 1 - sy;
    const rgb_pixel_t *src_row = rgb + (size_t)sy * (size_t)src_w;
    size_t base = (size_t)r * (size_t)cols;
    for (int c = 0; c < cols; c++) {
      int sx = (int)(((int64_t)c * (int64_t)src_w + src_w / 2) / cols);
      if (sx >= src_w)
        sx = src_w - 1;
      if (flip_x)
        sx = src_w - 1 - sx;
      const rgb_pixel_t px = src_row[sx];
      size_t idx = base + (size_t)c;
      float pr = (float)px.r;
      float pg = (float)px.g;
      float pb = (float)px.b;
      rain->cell_luma[idx] =
          (0.2126f * pr + 0.7152f * pg + 0.0722f * pb) * (1.0f / 255.0f);
      if (!rain->bg_initialized) {
        rain->bg_r[idx] = pr;
        rain->bg_g[idx] = pg;
        rain->bg_b[idx] = pb;
      }
      if (r < 2 || c < 3 || c >= cols - 3) {
        border_r += pr;
        border_g += pg;
        border_b += pb;
        border_count++;
      }
    }
  }
  if (border_count > 0) {
    float inv_border = 1.0f / (float)border_count;
    border_r *= inv_border;
    border_g *= inv_border;
    border_b *= inv_border;
  }

  // 2. Compute 3x3 Sobel edge magnitude on cell luminance.
  memset(rain->edge_mask, 0, grid_size * sizeof(float));
  for (int r = 1; r < rows - 1; r++) {
    size_t up = (size_t)(r - 1) * (size_t)cols;
    size_t mid = (size_t)r * (size_t)cols;
    size_t dn = (size_t)(r + 1) * (size_t)cols;
    for (int c = 1; c < cols - 1; c++) {
      float tl = rain->cell_luma[up + (size_t)c - 1];
      float tc = rain->cell_luma[up + (size_t)c];
      float tr = rain->cell_luma[up + (size_t)c + 1];
      float ml = rain->cell_luma[mid + (size_t)c - 1];
      float mr = rain->cell_luma[mid + (size_t)c + 1];
      float bl = rain->cell_luma[dn + (size_t)c - 1];
      float bc = rain->cell_luma[dn + (size_t)c];
      float br = rain->cell_luma[dn + (size_t)c + 1];
      float gx = -tl + tr - 2.0f * ml + 2.0f * mr - bl + br;
      float gy = -tl - 2.0f * tc - tr + bl + 2.0f * bc + br;
      float mag = sqrtf(gx * gx + gy * gy) * 0.25f;
      float edge = (mag - 0.06f) * (1.0f / 0.26f);
      rain->edge_mask[mid + (size_t)c] =
          edge <= 0.0f ? 0.0f : (edge >= 1.0f ? 1.0f : edge);
    }
  }

  // 3. Smoothly track the primary face (plus any extra detected faces) so
  //    momentary detection misses never pop the face/body silhouette.
  if (faces && num_faces > 0) {
    face_follow_rect_t best = faces[0];
    float best_area = best.w * best.h;
    for (size_t i = 1; i < num_faces; i++) {
      float area = faces[i].w * faces[i].h;
      if (area > best_area) {
        best = faces[i];
        best_area = area;
      }
    }
    if (flip_x)
      best.x = 1.0f - best.x - best.w;
    if (flip_y)
      best.y = 1.0f - best.y - best.h;
    if (rain->tracked_face_strength <= 0.05f) {
      rain->tracked_face = best;
    } else {
      const float blend = 0.28f;
      rain->tracked_face.x += (best.x - rain->tracked_face.x) * blend;
      rain->tracked_face.y += (best.y - rain->tracked_face.y) * blend;
      rain->tracked_face.w += (best.w - rain->tracked_face.w) * blend;
      rain->tracked_face.h += (best.h - rain->tracked_face.h) * blend;
    }
    rain->tracked_face_strength = 1.0f;
  } else if (rain->tracked_face_strength > 0.0f) {
    rain->tracked_face_strength =
        fmaxf(0.0f, rain->tracked_face_strength - 0.015f);
  }

  const bool have_face = rain->tracked_face_strength > 0.05f &&
                         rain->tracked_face.w > 0.01f &&
                         rain->tracked_face.h > 0.01f;
  const float fcx = rain->tracked_face.x + rain->tracked_face.w * 0.5f;
  const float fcy = rain->tracked_face.y + rain->tracked_face.h * 0.5f;
  const float frx = fmaxf(0.04f, rain->tracked_face.w * 0.62f);
  const float fry = fmaxf(0.05f, rain->tracked_face.h * 0.72f);
  const float inv_frx = 1.0f / frx;
  const float inv_fry = 1.0f / fry;
  const float inv_cols = 1.0f / (float)cols;
  const float inv_rows = 1.0f / (float)rows;

  // 4. Fuse face ellipse, anatomical head-and-shoulders body prior, motion vs
  //    background EMA, border-wall contrast, and Sobel edges.
  for (int r = 0; r < rows; r++) {
    float ny = ((float)r + 0.5f) * inv_rows;
    int sy = (int)(((int64_t)r * (int64_t)src_h + src_h / 2) / rows);
    if (sy >= src_h)
      sy = src_h - 1;
    if (flip_y)
      sy = src_h - 1 - sy;
    const rgb_pixel_t *src_row = rgb + (size_t)sy * (size_t)src_w;
    size_t base = (size_t)r * (size_t)cols;

    for (int c = 0; c < cols; c++) {
      float nx = ((float)c + 0.5f) * inv_cols;
      int sx = (int)(((int64_t)c * (int64_t)src_w + src_w / 2) / cols);
      if (sx >= src_w)
        sx = src_w - 1;
      if (flip_x)
        sx = src_w - 1 - sx;
      const rgb_pixel_t px = src_row[sx];
      size_t idx = base + (size_t)c;

      float face_w = 0.0f;
      float body_prior = 0.0f;
      if (have_face) {
        float dx = (nx - fcx) * inv_frx;
        float dy = (ny - fcy) * inv_fry;
        float dist2 = dx * dx + dy * dy;
        if (dist2 < 1.35f) {
          float falloff = 1.0f - dist2 * (1.0f / 1.35f);
          face_w = falloff * falloff * rain->tracked_face_strength;
        }
        // Head/hair crown slightly above face + shoulders/torso below face.
        float head_top = rain->tracked_face.y - rain->tracked_face.h * 0.38f;
        float chin_y = rain->tracked_face.y + rain->tracked_face.h * 0.92f;
        if (ny >= head_top && ny <= chin_y) {
          float hdx = (nx - fcx) / fmaxf(0.05f, rain->tracked_face.w * 0.78f);
          float hdy = (ny - (head_top + chin_y) * 0.5f) /
                      fmaxf(0.05f, (chin_y - head_top) * 0.55f);
          float hd2 = hdx * hdx + hdy * hdy;
          if (hd2 < 1.15f)
            body_prior = fmaxf(body_prior, (1.0f - hd2 * (1.0f / 1.15f)) *
                                               rain->tracked_face_strength);
        } else if (ny > chin_y) {
          float torso_t = fminf(
              1.0f, (ny - chin_y) / fmaxf(0.10f, rain->tracked_face.h * 1.4f));
          // Neck narrows briefly then widens smoothly across shoulders & torso.
          float half_w =
              rain->tracked_face.w * (0.55f + 1.35f * sqrtf(torso_t));
          float tdx = fabsf(nx - fcx) / fmaxf(0.06f, half_w);
          if (tdx < 1.15f) {
            float torso_w = (1.0f - tdx * (1.0f / 1.15f));
            body_prior = fmaxf(body_prior, torso_w * torso_w * 0.90f *
                                               rain->tracked_face_strength);
          }
        }
      }

      // Extra detected faces (multi-person webcam)
      if (faces && num_faces > 1) {
        for (size_t i = 0; i < num_faces; i++) {
          float fx = flip_x ? (1.0f - faces[i].x - faces[i].w) : faces[i].x;
          float fy = flip_y ? (1.0f - faces[i].y - faces[i].h) : faces[i].y;
          float ex = (nx - (fx + faces[i].w * 0.5f)) /
                     fmaxf(0.04f, faces[i].w * 0.62f);
          float ey = (ny - (fy + faces[i].h * 0.5f)) /
                     fmaxf(0.05f, faces[i].h * 0.72f);
          float d2 = ex * ex + ey * ey;
          if (d2 < 1.35f) {
            float w = 1.0f - d2 * (1.0f / 1.35f);
            face_w = fmaxf(face_w, w * w);
          }
        }
      }

      float pr = (float)px.r, pg = (float)px.g, pb = (float)px.b;
      float diff_bg =
          (fabsf(pr - rain->bg_r[idx]) + fabsf(pg - rain->bg_g[idx]) +
           fabsf(pb - rain->bg_b[idx])) *
          (1.0f / 255.0f);
      float diff_border =
          (fabsf(pr - border_r) + fabsf(pg - border_g) + fabsf(pb - border_b)) *
          (1.0f / 255.0f);
      float motion_fg =
          fminf(1.0f, fmaxf(0.0f, (diff_bg - 0.14f) * (1.0f / 0.36f)));
      // Center-weighted border contrast separates a seated person from a plain
      // room wall even before any motion occurs or if face detection misses.
      float cx_bias = 1.0f - fabsf(nx - 0.5f) * 1.45f;
      float cy_bias = ny > 0.12f ? 1.0f : ny * (1.0f / 0.12f);
      float center_w = fmaxf(0.0f, cx_bias) * cy_bias;
      float border_fg =
          fminf(1.0f, fmaxf(0.0f, (diff_border - 0.24f) * (1.0f / 0.45f))) *
          center_w;

      float edge = rain->edge_mask[idx];
      float raw_subject = fmaxf(
          face_w, fmaxf(body_prior * (0.68f + 0.32f * fmaxf(border_fg, edge)),
                        fmaxf(motion_fg * 0.42f * center_w,
                              fmaxf(border_fg * 0.45f,
                                    edge * (0.35f + 0.40f * center_w)))));
      raw_subject = fminf(1.0f, fmaxf(0.0f, raw_subject));

      if (!rain->bg_initialized) {
        rain->subject_mask[idx] = raw_subject;
        rain->face_mask[idx] = face_w;
      } else {
        // Fast response on appearing foreground/edges, smooth decay on leaving.
        float s_alpha = raw_subject > rain->subject_mask[idx] ? 0.38f : 0.14f;
        rain->subject_mask[idx] +=
            (raw_subject - rain->subject_mask[idx]) * s_alpha;
        float f_alpha = face_w > rain->face_mask[idx] ? 0.42f : 0.18f;
        rain->face_mask[idx] += (face_w - rain->face_mask[idx]) * f_alpha;
        // Slowly adapt static room background only outside foreground regions.
        if (rain->subject_mask[idx] < 0.25f) {
          const float bg_lr = 0.015f;
          rain->bg_r[idx] += (pr - rain->bg_r[idx]) * bg_lr;
          rain->bg_g[idx] += (pg - rain->bg_g[idx]) * bg_lr;
          rain->bg_b[idx] += (pb - rain->bg_b[idx]) * bg_lr;
        }
      }
    }
  }

  blur_grid_3x3(rain->subject_mask, rain->mask_scratch, cols, rows);
  blur_grid_3x3(rain->face_mask, rain->mask_scratch, cols, rows);
  rain->bg_initialized = true;
  rain->has_subject_masks = true;
}

void digital_rain_reset(digital_rain_t *rain) {
  if (!rain) {
    return;
  }

  animation_reset(&rain->animation);
  rain->animation_timestamp_ns = 0;
  rain->animation_frame = 0;
  animation_sample_t initial;
  animation_update(&rain->animation, 0, &initial);
  rain->time = 0.0f;
  rain->first_frame = true;

  // Clear previous brightness
  size_t grid_size = (size_t)rain->num_columns * (size_t)rain->num_rows;
  memset(rain->previous_brightness, 0, grid_size * sizeof(float));
}

/* ============================================================================
 * Parameter Adjustment
 * ============================================================================
 */

void digital_rain_set_fall_speed(digital_rain_t *rain, float speed) {
  if (rain) {
    rain->fall_speed = speed;
  }
}

void digital_rain_set_raindrop_length(digital_rain_t *rain, float length) {
  if (rain) {
    rain->raindrop_length = length;
  }
}

void digital_rain_set_color(digital_rain_t *rain, uint8_t r, uint8_t g,
                            uint8_t b) {
  if (rain) {
    rain->color_r = r;
    rain->color_g = g;
    rain->color_b = b;
  }
}

void digital_rain_set_color_from_filter(digital_rain_t *rain,
                                        color_filter_t filter) {
  if (!rain) {
    return;
  }

  // If no filter is set, use default Matrix green
  if (filter == COLOR_FILTER_NONE) {
    rain->rainbow_mode = false;
    digital_rain_set_color(rain, DIGITAL_RAIN_DEFAULT_COLOR_R,
                           DIGITAL_RAIN_DEFAULT_COLOR_G,
                           DIGITAL_RAIN_DEFAULT_COLOR_B);
    return;
  }

  // Rainbow mode: enable dynamic color cycling
  if (filter == COLOR_FILTER_RAINBOW) {
    rain->rainbow_mode = true;
    // Set initial color to red (will be overridden during rendering)
    digital_rain_set_color(rain, 255, 0, 0);
    return;
  }

  // Get color from filter metadata
  rain->rainbow_mode = false;
  const color_filter_def_t *filter_def = color_filter_get_metadata(filter);
  if (filter_def) {
    digital_rain_set_color(rain, filter_def->r, filter_def->g, filter_def->b);
  }
}

/* ============================================================================
 * Frame Processing
 * ============================================================================
 */

/**
 * Parse ANSI truecolor sequence and extract RGB values
 * Returns pointer after sequence, or NULL if not a color sequence
 * Sets r, g, b to parsed values if found
 */
static const char *parse_ansi_color(const char *str, int *r, int *g, int *b,
                                    bool *is_foreground) {
  if (*str != '\033') {
    return NULL;
  }

  const char *p = str + 1;
  if (*p != '[') {
    return NULL;
  }
  p++; // Skip [

  // Check for foreground (38) or background (48) truecolor
  if (*p == '3' && *(p + 1) == '8') {
    *is_foreground = true;
    p += 2;
  } else if (*p == '4' && *(p + 1) == '8') {
    *is_foreground = false;
    p += 2;
  } else {
    return NULL;
  }

  // Expect ";2;" for RGB mode
  if (*p != ';' || *(p + 1) != '2' || *(p + 2) != ';') {
    return NULL;
  }
  p += 3;

  // Parse R
  *r = 0;
  while (*p >= '0' && *p <= '9') {
    *r = *r * 10 + (*p - '0');
    p++;
  }
  if (*p != ';')
    return NULL;
  p++;

  // Parse G
  *g = 0;
  while (*p >= '0' && *p <= '9') {
    *g = *g * 10 + (*p - '0');
    p++;
  }
  if (*p != ';')
    return NULL;
  p++;

  // Parse B
  *b = 0;
  while (*p >= '0' && *p <= '9') {
    *b = *b * 10 + (*p - '0');
    p++;
  }
  if (*p != 'm')
    return NULL;
  p++;

  return p;
}

/**
 * Skip ANSI escape sequences in a string
 * Returns pointer to next character after the sequence
 */
static const char *skip_ansi_sequence(const char *str) {
  if (*str != '\033') {
    return str;
  }

  str++; // Skip ESC

  if (*str == '[') {
    str++; // Skip [
    // Skip until we find a terminator (@ through ~)
    while (*str && !(*str >= '@' && *str <= '~')) {
      str++;
    }
    if (*str) {
      str++; // Skip terminator
    }
  }

  return str;
}

/**
 * Parse a CSI REP sequence (\033[<count>b).
 * Returns pointer after 'b' if the sequence is a CSI REP sequence, or NULL if
 * it is not a REP sequence. Sets *overflow to true if the parameter overflows.
 */
static const char *parse_ansi_rep(const char *str, uint32_t *repeat_count,
                                  bool *overflow) {
  *overflow = false;
  if (*str != '\033' || str[1] != '[') {
    return NULL;
  }

  const char *p = str + 2;
  uint32_t value = 0;
  bool has_digits = false;
  bool param_overflow = false;
  while (*p >= '0' && *p <= '9') {
    uint32_t digit = (uint32_t)(*p - '0');
    if (ckd_mul(&value, value, 10u) || ckd_add(&value, value, digit)) {
      param_overflow = true;
    }
    has_digits = true;
    p++;
  }
  if (*p != 'b') {
    return NULL;
  }
  if (param_overflow) {
    *overflow = true;
    return p + 1;
  }
  *repeat_count = (has_digits && value > 0) ? value : 1u;
  return p + 1;
}

static inline void emit_rain_color(outbuf_t *out, const digital_rain_t *rain,
                                   float brightness, float head, float light,
                                   bool foreground) {
  // Punch leading heads up to ~0.43 whitening so they trigger terminal.c's
  // phosphor bloom (r/g/b > 64 and g > 200) while preserving green saturation.
  float white = fminf(0.43f, head * rain->cursor_brightness * 0.28f);
  float head_light = light + head * (1.0f - light) * 0.35f;
  float level = fminf(1.0f, brightness + head * 0.30f) * head_light;
  int r = (int)((rain->color_r + (255 - rain->color_r) * white) * level);
  int g = (int)((rain->color_g + (255 - rain->color_g) * white) * level);
  int b = (int)((rain->color_b + (255 - rain->color_b) * white) * level);
  uint8_t ur = (uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
  uint8_t ug = (uint8_t)(g < 0 ? 0 : (g > 255 ? 255 : g));
  uint8_t ub = (uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b));
  if (foreground)
    emit_set_truecolor_fg(out, ur, ug, ub);
  else
    emit_set_truecolor_bg(out, ur, ug, ub);
}

static inline void emit_rain_cell(
    outbuf_t *out, digital_rain_t *rain, const rain_column_frame_t *col_frames,
    int col, int row, float sim_time, float alpha_attack, float alpha_decay,
    float fg_luma_sqrt, float background_luminance, bool has_background,
    const char *glyph_bytes, int glyph_len, uint32_t codepoint,
    uint32_t promo_hi, uint32_t promo_lo, bool *colored) {
  float head = 0.0f;
  float distance = 100.0f;
  int64_t drop_gen = 0;
  float rain_val = (col >= 0 && col < rain->num_columns)
                       ? rain_column_brightness(&col_frames[col], row, &head,
                                                &distance, &drop_gen)
                       : 0.0f;

  float target_brightness = rain_val;
  float effective_light = 0.35f + 0.65f * fg_luma_sqrt;
  float face_w = 0.0f;
  float subject_w = 0.0f;

  if (row < rain->num_rows && col < rain->num_columns) {
    size_t idx = (size_t)row * (size_t)rain->num_columns + (size_t)col;
    if (rain->has_subject_masks) {
      subject_w = rain->subject_mask[idx];
      face_w = rain->face_mask[idx];
      float edge = rain->edge_mask[idx];
      float presence = fmaxf(subject_w, face_w);

      // Background stays vibrant classic sparse Matrix rain with pure-black
      // gaps regardless of whether the room wall is dark or bright; body
      // silhouette condenses rain + glowing contours; face preserves full
      // tonal shading.
      float bg_light = 0.78f + 0.18f * fg_luma_sqrt;
      float fg_light_subject = 0.45f + 0.55f * fg_luma_sqrt;
      effective_light = bg_light + (fg_light_subject - bg_light) * presence;

      float rain_boost = rain_val * (1.0f + 0.35f * subject_w);
      float body_floor = subject_w * (0.09f + 0.26f * fg_luma_sqrt);
      float face_floor = face_w * (0.24f + 0.62f * fg_luma_sqrt);
      float edge_glow =
          edge * (0.28f + 0.52f * rain_val) * (0.40f + 0.60f * fg_luma_sqrt);
      target_brightness = fminf(
          1.0f, fmaxf(fmaxf(rain_boost, body_floor), face_floor) + edge_glow);
    }

    float brightness = target_brightness;
    if (!rain->first_frame) {
      float prev = rain->previous_brightness[idx];
      float a = target_brightness > prev ? alpha_attack : alpha_decay;
      brightness = prev + (target_brightness - prev) * a;
    }
    rain->previous_brightness[idx] = brightness;
    target_brightness = brightness;
  }

  // In subject-aware webcam mode, promote spaces and faint dots inside active
  // falling background raindrops to richer Matrix symbols chosen strictly from
  // glyph groups already present in the input frame so dark rooms still display
  // bold vertical streams while custom, Unicode, and half-block frame contracts
  // never receive off-palette glyphs.
  uint32_t emit_cp = codepoint;
  int emit_len = glyph_len;
  if (rain->has_subject_masks && !has_background && subject_w < 0.35f &&
      (rain_val > 0.14f || head > 0.12f) && emit_len == 1 &&
      (emit_cp == ' ' ||
       (emit_cp > 32 && emit_cp < 127 && glyph_group_lut[emit_cp] <= 1))) {
    uint32_t promoted =
        (rain_val > 0.45f || head > 0.30f) ? promo_hi : promo_lo;
    if (promoted != 0) {
      emit_cp = promoted;
    }
  }

  if (emit_len == 1 && emit_cp == ' ' && !has_background) {
    ob_putc(out, ' ');
    return;
  }

  // Pure-black whitespace in inter-drop gaps (zero wasted ink while preserving
  // character groups for tests and terminal contracts).
  if (target_brightness < 0.02f && head < 0.02f && !has_background) {
    emit_set_truecolor_fg(out, 0, 0, 0);
    *colored = true;
  } else {
    emit_rain_color(out, rain, target_brightness, head, effective_light, true);
    *colored = true;
    if (has_background)
      emit_rain_color(out, rain, target_brightness, head, background_luminance,
                      false);
  }

  if (emit_len == 1 && emit_cp > 32 && emit_cp < 127) {
    ob_putc(out, (char)mutate_glyph(rain, emit_cp, col, row, sim_time, distance,
                                    drop_gen, face_w));
  } else {
    ob_write(out, glyph_bytes, (size_t)emit_len);
  }
}

char *digital_rain_apply(digital_rain_t *rain, const char *frame,
                         float delta_time) {
  if (!rain || !frame || !isfinite(delta_time) || delta_time < 0 ||
      (double)delta_time * 1e9 >=
          (double)(UINT64_MAX - rain->animation_timestamp_ns))
    return NULL;
  if (animation_set_speed(&rain->animation, rain->animation_speed) !=
      ASCIICHAT_OK)
    return NULL;
  uint64_t now =
      rain->animation_timestamp_ns + (uint64_t)((double)delta_time * 1e9);
  now = ascii_random_animation_time(&rain->animation_frame,
                                    (unsigned)GET_OPTION(fps), now);
  animation_sample_t sample;
  if (animation_update(&rain->animation, now, &sample) != ASCIICHAT_OK)
    return NULL;
  rain->animation_timestamp_ns = now;
  char *output = NULL;
  animation_target_t target = {
      .type = ANIMATION_TARGET_ANSI,
      .ansi = {.input = frame, .out = &output, .rain = rain}};
  if (animation_apply(&sample, &target) != ASCIICHAT_OK)
    return NULL;
  return output;
}

char *digital_rain_render_at(digital_rain_t *rain, const char *frame,
                             float seconds) {
  if (!rain || !frame) {
    log_error("NULL parameter");
    return NULL;
  }

  if (!isfinite(seconds) || seconds < 0)
    return NULL;
  float elapsed = fmaxf(0.0f, seconds - rain->time);
  rain->time = seconds;
  float sim_time = seconds;
  // Asymmetric attack/decay: heads snap bright sharply while trails fade
  // smoothly, remaining strictly time-step invariant across frame rates.
  float decay = fminf(1.0f, fmaxf(0.0f, rain->brightness_decay));
  float attack = fminf(1.0f, decay * 6.0f + 0.45f);
  if (decay <= 0.0f)
    attack = 0.0f;
  float alpha_decay =
      elapsed > 0 ? 1.0f - powf(1.0f - decay, elapsed * 60.0f) : 0.0f;
  float alpha_attack =
      elapsed > 0 ? 1.0f - powf(1.0f - attack, elapsed * 60.0f) : 0.0f;

  if (rain->rainbow_mode)
    color_filter_calculate_rainbow(sim_time, &rain->color_r, &rain->color_g,
                                   &rain->color_b);

  size_t input_len = strlen(frame);
  size_t grid_cells = 0;
  size_t initial_capacity = 1024;
  if (!ckd_mul(&grid_cells, (size_t)rain->num_columns,
               (size_t)rain->num_rows)) {
    size_t grid_bytes = 0;
    if (!ckd_mul(&grid_bytes, grid_cells, 24u) &&
        !ckd_add(&grid_bytes, grid_bytes, 1024u))
      initial_capacity = grid_bytes;
  }
  size_t input_estimate = 0;
  if (!ckd_mul(&input_estimate, input_len, 4u) &&
      !ckd_add(&input_estimate, input_estimate, 1024u) &&
      input_estimate > initial_capacity)
    initial_capacity = input_estimate;

  outbuf_t out = {0};
  ob_reserve(&out, initial_capacity);
  if (!out.buf)
    return NULL;
  defer_named(release_output, SAFE_FREE(out.buf));

  init_glyph_group_lut();

  uint32_t promo_hi = 0;
  uint32_t promo_lo = 0;
  if (rain->has_subject_masks) {
    unsigned present_groups = 0;
    for (const char *p = frame; *p;) {
      if (*p == '\033') {
        p = skip_ansi_sequence(p);
        continue;
      }
      unsigned char ch = (unsigned char)*p++;
      if (ch > 32 && ch < 127) {
        int g = glyph_group_lut[ch];
        if (g >= 0) {
          present_groups |= 1u << (unsigned)g;
          if ((present_groups & ((1u << 3) | (1u << 4))) ==
              ((1u << 3) | (1u << 4))) {
            break;
          }
        }
      }
    }
    if (present_groups & (1u << 4))
      promo_hi = 'o';
    else if (present_groups & (1u << 5))
      promo_hi = '#';
    else if (present_groups & (1u << 3))
      promo_hi = 'x';
    else if (present_groups & (1u << 2))
      promo_hi = '!';

    if (present_groups & (1u << 3))
      promo_lo = 'x';
    else if (present_groups & (1u << 4))
      promo_lo = 'o';
    else if (present_groups & (1u << 2))
      promo_lo = '!';
    else if (present_groups & (1u << 5))
      promo_lo = '#';
  }

  // Precompute per-column wave parameters once per frame instead of per cell.
  rain_column_frame_t stack_cols[512];
  rain_column_frame_t *col_frames = stack_cols;
  rain_column_frame_t *heap_cols = NULL;
  if (rain->num_columns > (int)(sizeof(stack_cols) / sizeof(stack_cols[0]))) {
    heap_cols = SAFE_MALLOC((size_t)rain->num_columns * sizeof(*heap_cols),
                            rain_column_frame_t *);
    if (!heap_cols)
      return NULL;
    col_frames = heap_cols;
  }
  defer(SAFE_FREE(heap_cols));

  for (int c = 0; c < rain->num_columns; c++) {
    const digital_rain_column_t *column = &rain->columns[c];
    float length = rain->raindrop_length * column->length_multiplier;
    float gap = length * column->gap_multiplier;
    float period = length + gap;
    float travel = column->time_offset +
                   sim_time * rain->fall_speed * column->speed_multiplier +
                   0.35f * sinf(sim_time * 0.7f + column->phase_offset);
    col_frames[c].period = period;
    col_frames[c].inv_period = period > 0.0f ? 1.0f / period : 0.0f;
    col_frames[c].length = length;
    col_frames[c].inv_length = length > 0.0f ? 1.0f / length : 0.0f;
    col_frames[c].travel = travel;
    col_frames[c].depth = column->depth > 0.0f ? column->depth : 1.0f;
  }

  // Bound total expanded cells so malformed CSI REP counts cannot exhaust
  // memory.
  const size_t max_cells = 1024u * 1024u;
  size_t emitted_cells = 0;

  const char *src = frame;
  int col = 0, row = 0;
  float fg_luma_sqrt = 1.0f, background_luminance = 0.0f;
  bool has_background = false;
  bool colored = false;
  char last_glyph[4] = {0};
  int last_glyph_len = 0;
  uint32_t last_codepoint = 0;

  while (*src) {
    if (*src == '\033') {
      int r, g, b;
      bool foreground;
      const char *after = parse_ansi_color(src, &r, &g, &b, &foreground);
      if (after) {
        float luminance =
            fminf(1.0f, fmaxf(0.0f, (0.2126f * r + 0.7152f * g + 0.0722f * b) /
                                        255.0f));
        if (foreground)
          fg_luma_sqrt = sqrtf(luminance);
        else {
          background_luminance = luminance;
          has_background = true;
        }
        src = after;
        continue;
      }

      uint32_t repeat_count = 0;
      bool rep_overflow = false;
      after = parse_ansi_rep(src, &repeat_count, &rep_overflow);
      if (after) {
        if (rep_overflow) {
          log_error("Digital rain CSI REP parameter overflow");
          return NULL;
        }
        if (last_glyph_len > 0) {
          if (repeat_count > max_cells - emitted_cells) {
            log_error("Digital rain CSI REP expansion exceeds limit");
            return NULL;
          }
          // Expand CSI REP into per-column rain cells so horizontal runs keep
          // independent columns and never shift or flicker cells to the right.
          for (uint32_t i = 0; i < repeat_count; i++) {
            emit_rain_cell(&out, rain, col_frames, col, row, sim_time,
                           alpha_attack, alpha_decay, fg_luma_sqrt,
                           background_luminance, has_background, last_glyph,
                           last_glyph_len, last_codepoint, promo_hi, promo_lo,
                           &colored);
            col++;
            emitted_cells++;
          }
        }
        src = after;
        continue;
      }

      after = skip_ansi_sequence(src);
      size_t count = (size_t)(after - src);
      if ((count == 4 && memcmp(src, "\033[0m", 4) == 0) ||
          (count == 3 && memcmp(src, "\033[m", 3) == 0)) {
        fg_luma_sqrt = 1.0f;
        has_background = false;
      }
      ob_write(&out, src, count);
      src = after;
      continue;
    }
    if (*src == '\n' || *src == '\r') {
      if (*src == '\n')
        row++;
      col = 0;
      last_glyph_len = 0;
      ob_putc(&out, *src++);
      continue;
    }

    uint32_t codepoint;
    int bytes = utf8_decode((const uint8_t *)src, &codepoint);
    if (bytes <= 0 || bytes > (int)sizeof(last_glyph)) {
      bytes = 1;
      codepoint = (uint8_t)*src;
    }
    if (emitted_cells >= max_cells) {
      log_error("Digital rain frame exceeds cell limit");
      return NULL;
    }
    memcpy(last_glyph, src, (size_t)bytes);
    last_glyph_len = bytes;
    last_codepoint = codepoint;

    emit_rain_cell(&out, rain, col_frames, col, row, sim_time, alpha_attack,
                   alpha_decay, fg_luma_sqrt, background_luminance,
                   has_background, last_glyph, last_glyph_len, last_codepoint,
                   promo_hi, promo_lo, &colored);
    src += bytes;
    col++;
    emitted_cells++;
  }
  // Monochrome input has no trailing SGR reset to copy. The effect introduces
  // colors itself, so every colored result must restore terminal attributes.
  if (colored)
    emit_reset(&out);
  ob_term(&out);
  rain->first_frame = false;
  defer_cancel(release_output);
  return out.buf;
}

/** @} */
