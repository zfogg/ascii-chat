/**
 * @file
 * @ingroup options
 * @brief Display layout and rendering options
 *
 * Options for controlling rendering modes, palettes, color filters,
 * framerate, and snapshot mode.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

/**
 * @weakgroup options
 * @{
 */

#include <ascii-chat/options/help.inc>
#include <ascii-chat/util/string.h>
#include <options/registry/common.h>
#include <options/registry/metadata.h>

#include <ascii-chat/common.h>
#include <math.h>
#include <options/parsers.h>
#include <stdlib.h>
#include <string.h>

/** Parse an optional intensity; callback error strings follow the parser's
 * SAFE_FREE() ownership contract. */
static bool parse_zalgo(const char *arg, void *dest, char **error_msg) {
  int level = 7;
  if (arg) {
    if (strlen(arg) == 1 && arg[0] >= '1' && arg[0] <= '9') {
      level = arg[0] - '0';
    } else if (strcmp(arg, "10") == 0) {
      level = 10;
    } else {
      // Callback errors are released with SAFE_FREE() by the option parser.
      *error_msg = platform_strdup(
          "--zalgo requires an integer from 1 to 10 (bare --zalgo uses 7)");
      return false;
    }
  }
  *(int *)dest = level;
  return true;
}

static bool parse_explicit_palette(const char *arg, void *dest,
                                   char **error_msg) {
  if (!parse_palette_type(arg, dest, error_msg))
    return false;
  options_t *opts =
      (options_t *)((char *)dest - offsetof(options_t, palette_type));
  opts->palette_explicit = true;
  return true;
}

static bool parse_ascii_renderer(const char *arg, void *dest,
                                 char **error_msg) {
  if (arg && dest && strcmp(arg, "luminance") == 0) {
    *(ascii_renderer_t *)dest = ASCII_RENDERER_LUMINANCE;
    return true;
  }
  if (arg && dest && strcmp(arg, "glyph") == 0) {
    *(ascii_renderer_t *)dest = ASCII_RENDERER_GLYPH;
    return true;
  }
  if (error_msg)
    *error_msg = platform_strdup("--renderer requires luminance or glyph");
  return false;
}

static bool parse_fft_scale(const char *arg, void *dest, char **error_msg) {
  fft_scale_t parsed = {
      .mode = FFT_SCALE_DB, .min_db = -62.0f, .max_db = -6.0f};
  if (!arg || !*arg) {
    *error_msg =
        platform_strdup("--fft-scale requires linear, log, or MIN:MAX dB");
    return false;
  }
  if (!strcmp(arg, "linear")) {
    parsed.mode = FFT_SCALE_LINEAR;
  } else if (!strcmp(arg, "log")) {
    parsed.mode = FFT_SCALE_LOG;
  } else {
    char *end = NULL;
    parsed.min_db = strtof(arg, &end);
    if (end == arg || *end != ':')
      goto invalid;
    char *max_end = NULL;
    parsed.max_db = strtof(end + 1, &max_end);
    if (max_end == end + 1 || *max_end != '\0' || !isfinite(parsed.min_db) ||
        !isfinite(parsed.max_db) || parsed.min_db < -120.0f ||
        parsed.max_db > 0.0f || parsed.max_db - parsed.min_db < 12.0f ||
        parsed.max_db <= parsed.min_db)
      goto invalid;
    parsed.mode = FFT_SCALE_DB;
  }
  SAFE_STRNCPY((char *)dest, arg, 32);
  return true;
invalid:
  *error_msg = platform_strdup("--fft-scale dB range must be MIN:MAX with -120 "
                               "<= MIN < MAX <= 0 and at least 12 dB span");
  return false;
}

// ============================================================================
// DISPLAY CATEGORY - Display layout options
// ============================================================================

