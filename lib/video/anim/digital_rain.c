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

/**
 * Fractional part of float (wraps to 0-1 range)
 */
static inline float fract(float x) { return x - floorf(x); }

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
} rain_column_frame_t;

static inline float rain_column_brightness(const rain_column_frame_t *col_frame,
                                           int row, float *head) {
  float distance =
      fract((col_frame->travel - (float)row) * col_frame->inv_period) *
      col_frame->period;
  float head_distance = fminf(distance, col_frame->period - distance);
  *head =
      head_distance < 2.5f ? expf(-2.5f * head_distance * head_distance) : 0.0f;
  float tail = distance < col_frame->length
                   ? powf(1.0f - distance * col_frame->inv_length, 0.65f)
                   : 0.0f;
  // Keep the source readable between streams; the head and tail add contrast.
  return 0.45f + 0.55f * tail;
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
                             int col, int row, float time) {
  int group = glyph_group_lut[codepoint];
  if (group < 0)
    return codepoint;
  // Independent periods and phase offsets avoid synchronized full-grid flicker.
  uint64_t cell = rain_cell_index(col, row);
  float seed = ascii_random_unit(rain->glyph_stream, cell);
  unsigned int cycle =
      (unsigned int)floorf(time * (1.2f + 2.0f * seed) + seed * 13.0f);
  uint32_t hash = ascii_random_at(rain->glyph_stream ^ cell, cycle);
  const char *choices = glyph_groups[group];
  return (uint8_t)choices[hash % glyph_group_lens[group]];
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

  uint64_t column_stream = ascii_random_stream(UINT64_C(0x5241494e));
  rain->glyph_stream = ascii_random_stream(UINT64_C(0x5241494e474c5950));
  // Initialize per-column random offsets
  for (int col = 0; col < num_columns; col++) {
    digital_rain_column_t *column = &rain->columns[col];
    uint64_t index = (uint64_t)col * 5;
    column->time_offset = ascii_random_unit(column_stream, index) * 1000.0f;
    column->speed_multiplier =
        ascii_random_unit(column_stream, index + 1) * 0.5f + 0.5f;
    column->phase_offset =
        ascii_random_unit(column_stream, index + 2) * (float)M_PI * 2.0f;
    column->length_multiplier =
        0.75f + 0.5f * ascii_random_unit(column_stream, index + 3);
    column->gap_multiplier =
        0.25f + 0.65f * ascii_random_unit(column_stream, index + 4);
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
  SAFE_FREE(rain->columns);
  SAFE_FREE(rain->previous_brightness);
  SAFE_FREE(rain);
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
  // Limit whitening so even boosted heads retain the selected rain hue.
  float white = fminf(0.40f, head * rain->cursor_brightness * 0.18f);
  float level = fminf(1.0f, brightness + head * 0.25f) * light;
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

static inline void emit_rain_cell(outbuf_t *out, digital_rain_t *rain,
                                  const rain_column_frame_t *col_frames,
                                  int col, int row, float sim_time, float alpha,
                                  float fg_light, float background_luminance,
                                  bool has_background, const char *glyph_bytes,
                                  int glyph_len, uint32_t codepoint,
                                  bool *colored) {
  float head = 0.0f;
  float brightness = (col >= 0 && col < rain->num_columns)
                         ? rain_column_brightness(&col_frames[col], row, &head)
                         : 0.0f;
  // Update once per cell, independently of how many ANSI sequences precede it.
  if (row < rain->num_rows && col < rain->num_columns) {
    size_t idx = (size_t)row * (size_t)rain->num_columns + (size_t)col;
    if (!rain->first_frame)
      brightness = rain->previous_brightness[idx] +
                   (brightness - rain->previous_brightness[idx]) * alpha;
    rain->previous_brightness[idx] = brightness;
  }
  if (glyph_len == 1 && codepoint == ' ' && !has_background) {
    ob_putc(out, ' ');
    return;
  }
  emit_rain_color(out, rain, brightness, head, fg_light, true);
  *colored = true;
  if (has_background)
    emit_rain_color(out, rain, brightness, head, background_luminance, false);
  if (glyph_len == 1 && codepoint > 32 && codepoint < 127) {
    ob_putc(out, (char)mutate_glyph(rain, codepoint, col, row, sim_time));
  } else {
    ob_write(out, glyph_bytes, (size_t)glyph_len);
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
  // brightness_decay retains its meaning as a blend factor at 60 Hz.
  float decay = fminf(1.0f, fmaxf(0.0f, rain->brightness_decay));
  float alpha = elapsed > 0 ? 1.0f - powf(1.0f - decay, elapsed * 60.0f) : 0.0f;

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
  }

  // Bound total expanded cells so malformed CSI REP counts cannot exhaust
  // memory.
  const size_t max_cells = 1024u * 1024u;
  size_t emitted_cells = 0;

  const char *src = frame;
  int col = 0, row = 0;
  float fg_light = 1.0f, background_luminance = 0.0f;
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
          fg_light = 0.80f + 0.20f * sqrtf(luminance);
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
            emit_rain_cell(&out, rain, col_frames, col, row, sim_time, alpha,
                           fg_light, background_luminance, has_background,
                           last_glyph, last_glyph_len, last_codepoint,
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
        fg_light = 1.0f;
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

    emit_rain_cell(&out, rain, col_frames, col, row, sim_time, alpha, fg_light,
                   background_luminance, has_background, last_glyph,
                   last_glyph_len, last_codepoint, &colored);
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
