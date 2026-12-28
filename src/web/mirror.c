#include "mirror.h"
#include "common/font.h"
/**
 * @file
 * @ingroup wasm_bindings
 * @brief WASM entry point for ascii-chat mirror mode
 */

/**
 * @weakgroup wasm_bindings
 * @{
 */

#include <emscripten.h>
#include <stdckdint.h>
#include <stdlib.h>
#include <string.h>

#include "session/frame_validation.h"
#include <ascii-chat/util/utf8.h>

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/audio/visualization.h>
#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/common/sync.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/aspect_ratio.h>
#include <ascii-chat/video/anim/digital_rain.h>
#include <ascii-chat/video/anim/fft.h>
#include <ascii-chat/video/anim/waveform.h>
#include <ascii-chat/video/ascii/ascii.h>
#include <ascii-chat/video/ascii/palette.h>
#include <ascii-chat/video/ascii/render/render.h>
#include <ascii-chat/video/rgba/color_filter.h>
#include <ascii-chat/video/rgba/image.h>
#include <ascii-chat/video/terminal/ansi.h>
#include <libplatform/terminal.h>
#include <options/options.h>
#include <options/rcu.h>

// Global digital rain effect context
mirror_render_context_t *mirror_render_context_create(void) {
  return SAFE_CALLOC(1, sizeof(mirror_render_context_t),
                     mirror_render_context_t *);
}
void mirror_render_context_reset(mirror_render_context_t *context) {
  if (!context)
    return;
  ascii_stabilizer_reset(&context->stabilizer);
  if (context->digital_rain) {
    digital_rain_destroy(context->digital_rain);
    context->digital_rain = NULL;
  }
  if (context->resize_workspace) {
    image_destroy(context->resize_workspace);
    context->resize_workspace = NULL;
  }
  SAFE_FREE(context->rgb_workspace);
  context->rgb_workspace_pixels = 0;
  SAFE_FREE(context->rain_face_results);
  SAFE_FREE(context->rain_face_bgr);
  context->rain_face_count = 0;
  context->rain_face_frame_counter = 0;
  context->last_rain_update_time = 0.0;
  context->frame_count = 0;
  context->has_frame = false;
}
void mirror_render_context_destroy(mirror_render_context_t *context) {
  if (!context)
    return;
  mirror_render_context_reset(context);
  SAFE_FREE(context);
}

// ============================================================================
// Initialization
// ============================================================================

/**
 * Initialize mirror mode with native defaults.
 * @return 0 on success, -1 on error
 */
int mirror_init(void) {
  // The options layer expects the shared runtime (logging, timers, buffers,
  // and platform state) to be initialized first, just like the CLI startup
  // path.  Browser modules do not enter the CLI dispatcher, so do it here.
  asciichat_error_t err = asciichat_shared_init(NULL, false, true);
  if (err != ASCIICHAT_OK) {
    return -1;
  }

  char *argv[] = {"mirror", NULL};
  err = options_init(1, argv);

  if (err != ASCIICHAT_OK) {
    return -1;
  }

  if (GET_OPTION(fft) && audio_visualization_fft_init() != ASCIICHAT_OK)
    return -1;

  // Honor parsed verbosity and let INFO use stdout (console.log).
  log_init(NULL, GET_OPTION(log_level), false, false);
  // Use debug-style format in WASM so browser console shows full log headers.
  log_set_format(OPT_LOG_TEMPLATE_DEFAULT_DEBUG, false);

  // Log option values after initialization
  log_info("Mirror options initialized");

  // Initialize ANSI color code generation (dec3 cache for RGB values)
  ansi_fast_init();

  return 0;
}

void mirror_cleanup(void) {
  errno_destroy();
  options_state_destroy();
  buffer_system_cleanup();
  platform_destroy();
}

// ============================================================================
// Frame Conversion API
// ============================================================================

