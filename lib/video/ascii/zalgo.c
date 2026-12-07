/**
 * @file
 * @ingroup video
 */

/**
 * @weakgroup video
 * @{
 */

#include <ascii-chat/common.h>
#include <ascii-chat/util/random.h>
#include <ascii-chat/video/ascii/rle.h>
#include <ascii-chat/video/ascii/zalgo.h>
#include <math.h>
#include <recast/defer.h>
#include <stdckdint.h>
#include <stdint.h>
#include <string.h>

static const uint64_t zalgo_domain = UINT64_C(0x5a414c474f);

static uint32_t zalgo_cell_hash(uint64_t stream, uint32_t row, uint32_t col) {
  return ascii_random_at(stream, ((uint64_t)row << 32) | col);
}

static const unsigned coverage[] = {3, 6, 10, 18, 28, 40, 55, 70, 85, 100};
static const uint16_t short_marks[] = {0x0334, 0x0335, 0x0336, 0x0337, 0x0338};
static const uint16_t stack_marks[] = {0x0300, 0x0301, 0x0302, 0x0303,
                                       0x0308, 0x030a, 0x0310, 0x0311,
                                       0x0324, 0x0325, 0x0329, 0x0330};
static const uint16_t tall_marks[] = {0x030b, 0x030d, 0x030f, 0x0312,
                                      0x0313, 0x031a, 0x032c, 0x032d,
                                      0x032e, 0x032f, 0x0331, 0x0332};

static const unsigned zalgo_maximum[] = {1, 1, 1, 1, 2, 3, 4, 5, 7, 10};

static unsigned cell_marks(uint64_t stream, uint32_t row, uint32_t col,
                           int level, uint16_t marks[ZALGO_MAX_MARKS]) {
  if (level < 1 || level > 10 || !marks)
    return 0;
  static const unsigned minimum[] = {1, 1, 1, 1, 1, 1, 2, 3, 4, 6};
  unsigned index = (unsigned)level - 1;
  uint32_t hash = zalgo_cell_hash(stream, row, col);
  if (hash % 100 >= coverage[index])
    return 0;
  unsigned count =
      minimum[index] +
      ((hash >> 8) % 256) * (zalgo_maximum[index] - minimum[index] + 1) / 256;
  for (unsigned mark = 0; mark < count; mark++) {
    uint32_t choice = ascii_random_at(hash, mark);
    marks[mark] =
        mark == 0 ? short_marks[choice % 5] : stack_marks[choice % 12];
  }
  return count;
}

unsigned zalgo_cell_marks(uint32_t row, uint32_t col, int level,
                          uint16_t marks[ZALGO_MAX_MARKS]) {
  return cell_marks(ascii_random_stream(zalgo_domain), row, col, level, marks);
}

// Independent phases and speeds give each center a smooth, irregular course.
static float drift(double seconds, uint64_t stream, uint32_t index) {
  uint32_t hash = ascii_random_at(stream, index);
  double phase = (hash & 0xff) * (6.283185307 / 256.0);
  double speed = 0.55 + ((hash >> 8) & 0xff) * (0.8 / 255.0);
  return (float)(0.37 * sin(seconds * speed + phase) +
                 0.16 * sin(seconds * speed * 1.73 - phase));
}

void zalgo_field_init(zalgo_field_t *field, uint32_t cols, uint32_t rows,
                      float cell_aspect, uint64_t time_ns) {
  // Use visual distance (terminal cells are usually about twice as tall as
  // wide). Scale with the short side and distribute extra points along
  // wide/tall grids.
  float width = (float)MAX(cols, 1);
  float height = (float)MAX(rows, 1) * cell_aspect;
  float spacing = MAX(MIN(width, height) * 0.5f,
                      MAX(width, height) / ZALGO_FIELD_AXIS_POINTS);
  unsigned across = (unsigned)ceilf(width / spacing);
  unsigned down = (unsigned)ceilf(height / spacing);
  float step_x = width / (float)across;
  float step_y = height / (float)down;
  double seconds = (double)time_ns / 1.0e9;
  *field = (zalgo_field_t){
      .stream = ascii_random_stream(zalgo_domain),
      .cell_aspect = cell_aspect,
      .scale = 1.0f / spacing,
      .point_count = across * down,
  };
  const uint64_t drift_stream = ascii_random_at(field->stream, UINT64_MAX);
  for (unsigned y = 0; y < down; y++) {
    for (unsigned x = 0; x < across; x++) {
      unsigned i = y * across + x;
      uint32_t index = 3 * (ZALGO_FIELD_AXIS_POINTS * y + x);
      field->points[i].x =
          ((float)x + 0.5f + drift(seconds, drift_stream, index + 1)) * step_x *
          field->scale;
      field->points[i].y =
          ((float)y + 0.5f + drift(seconds, drift_stream, index + 2)) * step_y *
          field->scale;
      // Let each patch breathe lightly as it moves.
      float radius = 0.70f + 0.32f * drift(seconds, drift_stream, index + 3);
      field->points[i].inv_radius_squared = 1.0f / (radius * radius);
    }
  }
}