const registry_entry_t g_display_entries[] = {
    {.long_name = "zalgo",
     .default_value = OPT_FLAG_DISPLAY_ZALGO_DEFAULT,
     .type = OPTION_TYPE_CALLBACK,
     .offset = offsetof(options_t, zalgo),
     .default_value_size = sizeof(int),
     .help_text = OPTION_HELP_DISPLAY_ZALGO,
     .group = "DISPLAY",
     .arg_placeholder = "LEVEL",
     .env_var_name = "ASCII_CHAT_ZALGO",
     .parse_fn = parse_zalgo,
     .optional_arg = true,
     .mode_bitmask =
         OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     .metadata = {.numeric_range = {1, 10, 1},
                  .input_type = OPTION_INPUT_NUMERIC}},
    {"waveform",
     '\0',
     OPTION_TYPE_BOOL,
     offsetof(options_t, waveform),
     OPT_FLAG_DISPLAY_WAVEFORM_DEFAULT,
     sizeof(bool),
     OPTION_HELP_DISPLAY_WAVEFORM,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_WAVEFORM",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},
    {"fft",
     '\0',
     OPTION_TYPE_BOOL,
     offsetof(options_t, fft),
     OPT_FLAG_DISPLAY_FFT_DEFAULT,
     sizeof(bool),
     OPTION_HELP_DISPLAY_FFT,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_FFT",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},
    {"fft-scale",
     '\0',
     OPTION_TYPE_STRING,
     offsetof(options_t, fft_scale),
     OPT_FLAG_DISPLAY_FFT_SCALE_DEFAULT,
     sizeof(((options_t *)0)->fft_scale),
     OPTION_HELP_DISPLAY_FFT_SCALE,
     "DISPLAY",
     "SCALE",
     false,
     "ASCII_CHAT_FFT_SCALE",
     NULL,
     parse_fft_scale,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {.input_type = OPTION_INPUT_STRING},
     NULL},
    // DISPLAY GROUP (client, mirror, discovery)
    {"color-filter",
     '\0',
     OPTION_TYPE_CALLBACK,
     offsetof(options_t, color_filter),
     OPT_FLAG_DISPLAY_COLOR_FILTER_DEFAULT,
     sizeof(color_filter_t),
     OPTION_HELP_DISPLAY_COLOR_FILTER,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_COLOR_FILTER",
     NULL,
     parse_color_filter,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {.enum_values = g_color_filter_values,
      .enum_descriptions = g_color_filter_descs,
      .enum_integer_values = g_color_filter_integers,
      .input_type = OPTION_INPUT_ENUM},
     NULL},
    {"render-mode",
     'M',
     OPTION_TYPE_CALLBACK,
     offsetof(options_t, render_mode),
     OPT_FLAG_DISPLAY_RENDER_MODE_DEFAULT,
     sizeof(terminal_render_mode_t),
     OPTION_HELP_DISPLAY_RENDER_MODE,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_RENDER_MODE",
     NULL,
     parse_render_mode,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {.enum_values = g_render_values,
      .enum_descriptions = g_render_descs,
      .enum_integer_values = g_render_integers,
      .input_type = OPTION_INPUT_ENUM},
     NULL},
    {"palette",
     'P',
     OPTION_TYPE_CALLBACK,
     offsetof(options_t, palette_type),
     OPT_FLAG_DISPLAY_PALETTE_DEFAULT,
     sizeof(palette_type_t),
     OPTION_HELP_DISPLAY_PALETTE,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_PALETTE",
     NULL,
     parse_explicit_palette,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {.enum_values = g_palette_values,
      .enum_descriptions = g_palette_descs,
      .enum_integer_values = g_palette_integers,
      .input_type = OPTION_INPUT_ENUM},
     NULL},
    {"palette-chars",
     'C',
     OPTION_TYPE_CALLBACK,
     offsetof(options_t, palette_custom),
     OPT_FLAG_DISPLAY_PALETTE_CHARS_DEFAULT,
     0,
     OPTION_HELP_DISPLAY_PALETTE_CHARS,
     "DISPLAY",
     "STRING",
     false,
     "ASCII_CHAT_PALETTE_CHARS",
     NULL,
     parse_palette_chars,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},
    {.long_name = "renderer",
     .type = OPTION_TYPE_CALLBACK,
     .offset = offsetof(options_t, renderer),
     .default_value = OPT_FLAG_DISPLAY_RENDERER_DEFAULT,
     .default_value_size = sizeof(ascii_renderer_t),
     .help_text = OPTION_HELP_DISPLAY_RENDERER,
     .group = "DISPLAY",
     .arg_placeholder = "luminance|glyph",
     .env_var_name = "ASCII_CHAT_RENDERER",
     .parse_fn = parse_ascii_renderer,
     .mode_bitmask =
         OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     .metadata = {.enum_values = renderer_values,
                  .enum_descriptions = renderer_descriptions,
                  .enum_integer_values = renderer_integers,
                  .input_type = OPTION_INPUT_ENUM}},
    {.long_name = "stabilize",
     .type = OPTION_TYPE_BOOL,
     .offset = offsetof(options_t, stabilize),
     .default_value = OPT_FLAG_DISPLAY_STABILIZE_DEFAULT,
     .default_value_size = sizeof(bool),
     .help_text = OPTION_HELP_DISPLAY_STABILIZE,
     .group = "DISPLAY",
     .env_var_name = "ASCII_CHAT_STABILIZE",
     .mode_bitmask =
         OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY},
    {"stretch",
     '\0',
     OPTION_TYPE_BOOL,
     offsetof(options_t, stretch),
     OPT_FLAG_DISPLAY_STRETCH_DEFAULT,
     sizeof(bool),
     OPTION_HELP_DISPLAY_STRETCH,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_STRETCH",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},
    {"fps",
     '\0',
     OPTION_TYPE_INT,
     offsetof(options_t, fps),
     OPT_FLAG_DISPLAY_FPS_DEFAULT,
     sizeof(int),
     OPTION_HELP_DISPLAY_FPS,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_FPS",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {.numeric_range = {0, 144, 1},
      .examples = g_fps_examples,
      .input_type = OPTION_INPUT_NUMERIC},
     NULL},
    {"fps-counter",
     '\0',
     OPTION_TYPE_BOOL,
     offsetof(options_t, fps_counter),
     OPT_FLAG_DISPLAY_FPS_COUNTER_DEFAULT,
     sizeof(bool),
     OPTION_HELP_DISPLAY_FPS_COUNTER,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_FPS_COUNTER",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},
    {"snapshot",
     'S',
     OPTION_TYPE_BOOL,
     offsetof(options_t, snapshot_mode),
     OPT_FLAG_DISPLAY_SNAPSHOT_DEFAULT,
     sizeof(bool),
     OPTION_HELP_DISPLAY_SNAPSHOT,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_SNAPSHOT",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},
    {"snapshot-delay",
     'D',
     OPTION_TYPE_DOUBLE,
     offsetof(options_t, snapshot_delay),
     OPT_FLAG_DISPLAY_SNAPSHOT_DELAY_DEFAULT,
     sizeof(double),
     OPTION_HELP_DISPLAY_SNAPSHOT_DELAY,
     "DISPLAY",
     "SECONDS",
     false,
     "ASCII_CHAT_SNAPSHOT_DELAY",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {.numeric_range = {0, 3600, 0}, .input_type = OPTION_INPUT_NUMERIC},
     NULL},
    {"matrix",
     '\0',
     OPTION_TYPE_BOOL,
     offsetof(options_t, matrix_rain),
     OPT_FLAG_DISPLAY_MATRIX_DEFAULT,
     sizeof(bool),
     OPTION_HELP_DISPLAY_MATRIX,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_MATRIX",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},
    {"face-follow",
     '\0',
     OPTION_TYPE_BOOL,
     offsetof(options_t, face_follow),
     OPT_FLAG_DISPLAY_FACE_FOLLOW_DEFAULT,
     sizeof(bool),
     OPTION_HELP_DISPLAY_FACE_FOLLOW,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_FACE_FOLLOW",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},
    {"flip-x",
     '\0',
     OPTION_TYPE_BOOL,
     offsetof(options_t, flip_x),
     OPT_FLAG_DISPLAY_FLIP_X_DEFAULT,
     sizeof(bool),
     OPTION_HELP_DISPLAY_FLIP_X,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_FLIP_X",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},
    {"flip-y",
     '\0',
     OPTION_TYPE_BOOL,
     offsetof(options_t, flip_y),
     OPT_FLAG_DISPLAY_FLIP_Y_DEFAULT,
     sizeof(bool),
     OPTION_HELP_DISPLAY_FLIP_Y,
     "DISPLAY",
     NULL,
     false,
     "ASCII_CHAT_FLIP_Y",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY,
     {0},
     NULL},

    REGISTRY_TERMINATOR()};

/** @} */