char *mirror_convert_frame(mirror_render_context_t *context, uint8_t *rgba_data,
                           int src_width, int src_height, int contain) {
  if (!context) {
    SET_ERRNO(ERROR_INVALID_STATE, "Mirror render context is closed");
    return NULL;
  }
  if (!rgba_data || src_width <= 0 || src_height <= 0) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid browser frame pixels or dimensions");
    return NULL;
  }

  context->frame_count++;
  // Derive a time value from frame count using actual target FPS from options
  int target_fps = (int)GET_OPTION(fps);
  if (target_fps <= 0) {
    target_fps = 60; // Default to 60 FPS if not set
  }
  float time_seconds = (float)context->frame_count / (float)target_fps;

  // Get current settings from options or terminal detection
  int dst_width = (int)terminal_get_effective_width(
      GET_OPTION(width), OPT_WEB_TERMINAL_WIDTH_DEFAULT);
  int dst_height = (int)terminal_get_effective_height(
      GET_OPTION(height), OPT_WEB_TERMINAL_HEIGHT_DEFAULT);
  color_filter_t filter = (color_filter_t)GET_OPTION(color_filter);
  terminal_color_mode_t color_mode =
      (terminal_color_mode_t)GET_OPTION(color_mode);
  if (context->frame_count <= 3 || context->frame_count % 120 == 0) {
    log_debug("frame=%u color_filter=%d color_mode=%d", context->frame_count,
              (int)filter, (int)color_mode);
  }
  if (color_mode == TERM_COLOR_AUTO) {
    color_mode = TERM_COLOR_TRUECOLOR; // xterm.js supports truecolor
  }
  palette_type_t palette_type = (palette_type_t)GET_OPTION(palette_type);
  bool preserve_aspect_ratio = true; // Preserve webcam aspect ratio
  bool stretch = false;              // Don't stretch - maintain proportions

  // Build terminal capabilities structure with user's color mode
  terminal_capabilities_t caps = {0}; // Zero-initialize all fields first
  caps.color_level = color_mode;
  caps.capabilities = 0;
  caps.color_count = (color_mode == TERM_COLOR_NONE)  ? 0
                     : (color_mode == TERM_COLOR_16)  ? 16
                     : (color_mode == TERM_COLOR_256) ? 256
                                                      : 16777216;
  caps.utf8_support = true;
  caps.detection_reliable = true;
  caps.render_mode = (terminal_render_mode_t)GET_OPTION(render_mode);
  bool matrix_rain = GET_OPTION(matrix_rain);
  caps.text_renderer = GET_OPTION(renderer);
  caps.stabilize = GET_OPTION(stabilize);
  caps.palette_explicit = GET_OPTION(palette_explicit);
  // Digital rain replaces printable ASCII glyphs with random characters from
  // their 6-level ink-coverage group (and Matrix font maps them to PUA glyphs).
  // Running 95-shape 8x8 glyph matching when no explicit glyph palette is set
  // discards the shape fit immediately, so route through luminance directly.
  if (matrix_rain && !caps.palette_explicit &&
      caps.text_renderer == ASCII_RENDERER_GLYPH &&
      caps.render_mode != RENDER_MODE_HALF_BLOCK) {
    caps.text_renderer = ASCII_RENDERER_LUMINANCE;
  }
  caps.wants_background = (caps.render_mode == RENDER_MODE_BACKGROUND);
  caps.wants_padding = true;
  caps.palette_type = palette_type;
  caps.desired_fps = 60;
  caps.color_filter = filter;
  bool flip_x = GET_OPTION(flip_x);
  bool flip_y = GET_OPTION(flip_y);

  uint64_t palette_hash = UINT64_C(14695981039346656037);
  if (palette_type == PALETTE_CUSTOM) {
    const unsigned char *character =
        (const unsigned char *)GET_OPTION(palette_custom);
    while (*character) {
      palette_hash ^= *character++;
      (void)ckd_mul(&palette_hash, palette_hash, UINT64_C(1099511628211));
    }
  }

  if (context->has_frame &&
      (context->source_width != src_width ||
       context->source_height != src_height ||
       context->output_width != dst_width ||
       context->output_height != dst_height ||
       context->renderer_mode != (int)caps.text_renderer ||
       context->render_mode != (int)caps.render_mode ||
       context->palette_type != (int)palette_type ||
       context->palette_hash != palette_hash ||
       context->palette_explicit != caps.palette_explicit ||
       context->color_filter != (int)filter || context->flip_x != flip_x ||
       context->flip_y != flip_y || context->contain != contain)) {
    ascii_stabilizer_reset(&context->stabilizer);
  }
  context->source_width = src_width;
  context->source_height = src_height;
  context->output_width = dst_width;
  context->output_height = dst_height;
  context->renderer_mode = (int)caps.text_renderer;
  context->render_mode = (int)caps.render_mode;
  context->palette_type = (int)palette_type;
  context->palette_hash = palette_hash;
  context->palette_explicit = caps.palette_explicit;
  context->color_filter = (int)filter;
  context->flip_x = flip_x;
  context->flip_y = flip_y;
  context->contain = contain;
  context->has_frame = true;

  // Convert RGBA to RGB (strip alpha channel) and optionally flip horizontally
  size_t src_pixels = (size_t)src_width * (size_t)src_height;
  if (context->rgb_workspace_pixels < src_pixels) {
    rgb_pixel_t *resized_rgb =
        SAFE_REALLOC(context->rgb_workspace, src_pixels * sizeof(rgb_pixel_t),
                     rgb_pixel_t *);
    if (!resized_rgb) {
      SET_ERRNO(ERROR_MEMORY, "Cannot allocate browser frame pixels");
      return NULL;
    }
    context->rgb_workspace = resized_rgb;
    context->rgb_workspace_pixels = src_pixels;
  }
  rgb_pixel_t *rgb_pixels = context->rgb_workspace;

  for (int y = 0; y < src_height; y++) {
    for (int x = 0; x < src_width; x++) {
      int src_x = flip_x ? (src_width - 1 - x) : x;
      int src_y = flip_y ? (src_height - 1 - y) : y;
      int src_idx = (src_y * src_width + src_x) * 4;
      int dst_idx = y * src_width + x;

      rgb_pixels[dst_idx].r = rgba_data[src_idx + 0];
      rgb_pixels[dst_idx].g = rgba_data[src_idx + 1];
      rgb_pixels[dst_idx].b = rgba_data[src_idx + 2];
      // Alpha (rgba_data[src_idx + 3]) is discarded
    }
  }

  // Apply color filter to pixels if needed (except rainbow - handled in ANSI
  // stage)
  if (filter != COLOR_FILTER_NONE && filter != COLOR_FILTER_RAINBOW) {
    // color_filter operates on packed RGB24 format
    uint8_t *rgb24 = (uint8_t *)rgb_pixels;
    int stride = src_width * 3;
    apply_color_filter(rgb24, src_width, src_height, stride, filter,
                       time_seconds);
  }

  // Create image structure
  image_t img = {.w = src_width, .h = src_height, .pixels = rgb_pixels};

  // Get palette characters based on selected palette type
  const char *palette_chars;
  switch (palette_type) {
  case PALETTE_BLOCKS:
    palette_chars = PALETTE_CHARS_BLOCKS;
    break;
  case PALETTE_DIGITAL:
    palette_chars = PALETTE_CHARS_DIGITAL;
    break;
  case PALETTE_MINIMAL:
    palette_chars = PALETTE_CHARS_MINIMAL;
    break;
  case PALETTE_COOL:
    palette_chars = PALETTE_CHARS_COOL;
    break;
  case PALETTE_BRAILLE:
    palette_chars = PALETTE_CHARS_BRAILLE;
    break;
  case PALETTE_CUSTOM:
    // Custom palette uses user-provided characters from options
    palette_chars = GET_OPTION(palette_custom);
    if (!palette_chars || palette_chars[0] == '\0') {
      palette_chars = PALETTE_CHARS_STANDARD; // Fallback
    }
    break;
  case PALETTE_STANDARD:
  default:
    palette_chars = PALETTE_CHARS_STANDARD;
    break;
  }

  // Convert to ASCII using capability-aware function, reusing resize workspace
  char *ascii_output = ascii_convert_with_buffers_stabilized(
      &img, dst_width, dst_height, &caps, preserve_aspect_ratio, stretch,
      palette_chars, contain != 0, &context->resize_workspace, NULL,
      caps.stabilize ? &context->stabilizer : NULL);
  if (!caps.stabilize)
    ascii_stabilizer_reset(&context->stabilizer);

  if (!ascii_output) {
    log_error("ascii_convert_with_capabilities returned NULL");
    return NULL;
  }

  // Apply rainbow color filter to ANSI output by replacing RGB values
  // This preserves character selection while applying rainbow colors
  if (filter == COLOR_FILTER_RAINBOW) {
    char *rainbow_output =
        rainbow_replace_ansi_colors(ascii_output, time_seconds);
    if (rainbow_output) {
      SAFE_FREE(ascii_output);
      ascii_output = rainbow_output;
    }
  }

  if (matrix_rain) {
    // Initialize or seamlessly resize digital rain context so resizes never
    // reset simulation time or teleport drops back to t=0.
    if (!context->digital_rain) {
      context->digital_rain = digital_rain_init(dst_width, dst_height);
      if (!context->digital_rain) {
        log_error("Failed to initialize digital rain effect");
        goto validate_output;
      }
      context->last_rain_update_time = emscripten_get_now();
    } else if (context->digital_rain->num_columns != dst_width ||
               context->digital_rain->num_rows != dst_height) {
      if (!digital_rain_resize(context->digital_rain, dst_width, dst_height)) {
        digital_rain_destroy(context->digital_rain);
        context->digital_rain = digital_rain_init(dst_width, dst_height);
        if (!context->digital_rain) {
          log_error("Failed to resize digital rain effect");
          goto validate_output;
        }
        context->last_rain_update_time = emscripten_get_now();
      }
    }

    // Throttled lightweight face detection (~3.75 Hz at 120x90) + per-frame
    // silhouette/edge update for subject-aware "Neo Vision" Matrix rain.
    const int rain_face_w = 120;
    const int rain_face_h = 90;
    if ((context->rain_face_frame_counter++ % 16u) == 0u) {
      if (!context->rain_face_results) {
        context->rain_face_results =
            SAFE_MALLOC(FACE_FOLLOW_RESULT_BUFFER_SIZE, unsigned char *);
      }
      if (!context->rain_face_bgr) {
        context->rain_face_bgr = SAFE_MALLOC(
            (size_t)rain_face_w * (size_t)rain_face_h * 3u, unsigned char *);
      }
      if (context->rain_face_results && context->rain_face_bgr) {
        for (int dy = 0; dy < rain_face_h; dy++) {
          int sy = (int)(((int64_t)dy * (int64_t)src_height + src_height / 2) /
                         rain_face_h);
          if (sy >= src_height)
            sy = src_height - 1;
          const rgb_pixel_t *src_row =
              rgb_pixels + (size_t)sy * (size_t)src_width;
          unsigned char *dst_row =
              context->rain_face_bgr + (size_t)dy * (size_t)rain_face_w * 3u;
          for (int dx = 0; dx < rain_face_w; dx++) {
            int sx = (int)(((int64_t)dx * (int64_t)src_width + src_width / 2) /
                           rain_face_w);
            if (sx >= src_width)
              sx = src_width - 1;
            const rgb_pixel_t px = src_row[sx];
            dst_row[(size_t)dx * 3u + 0u] = px.b;
            dst_row[(size_t)dx * 3u + 1u] = px.g;
            dst_row[(size_t)dx * 3u + 2u] = px.r;
          }
        }
        face_follow_detection_t detected[FACE_FOLLOW_MAX_DETECTIONS];
        size_t detected_count = 0;
        face_follow_detect(context->rain_face_results, context->rain_face_bgr,
                           rain_face_w, rain_face_h, detected,
                           FACE_FOLLOW_MAX_DETECTIONS, &detected_count);
        size_t kept = 0;
        for (size_t i = 0;
             i < detected_count && kept < FACE_FOLLOW_MAX_DETECTIONS; i++) {
          if (detected[i].confidence >= 65.0f) {
            context->rain_faces[kept++] = detected[i].box;
          }
        }
        context->rain_face_count = kept;
      }
    }
    digital_rain_update_subject(context->digital_rain, rgb_pixels, src_width,
                                src_height, context->rain_faces,
                                context->rain_face_count, false, false);

    // Update color from active filter (allows filter changes after
    // initialization)
    digital_rain_set_color_from_filter(context->digital_rain, filter);

    // Always apply rain to the newest input, clamping delta_time so brief
    // browser stalls or tab switches never teleport drops across the screen.
    double current_time = emscripten_get_now();
    float delta_time =
        (float)((current_time - context->last_rain_update_time) / 1000.0);
    context->last_rain_update_time = current_time;
    if (delta_time < 0.0f)
      delta_time = 0.0f;
    else if (delta_time > 0.05f)
      delta_time = 0.05f;
    char *rain_output =
        digital_rain_apply(context->digital_rain, ascii_output, delta_time);
    if (rain_output) {
      SAFE_FREE(ascii_output);
      ascii_output = rain_output;
    }
  } else {
    // Clean up digital rain context if it exists but effect is disabled
    if (context->digital_rain) {
      digital_rain_destroy(context->digital_rain);
      context->digital_rain = NULL;
    }
    context->rain_face_count = 0;
    context->rain_face_frame_counter = 0;
    context->last_rain_update_time = 0.0;
  }