unsigned zalgo_field_marks(const zalgo_field_t *field, uint32_t row,
                           uint32_t col, int level,
                           uint16_t marks[ZALGO_MAX_MARKS]) {
  if (level < 1 || level > 10 || !marks)
    return 0;
  float x = ((float)col + 0.5f) * field->scale;
  float y = ((float)row + 0.5f) * field->scale * field->cell_aspect;
  float influence = 0.0f;
  for (unsigned i = 0; i < field->point_count; i++) {
    float dx = x - field->points[i].x;
    float dy = y - field->points[i].y;
    float falloff =
        1.0f - (dx * dx + dy * dy) * field->points[i].inv_radius_squared;
    influence = MAX(influence, falloff);
  }
  // Smooth the edge and use stable per-cell thresholds for a fuzzy boundary.
  influence = influence * influence * (3.0f - 2.0f * influence);
  uint32_t hash = zalgo_cell_hash(field->stream, row, col);
  unsigned index = (unsigned)level - 1;
  float chance = (float)coverage[index] * (0.12f + 0.88f * influence);
  if ((float)(hash & 0xffff) * (100.0f / 65536.0f) >= chance)
    return 0;

  float rounding = (float)((hash >> 16) & 0xffff) / 65536.0f;
  unsigned count =
      1 + (unsigned)((float)(zalgo_maximum[index] - 1) * influence + rounding);
  for (unsigned i = 0; i < count; i++) {
    uint32_t choice = ascii_random_at(hash, i);
    marks[i] = i == 0  ? short_marks[choice % 5]
               : i < 3 ? stack_marks[choice % 12]
                       : tall_marks[choice % 12];
  }
  return count;
}

/** Return the length of one escape sequence, preserving CSI, OSC and
 * string-control contents. */
static size_t zalgo_escape_length(const char *s, size_t n) {
  if (n < 2)
    return n;
  size_t i = 2;
  if (s[1] == '[') {
    while (i < n) {
      unsigned char c = (unsigned char)s[i++];
      if (c >= 0x40 && c <= 0x7e)
        break;
    }
  } else if (s[1] == ']' || s[1] == 'P' || s[1] == '_' || s[1] == '^' ||
             s[1] == 'X') {
    while (i < n) {
      if ((s[1] == ']' && s[i] == '\a') ||
          (s[i] == '\x1b' && i + 1 < n && s[i + 1] == '\\')) {
        i += s[i] == '\a' ? 1 : 2;
        break;
      }
      i++;
    }
  } else {
    i = 1;
    while (i < n && s[i] >= 0x20 && s[i] <= 0x2f)
      i++;
    if (i < n)
      i++;
  }
  return i;
}

static void advance_cell(unsigned char c, uint32_t *row, uint32_t *col) {
  if (c == '\n') {
    (*row)++;
    *col = 0;
  } else if (c == '\r') {
    *col = 0;
  } else if (c == '\t') {
    *col = (*col / 8 + 1) * 8;
  } else if ((c >= ' ' && c < 0x7f) || c >= 0xc0) {
    // A UTF-8 lead byte counts as one cell, just as in the decoration pass.
    (*col)++;
  }
}

static void field_from_ansi(zalgo_field_t *field, const char *text,
                            size_t length, uint64_t time_ns) {
  uint32_t row = 0, col = 0, width = 0, height = 0;
  for (size_t i = 0; i < length;) {
    unsigned char c = (unsigned char)text[i];
    if (c == 0x1b) {
      i += zalgo_escape_length(text + i, length - i);
      continue;
    }
    advance_cell(c, &row, &col);
    if (col) {
      width = MAX(width, col);
      height = row + 1;
    }
    i++;
  }
  zalgo_field_init(field, width, height, 2.0f, time_ns);
}

/** Decorate a frame within the caller's byte budget; errors leave no partially
 * decorated output. */