validate_output:
  if (ascii_output) {
    bool glyph_match =
        caps.text_renderer == ASCII_RENDERER_GLYPH &&
        caps.render_mode != RENDER_MODE_HALF_BLOCK && dst_width > 0 &&
        dst_height > 0 && dst_width <= IMAGE_MAX_WIDTH / 8 &&
        dst_height <= IMAGE_MAX_HEIGHT / 8 &&
        (!caps.palette_explicit ||
         ascii_render_palette_supported(ASCII_RENDERER_GLYPH, palette_chars));
    if (!glyph_match && (size_t)utf8_display_width(palette_chars) !=
                            utf8_char_count(palette_chars)) {
      ascii_frame_source_t source = {.frame_data = ascii_output,
                                     .frame_size = strlen(ascii_output)};
      size_t normalized_size;
      char *rectangular = ascii_create_grid(&source, 1, dst_width, dst_height,
                                            &normalized_size);
      SAFE_FREE(ascii_output);
      ascii_output = rectangular;
    }
    if (!ascii_output)
      return NULL;
    acip_render_settings_t rendering = {.caps = caps};
    const char *contract_palette =
        glyph_match && !caps.palette_explicit
            ? " !\"#$%&'()*+,-./"
              "0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`"
              "abcdefghijklmnopqrstuvwxyz{|}~"
            : palette_chars;
    if (glyph_match && caps.palette_explicit)
      contract_palette =
          ascii_palette_for_glyphs(caps.palette_type, contract_palette);
    SAFE_STRNCPY(rendering.palette, contract_palette,
                 sizeof(rendering.palette));
    uint32_t effects = matrix_rain ? FRAME_RENDER_CONTRACT_RAIN : 0;
    if (session_frame_validate_contract(ascii_output, strlen(ascii_output),
                                        dst_width, dst_height, &rendering,
                                        effects) != ASCIICHAT_OK) {
      SAFE_FREE(ascii_output);
      return NULL;
    }
  }
  return ascii_output;
}

void mirror_submit_audio_samples(mirror_render_context_t *context,
                                 const float *samples, int count, int source) {
  if (!context)
    return;
  if (!samples || count <= 0 || count > 8192)
    return;
  audio_visualization_submit(source == AUDIO_VISUALIZATION_SOURCE_MIC
                                 ? AUDIO_VISUALIZATION_SOURCE_MIC
                                 : AUDIO_VISUALIZATION_SOURCE_MEDIA,
                             samples, (size_t)count);
}

char *mirror_render_audio_visualization(mirror_render_context_t *context,
                                        unsigned int width, unsigned int height,
                                        int source) {
  if (!context)
    return NULL;
  if (GET_OPTION(fft) && audio_visualization_fft_init() != ASCIICHAT_OK)
    return NULL;
  audio_visualization_source_t audio_source =
      source == AUDIO_VISUALIZATION_SOURCE_MIC
          ? AUDIO_VISUALIZATION_SOURCE_MIC
          : AUDIO_VISUALIZATION_SOURCE_MEDIA;
  char *text = GET_OPTION(fft) ? audio_visualization_render_fft(
                                     width, height, audio_source, true,
                                     AUDIO_VISUALIZATION_COLOR_BRIGHTER,
                                     GET_OPTION(flip_x), GET_OPTION(flip_y))
                               : audio_visualization_render_waveform(
                                     width, height, audio_source, true,
                                     AUDIO_VISUALIZATION_COLOR_BRIGHTER,
                                     GET_OPTION(flip_x), GET_OPTION(flip_y));
  if (text && session_frame_validate(text, strlen(text), width, height) !=
                  ASCIICHAT_OK) {
    SAFE_FREE(text);
    return NULL;
  }
  return text;
}

/** @} */