static asciichat_error_t apply_zalgo(const char *input, size_t length,
                                     int level, size_t max_output_bytes,
                                     const uint64_t *time_ns, char **output) {
  if (!output)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing Zalgo output pointer");
  *output = NULL;
  if (!input || level < 1 || level > 10)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Zalgo requires a frame and intensity 1-10");

  // Bound REP expansion before allocating: a short remote frame can contain a
  // very large repeat count. Four bytes per repeated code point is
  // conservative.
  const size_t expansion_limit = 1024 * 1024;
  size_t expansion_bound = length;
  bool has_rep = false;
  if (length > expansion_limit)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Zalgo frame exceeds expansion limit");
  for (size_t i = 0; i + 1 < length; i++) {
    if (input[i] != '\x1b' || input[i + 1] != '[')
      continue;
    size_t j = i + 2;
    uint32_t parameter = 0;
    while (j < length &&
           ((input[j] >= '0' && input[j] <= '9') || input[j] == ';')) {
      if (input[j] == ';') {
        parameter = 0;
      } else {
        unsigned digit = (unsigned)(input[j] - '0');
        if (ckd_mul(&parameter, parameter, 10) ||
            ckd_add(&parameter, parameter, digit))
          return SET_ERRNO(
              ERROR_INVALID_PARAM,
              "Zalgo frame contains an overflowing ANSI parameter");
      }
      j++;
    }
    if (j < length && input[j] == 'b') {
      has_rep = true;
      if (parameter > (expansion_limit - expansion_bound) / 4)
        return SET_ERRNO(ERROR_INVALID_PARAM,
                         "Zalgo REP expansion exceeds frame limit");
      expansion_bound += (size_t)parameter * 4;
    }
    i = j;
  }

  char *expanded = NULL;
  defer(SAFE_FREE(expanded));
  if (has_rep) {
    expanded = ansi_expand_rle(input, length);
  } else {
    expanded = SAFE_MALLOC(length + 1, char *);
    memcpy(expanded, input, length);
    expanded[length] = '\0';
  }
  if (!expanded)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Cannot expand empty Zalgo frame");
  size_t n = strlen(expanded);
  if (n > max_output_bytes) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Zalgo frame exceeds output limit");
  }
  size_t mark_budget = max_output_bytes - n;
  size_t factor = 1 + 2 * zalgo_maximum[level - 1];
  // Every source byte introduces at most the selected level's mark limit.
  size_t capacity;
  if (ckd_mul(&capacity, n, factor) || ckd_add(&capacity, capacity, 1))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Zalgo frame is too large");
  if (capacity - 1 > max_output_bytes)
    capacity = max_output_bytes + 1;
  SAFE_MALLOC_DEFER_FREE(result, capacity, char *);
  uint64_t stream = ascii_random_stream(zalgo_domain);
  zalgo_field_t field;
  if (time_ns)
    field_from_ansi(&field, expanded, n, *time_ns);
  char *dst = result;
  uint32_t row = 0, col = 0;
  for (size_t i = 0; i < n;) {
    unsigned char c = (unsigned char)expanded[i];
    if (c == 0x1b) {
      size_t count = zalgo_escape_length(expanded + i, n - i);
      memcpy(dst, expanded + i, count);
      dst += count;
      i += count;
      continue;
    }
    *dst++ = expanded[i++];
    if (c > ' ' && c < 0x7f) {
      uint16_t marks[ZALGO_MAX_MARKS];
      unsigned count = time_ns
                           ? zalgo_field_marks(&field, row, col, level, marks)
                           : cell_marks(stream, row, col, level, marks);
      if (count * 2 > mark_budget) {
        return SET_ERRNO(ERROR_INVALID_PARAM,
                         "Zalgo decoration exceeds output limit");
      }
      mark_budget -= count * 2;
      for (unsigned mark = 0; mark < count; mark++) {
        uint16_t cp = marks[mark];
        *dst++ = (char)(0xc0 | (cp >> 6));
        *dst++ = (char)(0x80 | (cp & 0x3f));
      }
    }
    advance_cell(c, &row, &col);
  }
  *dst = '\0';
  *output = result;
  result = NULL;
  return ASCIICHAT_OK;
}

asciichat_error_t zalgo_apply(const char *input, size_t length, int level,
                              size_t max_output_bytes, char **output) {
  return apply_zalgo(input, length, level, max_output_bytes, NULL, output);
}

asciichat_error_t zalgo_apply_animated(const char *input, size_t length,
                                       int level, size_t max_output_bytes,
                                       uint64_t time_ns, char **output) {
  return apply_zalgo(input, length, level, max_output_bytes, &time_ns, output);
}

/** @} */
