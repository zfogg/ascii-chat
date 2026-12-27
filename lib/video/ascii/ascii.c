
/* Storage capacities in elements; text buffers include the terminating NUL. */

#include <ascii-chat/video/ascii/render/render.h>
/**
 * @file
 * @ingroup video
 * @brief 🖼️ Image-to-ASCII conversion with SIMD acceleration, color matching,
 * and terminal optimization
 */

/**
 * @weakgroup video
 * @{
 */

#include <ascii-chat/tui/controller.h>
#include <ascii-chat/tui/too_small.h>

#include <ascii-chat/ui/frame_buffer.h>
#include <ascii-chat/util/utf8.h>
#include <math.h>
#include <stdckdint.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#include <libplatform/compiler.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>

#include "resize.h"
#include <ascii-chat/common.h>
#include <ascii-chat/util/aspect_ratio.h>
#include <ascii-chat/util/overflow.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/video/ascii/ascii.h>
#include <ascii-chat/video/ascii/common.h>
#include <ascii-chat/video/ascii/scalar/background.h>
#include <ascii-chat/video/ascii/scalar/foreground.h>
#include <ascii-chat/video/ascii/scalar/halfblock.h>
#include <ascii-chat/video/rgba/color_filter.h>
#include <ascii-chat/video/rgba/image.h>
#include <ascii-chat/video/webcam/webcam.h>
#include <options/options.h>

/* ============================================================================
 * ASCII Art Video Processing
 * ============================================================================
 */

/*
 * Resize a source image to a terminal viewport while preserving its visual
 * aspect ratio. The source is cropped to the viewport's aspect ratio first,
 * so the output fills the viewport instead of introducing letterbox bars.
 * Terminal cells are approximately twice as tall as they are wide, hence the
 * factor of two in the source crop ratio.
 */
/* Nested resize calls occur during compositing; retain a small thread-local
 * pool so the render loop never enters tracked allocation. */
#define ASCII_RESIZE_WORKSPACE_POOL_SIZE 4
static _Thread_local int
    g_resize_columns_workspace[ASCII_RESIZE_WORKSPACE_POOL_SIZE]
                              [IMAGE_MAX_WIDTH];
static _Thread_local unsigned g_resize_workspace_depth;

static void image_resize_cover(const image_t *source, image_t *dest,
                               ssize_t viewport_width,
                               ssize_t viewport_height) {
  const double source_aspect = (double)source->w / (double)source->h;
  const double viewport_aspect =
      (double)viewport_width / ((double)viewport_height * 2.0);
  int crop_width = source->w;
  int crop_height = source->h;
  int crop_x = 0;
  int crop_y = 0;

  if (source_aspect > viewport_aspect) {
    crop_width = (int)lround((double)source->h * viewport_aspect);
    crop_width = crop_width < 1 ? 1 : crop_width;
    crop_width = crop_width > source->w ? source->w : crop_width;
    crop_x = (source->w - crop_width) / 2;
  } else if (source_aspect < viewport_aspect) {
    crop_height = (int)lround((double)source->w / viewport_aspect);
    crop_height = crop_height < 1 ? 1 : crop_height;
    crop_height = crop_height > source->h ? source->h : crop_height;
    crop_y = (source->h - crop_height) / 2;
  }

  // Horizontal source coordinates are identical for every destination row.
  unsigned workspace_index =
      g_resize_workspace_depth++ % ASCII_RESIZE_WORKSPACE_POOL_SIZE;
  int *source_columns = g_resize_columns_workspace[workspace_index];
  for (int left = 0; left < dest->w;) {
    int columns = dest->w - left;
    if (columns > IMAGE_MAX_WIDTH)
      columns = IMAGE_MAX_WIDTH;
    for (int x = 0; x < columns; ++x)
      source_columns[x] =
          crop_x + (int)(((int64_t)(left + x) * crop_width) / dest->w);
    int previous_source_y = -1;
    for (int y = 0; y < dest->h; y++) {
      int source_y = crop_y + (int)(((int64_t)y * crop_height) / dest->h);
      rgb_pixel_t *dest_row = dest->pixels + (size_t)y * dest->w + left;
      if (source_y == previous_source_y) {
        memcpy(dest_row, dest_row - dest->w,
               (size_t)columns * sizeof(*dest_row));
        continue;
      }
      previous_source_y = source_y;
      const rgb_pixel_t *source_row =
          source->pixels + (size_t)source_y * source->w;
      for (int x = 0; x < columns; x++)
        dest_row[x] = source_row[source_columns[x]];
    }
    left += columns;
  }
  --g_resize_workspace_depth;
}

// Fit the complete source into the physical viewport, leaving black bars.
// Half-block sampling doubles the destination height without changing geometry.
static void image_resize_contain(const image_t *source, image_t *dest,
                                 ssize_t columns, ssize_t rows) {
  ssize_t fitted_columns, fitted_rows;
  aspect_ratio(source->w, source->h, columns, rows, false, &fitted_columns,
               &fitted_rows);
  int width = (int)((int64_t)fitted_columns * dest->w / columns);
  int height = (int)((int64_t)fitted_rows * dest->h / rows);
  int left = (dest->w - width) / 2;
  int top = (dest->h - height) / 2;
  for (int y = 0; y < height; ++y) {
    int source_y = (int)((int64_t)y * source->h / height);
    const rgb_pixel_t *source_row =
        source->pixels + (size_t)source_y * (size_t)source->w;
    rgb_pixel_t *dest_row =
        dest->pixels + (size_t)(y + top) * (size_t)dest->w + left;
    for (int x = 0; x < width; ++x) {
      int source_x = (int)((int64_t)x * source->w / width);
      dest_row[x] = source_row[source_x];
    }
  }
}

void ascii_resize_viewport(const image_t *source, image_t *dest, ssize_t cols,
                           ssize_t rows, bool contain) {
  if (!source || !source->pixels || !dest || !dest->pixels || source->w <= 0 ||
      source->h <= 0 || dest->w <= 0 || dest->h <= 0 || cols <= 0 ||
      rows <= 0 || cols > INT_MAX || rows > INT_MAX) {
    SET_ERRNO(ERROR_INVALID_PARAM, "invalid image or viewport dimensions");
    return;
  }
  if (contain)
    image_resize_contain(source, dest, cols, rows);
  else
    image_resize_cover(source, dest, cols, rows);
}

asciichat_error_t ascii_write_init(int fd, bool reset_terminal) {
  // Validate file descriptor
  if (fd < 0) {
    log_error("Invalid file descriptor %d", fd);
    return ERROR_INVALID_PARAM;
  }

  // Only apply terminal control sequences if:
  // 1. reset_terminal is true (caller wants terminal reset)
  // 2. terminal_should_use_control_sequences() confirms it's safe (TTY, not
  // snapshot, not testing)
  if (reset_terminal &&
      terminal_should_use_control_sequences(fd, GET_OPTION(snapshot_mode))) {
    ui_controller_redraw();

    // Disable echo using platform abstraction
    if (terminal_set_echo(false) != 0) {
      log_error("Failed to disable echo for fd %d", fd);
      return ERROR_TERMINAL;
    }
    // Hide cursor using platform abstraction
    if (ui_controller_write(fd, "\033[?25l", 6) != ASCIICHAT_OK) {
      log_warn("Failed to hide cursor");
    }
  }
  log_dev("ASCII writer initialized");
  return ASCIICHAT_OK;
}

char *ascii_convert(image_t *original, const ssize_t width,
                    const ssize_t height, const bool color,
                    const bool _aspect_ratio, const bool stretch,
                    const char *palette_chars,
                    const char luminance_palette[ASCII_LUMINANCE_LEVELS]) {
  if (original == NULL || !palette_chars || !luminance_palette) {
    log_error("invalid parameters");
    return NULL;
  }

  // Check for empty strings
  if (palette_chars[0] == '\0' || luminance_palette[0] == '\0') {
    log_error("empty palette strings");
    return NULL;
  }

  // Start with the target dimensions requested by the user (or detected from
  // the terminal). These can be modified by aspect_ratio() if stretching is
  // disabled and one of the dimensions was left to be calculated
  // automatically.
  ssize_t resized_width = width;
  ssize_t resized_height = height;

  // If stretch is enabled, use full dimensions, otherwise calculate aspect
  // ratio
  if (_aspect_ratio) {
    // The server now provides images at width*2 x height pixels
    // The aspect_ratio function will handle terminal character aspect ratio
    aspect_ratio(original->w, original->h, resized_width, resized_height,
                 stretch, &resized_width, &resized_height);
  }

  // Calculate padding for centering
  size_t pad_width = 0;
  size_t pad_height = 0;

  if (_aspect_ratio) {
    // Only calculate padding when not stretching
    ssize_t pad_width_ss =
        width > resized_width ? (width - resized_width) / 2 : 0;
    pad_width = (size_t)pad_width_ss;

    ssize_t pad_height_ss =
        height > resized_height ? (height - resized_height) / 2 : 0;
    pad_height = (size_t)pad_height_ss;
  }

  // Resize the captured frame to the aspect-correct dimensions.
  if (resized_width <= 0 || resized_height <= 0) {
    log_error("Invalid dimensions for resize: width=%zd, height=%zd",
              resized_width, resized_height);
    return NULL;
  }

  // Validate dimensions fit in image_t's int fields before casting
  if (resized_width > INT_MAX || resized_height > INT_MAX) {
    log_error("Dimensions exceed INT_MAX: width=%zd, height=%zd", resized_width,
              resized_height);
    return NULL;
  }

  // Always resize to target dimensions
  image_t *resized = image_new((size_t)resized_width, (size_t)resized_height);
  if (!resized) {
    log_error("Failed to allocate resized image");
    return NULL;
  }

  image_clear(resized);
  image_resize(original, resized);

  char *ascii;
  if (color) {
    // Check for half-block mode first
    if (GET_OPTION(render_mode) == RENDER_MODE_HALF_BLOCK) {
      const uint8_t *rgb_data = (const uint8_t *)resized->pixels;
      ascii = ascii_render_halfblocks(rgb_data, resized->w, resized->h, 0,
                                      ASCII_COLOR_TRUE, simd_cells_backend());
    } else {
      // Standard color modes (foreground/background)
      bool use_background = (GET_OPTION(render_mode) == RENDER_MODE_BACKGROUND);
      ascii =
          image_print_color_simd(resized, use_background, false, palette_chars);
    }
  } else {
    // Use grayscale/monochrome conversion with client's palette
    ascii = image_print(resized, palette_chars);
  }

  if (!ascii) {
    log_error("Failed to convert image to ASCII");
    image_destroy(resized);
    return NULL;
  }

  size_t ascii_len = strlen(ascii);
  if (ascii_len == 0) {
    log_error(
        "ASCII conversion returned empty string (resized dimensions: %dx%d)",
        resized->w, resized->h);
    SAFE_FREE(ascii);
    image_destroy(resized);
    return NULL;
  }

  char *ascii_width_padded = ascii_pad_frame_width(ascii, pad_width);
  SAFE_FREE(ascii);

  char *ascii_padded = ascii_pad_frame_height(ascii_width_padded, pad_height);
  SAFE_FREE(ascii_width_padded);

  // Only destroy resized if we allocated it (not when using original directly)
  image_destroy(resized);

  return ascii_padded;
}

// Capability-aware ASCII conversion using terminal capabilities
char *ascii_convert_with_capabilities(image_t *original, const ssize_t width,
                                      const ssize_t height,
                                      const terminal_capabilities_t *caps,
                                      const bool use_aspect_ratio,
                                      const bool stretch,
                                      const char *palette_chars) {

  return ascii_convert_with_capabilities_fit(original, width, height, caps,
                                             use_aspect_ratio, stretch,
                                             palette_chars, false);
}

char *ascii_convert_with_capabilities_fit(
    image_t *original, const ssize_t width, const ssize_t height,
    const terminal_capabilities_t *caps, const bool use_aspect_ratio,
    const bool stretch, const char *palette_chars, const bool contain) {

  return ascii_convert_with_capabilities_workspace(
      original, width, height, caps, use_aspect_ratio, stretch, palette_chars,
      contain, NULL);
}

char *ascii_convert_with_capabilities_workspace(
    image_t *original, const ssize_t width, const ssize_t height,
    const terminal_capabilities_t *caps, const bool use_aspect_ratio,
    const bool stretch, const char *palette_chars, const bool contain,
    image_t **workspace) {

  return ascii_convert_with_buffers(original, width, height, caps,
                                    use_aspect_ratio, stretch, palette_chars,
                                    contain, workspace, NULL);
}

char *ascii_convert_with_buffers(const image_t *original, const ssize_t width,
                                 const ssize_t height,
                                 const terminal_capabilities_t *caps,
                                 const bool use_aspect_ratio,
                                 const bool stretch, const char *palette_chars,
                                 const bool contain, image_t **workspace,
                                 outbuf_t *output) {
  return ascii_convert_with_buffers_stabilized(
      original, width, height, caps, use_aspect_ratio, stretch, palette_chars,
      contain, workspace, output, NULL);
}

char *ascii_convert_with_buffers_stabilized(
    const image_t *original, const ssize_t width, const ssize_t height,
    const terminal_capabilities_t *caps, const bool use_aspect_ratio,
    const bool stretch, const char *palette_chars, const bool contain,
    image_t **workspace, outbuf_t *output, ascii_stabilizer_t *stabilizer) {
  if (original == NULL || caps == NULL) {
    log_error("Invalid parameters for ascii_convert_with_capabilities");
    return NULL;
  }

  // Validate original image dimensions to detect corruption
  if (original->w <= 0 || original->w > 10000 || original->h <= 0 ||
      original->h > 10000) {
    log_error("Invalid original image dimensions detected: w=%d, h=%d (likely "
              "corrupted)",
              original->w, original->h);
    return NULL;
  }

  if (original->pixels == NULL) {
    log_error("Original image pixels pointer is NULL");
    return NULL;
  }

  // Start with the target dimensions requested by the user.
  ssize_t resized_width = width;
  ssize_t resized_height = height;

  // Both contain and cover produce a complete viewport, including any black
  // bars.

  // Preserve an 8x8 sample grid for each glyph in the experimental renderer.
  bool explicit_palette = caps->palette_explicit;
  if (caps->text_renderer == ASCII_RENDERER_GLYPH && explicit_palette &&
      !ascii_render_palette_supported(ASCII_RENDERER_GLYPH, palette_chars)) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Glyph palette contains characters without glyph masks");
    return NULL;
  }
  bool glyph_match = caps->text_renderer == ASCII_RENDERER_GLYPH &&
                     caps->render_mode != RENDER_MODE_HALF_BLOCK &&
                     resized_width > 0 && resized_height > 0 &&
                     resized_width <= IMAGE_MAX_WIDTH / 8 &&
                     resized_height <= IMAGE_MAX_HEIGHT / 8;
  if (glyph_match) {
    resized_width *= 8;
    resized_height *= 8;
  }

  // Half-block mode doubles height for 2x vertical resolution (AFTER aspect
  // ratio)
  if (caps->render_mode == RENDER_MODE_HALF_BLOCK &&
      ckd_mul(&resized_height, resized_height, 2)) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Half-block viewport height overflows");
    return NULL;
  }

  // Fitting is performed inside the pixel viewport, so ANSI padding is not
  // needed.
  size_t pad_width = 0;
  size_t pad_height = 0;

  // Resize the captured frame to the aspect-correct dimensions
  if (resized_width <= 0 || resized_height <= 0) {
    log_error("Invalid dimensions for resize: width=%zd, height=%zd",
              resized_width, resized_height);
    return NULL;
  }

  // Validate dimensions fit in image_t's int fields before casting
  if (resized_width > INT_MAX || resized_height > INT_MAX) {
    log_error("Dimensions exceed INT_MAX: width=%zd, height=%zd", resized_width,
              resized_height);
    return NULL;
  }

  // PROFILING: Time image allocation and resize
  uint64_t prof_alloc_start_ns = time_get_ns();

  if (workspace && *workspace &&
      ((*workspace)->w != resized_width || (*workspace)->h != resized_height)) {
    image_destroy(*workspace);
    *workspace = NULL;
  }
  image_t *resized = workspace ? *workspace : NULL;
  if (!resized)
    resized = image_new((size_t)resized_width, (size_t)resized_height);
  if (workspace)
    *workspace = resized;
  if (!resized) {
    log_error("Failed to allocate resized image");
    return NULL;
  }

  image_clear(resized);

  uint64_t prof_alloc_end_ns = time_get_ns();

  uint64_t prof_resize_start_ns = prof_alloc_end_ns;

  if (use_aspect_ratio && !stretch) {
    // Fit using terminal cells; half-block pixel height is only the sampling
    // resolution.
    ascii_resize_viewport(original, resized, width, height, contain);
  } else {
    image_resize(original, resized);
  }

  uint64_t prof_resize_end_ns = time_get_ns();

  // Check original image before resize (validate dimensions to prevent integer
  // overflow)
  int orig_black = 0, orig_total = 0;
  if (original->w > 0 && original->w <= 10000 && original->h > 0 &&
      original->h <= 10000) {
    int64_t total_pixels = (int64_t)original->w * original->h;
    int sample_size = (total_pixels < 1000) ? (int)total_pixels : 1000;
    for (int i = 0; i < sample_size; i++) {
      rgb_pixel_t p = original->pixels[i];
      orig_total++;
      if (p.r == 0 && p.g == 0 && p.b == 0)
        orig_black++;
    }
    log_debug_every(5 * NS_PER_SEC_INT,
                    ">>> ORIGINAL image: %d/%d pixels are black (%.1f%%), "
                    "first pixel=RGB(%d,%d,%d)\n",
                    orig_black, orig_total,
                    orig_total > 0 ? 100.0 * orig_black / orig_total : 0,
                    original->pixels[0].r, original->pixels[0].g,
                    original->pixels[0].b);
  } else {
    log_warn("Skipping debug check: corrupted image dimensions (w=%d, h=%d)",
             original->w, original->h);
  }

  // PROFILING: Time ASCII print
  uint64_t prof_print_start_ns = prof_resize_end_ns;

  // DEBUG: Log dimensions going to renderer
  log_debug_every(
      10 * US_PER_SEC_INT,
      "original=%dx%d, requested=%zdx%zd, resized=%dx%d, pad=%zux%zu (mode=%d)",
      original->w, original->h, width, height, resized->w, resized->h,
      pad_width, pad_height, caps->render_mode);

  // Check if image is all black
  int black_pixels = 0, total_pixels = 0;
  for (int i = 0; i < resized->w * resized->h && i < 1000; i++) {
    rgb_pixel_t p = resized->pixels[i];
    total_pixels++;
    if (p.r == 0 && p.g == 0 && p.b == 0)
      black_pixels++;
  }
  log_debug_every(5 * NS_PER_SEC_INT,
                  ">>> Resized image check: %d/%d pixels are black (%.1f%%), "
                  "first pixel=RGB(%d,%d,%d)\n",
                  black_pixels, total_pixels,
                  total_pixels > 0 ? 100.0 * black_pixels / total_pixels : 0,
                  resized->pixels[0].r, resized->pixels[0].g,
                  resized->pixels[0].b);

  // Apply the target client's filter after resizing, so it is scoped to this
  // client and never mutates the shared source frame.
  if (caps->color_filter != COLOR_FILTER_NONE) {
    const float time_seconds = (float)time_get_ns() / (float)NS_PER_SEC_INT;
    if (apply_color_filter((uint8_t *)resized->pixels, (uint32_t)resized->w,
                           (uint32_t)resized->h,
                           (uint32_t)(resized->w * sizeof(rgb_pixel_t)),
                           caps->color_filter, time_seconds) != 0) {
      log_warn("Failed to apply client color filter %d", caps->color_filter);
    }
  }

  // Use the capability-aware image printing function with client's palette
  // History belongs to this stream and is scoped to the current thread's
  // conversion.
  ascii_stabilizer_t *active_stabilizer = NULL;
  if (stabilizer) {
    uint64_t configuration = 1469598103934665603ULL;
    const unsigned values[] = {(unsigned)caps->text_renderer,
                               (unsigned)caps->color_level,
                               (unsigned)caps->render_mode,
                               (unsigned)caps->color_filter,
                               (unsigned)explicit_palette,
                               (unsigned)use_aspect_ratio,
                               (unsigned)stretch,
                               (unsigned)contain,
                               (unsigned)original->w,
                               (unsigned)original->h};
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i) {
      configuration ^= values[i];
      // FNV multiplication intentionally wraps modulo 2^64.
      (void)ckd_mul(&configuration, configuration, UINT64_C(1099511628211));
    }
    if (palette_chars) {
      for (const unsigned char *p = (const unsigned char *)palette_chars; *p;
           ++p) {
        configuration ^= *p;
        (void)ckd_mul(&configuration, configuration, UINT64_C(1099511628211));
      }
    }
    size_t history_height =
        (size_t)height *
        (caps->render_mode == RENDER_MODE_HALF_BLOCK ? 2u : 1u);
    if (ascii_stabilizer_prepare(stabilizer, (size_t)width, history_height,
                                 configuration) == ASCIICHAT_OK) {
      uint64_t now = time_get_ns();
      stabilizer->elapsed_ns =
          stabilizer->fixed_step_ns
              ? stabilizer->fixed_step_ns
              : (stabilizer->last_timestamp_ns &&
                         now >= stabilizer->last_timestamp_ns
                     ? now - stabilizer->last_timestamp_ns
                     : UINT64_MAX);
      stabilizer->last_timestamp_ns = now;
      active_stabilizer = stabilizer;
    }
  }
  ascii_stabilizer_t *previous_stabilizer =
      ascii_stabilizer_set_target(active_stabilizer);
  outbuf_t *previous_output = ascii_render_set_output_target(output);
  ascii_color_t glyph_color =
      caps->color_level == TERM_COLOR_TRUECOLOR ? ASCII_COLOR_TRUE
      : caps->color_level == TERM_COLOR_256     ? ASCII_COLOR_256
      : caps->color_level == TERM_COLOR_16      ? ASCII_COLOR_16
                                                : ASCII_COLOR_NONE;
  const ascii_render_options_t glyph_options = {
      .kind = ASCII_RENDERER_GLYPH,
      .color = glyph_color,
      .palette = explicit_palette ? ascii_palette_for_glyphs(caps->palette_type,
                                                             palette_chars)
                                  : NULL,
      .backend = simd_cells_backend(),
      .background = caps->render_mode == RENDER_MODE_BACKGROUND};
  char *ascii =
      glyph_match ? ascii_render_image(resized, &glyph_options)
                  : image_print_with_capabilities(resized, caps, palette_chars);
  ascii_render_set_output_target(previous_output);
  ascii_stabilizer_set_target(previous_stabilizer);

  uint64_t prof_print_end_ns = time_get_ns();

  uint64_t alloc_time_us =
      time_ns_to_us(time_elapsed_ns(prof_alloc_start_ns, prof_alloc_end_ns));
  uint64_t resize_time_us =
      time_ns_to_us(time_elapsed_ns(prof_resize_start_ns, prof_resize_end_ns));
  uint64_t print_time_us =
      time_ns_to_us(time_elapsed_ns(prof_print_start_ns, prof_print_end_ns));

  // PROFILING: Time padding
  uint64_t prof_pad_start_ns = time_get_ns();

  if (!ascii) {
    log_error("Failed to convert image to ASCII using terminal capabilities");
    if (!workspace)
      image_destroy(resized);
    return NULL;
  }

  size_t ascii_len = strlen(ascii);
  if (ascii_len == 0) {
    log_error("Capability-aware ASCII conversion returned empty string "
              "(resized dimensions: %dx%d)",
              resized->w, resized->h);
    if (!output)
      SAFE_FREE(ascii);
    if (!workspace)
      image_destroy(resized);
    return NULL;
  }

  // Pixel fitting already produced the complete viewport. Return that buffer
  // directly instead of allocating two identical copies for zero padding.
  char *ascii_padded = ascii;

  uint64_t prof_pad_end_ns = time_get_ns();

  uint64_t pad_time_ns = time_elapsed_ns(prof_pad_start_ns, prof_pad_end_ns);
  log_debug_every(US_PER_SEC_INT,
                  "ASCII_STAGE: alloc_ms=%.3f resize_ms=%.3f glyph_ms=%.3f "
                  "padding_ms=%.3f bytes=%zu",
                  (double)alloc_time_us / 1000, (double)resize_time_us / 1000,
                  (double)print_time_us / 1000,
                  (double)pad_time_ns / NS_PER_MS_INT, ascii_len);

  if (!workspace)
    image_destroy(resized);

  return ascii_padded;
}

// NOTE: ascii_convert_with_custom_palette removed - use
// ascii_convert_with_capabilities() with enhanced terminal_capabilities_t

asciichat_error_t ascii_write(const char *frame) {
  if (frame == NULL) {
    log_warn("Attempted to write NULL frame");
    return ERROR_INVALID_PARAM;
  }

  if (!terminal_should_use_control_sequences(STDOUT_FILENO,
                                             GET_OPTION(snapshot_mode)))
    return ui_controller_write(STDOUT_FILENO, frame, strlen(frame));
  size_t len = strlen(frame);
  char *output = SAFE_MALLOC(len + 3, char *);
  if (!output)
    return SET_ERRNO(ERROR_MEMORY, "Cannot allocate ASCII presentation");
  // NOLINTNEXTLINE(bugprone-not-null-terminated-result) - length-delimited
  // output
  memcpy(output, "\033[H", 3);
  // NOLINTNEXTLINE(bugprone-not-null-terminated-result) - length-delimited
  // output
  memcpy(output + 3, frame, len);
  asciichat_error_t result = ui_controller_present(
      UI_SCREEN_MEDIA, STDOUT_FILENO,
      (terminal_size_t){.cols = UI_MEDIA_MIN_COLS, .rows = UI_MEDIA_MIN_ROWS},
      output, len + 3);
  SAFE_FREE(output);
  return result;
}

void ascii_write_destroy(int fd, bool reset_terminal) {
#if PLATFORM_WINDOWS
  (void)fd; // Unused on Windows - terminal operations use stdout directly
#endif
  // console_clear(fd);
  // cursor_reset(fd);
  // Only restore terminal state if:
  // 1. reset_terminal is true (caller wants terminal restore)
  // 2. terminal_should_use_control_sequences() confirms it's safe (TTY, not
  // snapshot, not testing)
  if (reset_terminal &&
      terminal_should_use_control_sequences(fd, GET_OPTION(snapshot_mode))) {
    // Show cursor using platform abstraction
    if (ui_controller_write(fd, "\033[?25h", 6) != ASCIICHAT_OK) {
      log_warn("Failed to show cursor");
    }

    // Re-enable echo using platform abstraction
    if (terminal_set_echo(true) != 0) {
      log_warn("Failed to re-enable echo");
    }
  }
  log_debug("ASCII writer destroyed");
}

/*
 * Pads each line of an ASCII frame with a given number of leading space
 * characters. The function allocates a new buffer large enough to hold the
 * padded frame and returns a pointer to it. The caller is responsible for
 * freeing the returned buffer.
 *
 * Parameters:
 *   frame      The original, null-terminated ASCII frame. It is expected to
 *              contain `\n` at the end of every visual row.
 *   pad_left   How many space characters to add in front of every visual row.
 *
 * Returns:
 *   A newly allocated, null-terminated string that contains the padded frame
 *   on success, or NULL if either `frame`.
 */
char *ascii_pad_frame_width(const char *frame, size_t pad_left) {
  if (!frame) {
    SET_ERRNO(ERROR_INVALID_PARAM, "frame is NULL");
    return NULL;
  }

  if (pad_left == 0) {
    // Nothing to do; return a copy so the caller can free it safely without
    // worrying about the original allocation strategy.
    size_t orig_len = strlen(frame);
    char *copy;
    copy = SAFE_MALLOC(orig_len + 1, char *);
    SAFE_MEMCPY(copy, orig_len + 1, frame, orig_len + 1);
    return copy;
  }

  // Count how many visual rows we have (lines terminated by '\n') to determine
  // the final buffer size.
  size_t line_count = 1; // There is always at least the first line
  const char *char_in_frame = frame;
  while (*char_in_frame) {
    if (*char_in_frame == '\n') {
      line_count++;
    }
    char_in_frame++;
  }

  // Total length of the source plus padding.
  const size_t frame_len = strlen(frame);
  size_t padding_len, buffer_size;
  if (ckd_mul(&padding_len, line_count, pad_left) ||
      ckd_add(&buffer_size, frame_len, padding_len) ||
      ckd_add(&buffer_size, buffer_size, 1)) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Padded frame width exceeds buffer limits");
    return NULL;
  }

  char *buffer;
  buffer = SAFE_MALLOC(buffer_size, char *);

  // Build the padded frame.
  bool at_line_start = true;
  const char *src = frame;
  char *position = buffer;

  while (*src) {
    if (at_line_start) {
      // Insert the requested amount of spaces in front of every visual row.
      size_t remaining = buffer_size - (size_t)(position - buffer);
      SAFE_MEMSET(position, remaining, ' ', (size_t)pad_left);
      position += pad_left;
      at_line_start = false;
    }

    *position++ = *src;

    if (*src == '\n') {
      at_line_start = true;
    }

    src++;
  }

  *position = '\0';
  return buffer;
}

asciichat_error_t ascii_grid_layout(int source_count, int width, int height,
                                    int *grid_cols, int *grid_rows) {
  if (source_count <= 0 || width <= 0 || height <= 0 || !grid_cols ||
      !grid_rows)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid grid dimensions");
  // Multiple sources: create grid layout
  // Calculate grid dimensions that maximize the use of terminal space
  // Character aspect ratio: terminal chars are typically ~2x taller than wide
  float char_aspect = 2.0f;

  float best_score = -1.0f;
  int best_cols = 1;
  int best_rows = source_count;

  // A cell needs at least ten columns even before separators.
  for (int test_cols = 1; test_cols <= source_count && test_cols <= width / 10;
       test_cols++) {
    int remainder = source_count % test_cols;
    int test_rows = source_count / test_cols + (remainder != 0);

    // Skip configurations with too many empty cells.
    int empty_cells = remainder ? test_cols - remainder : 0;
    if (empty_cells > source_count / 2)
      continue; // Don't waste more than 50% space

    // Calculate the size each cell would have
    int cell_width = (width - (test_cols - 1)) / test_cols; // -1 per separator
    int cell_height =
        (height - (test_rows - 1)) / test_rows; // -1 per separator

    // Skip if cells would be too small
    if (cell_width < 10 || cell_height < 3)
      continue;

    // Calculate the aspect ratio of each cell (accounting for char aspect)
    float cell_aspect = ((float)cell_width / (float)cell_height) / char_aspect;

    // Score based on how close to square (1:1) each video cell would be
    // This naturally adapts to any terminal size
    float aspect_score =
        1.0f - fabsf(logf(cell_aspect)); // log makes it symmetric around 1
    if (aspect_score < 0)
      aspect_score = 0;

    // Bonus for better space utilization
    float utilization =
        (float)source_count / (float)((int64_t)test_cols * test_rows);

    // For 2 clients specifically, heavily weight the aspect score
    // This makes 2 clients naturally go horizontal on wide terminals and
    // vertical on tall ones
    float total_score;
    if (source_count == 2) {
      // For 2 clients, we want the layout that gives the most square-ish cells
      total_score = aspect_score * 0.9f + utilization * 0.1f;
    } else {
      // For 3+ clients, balance aspect ratio with space utilization
      total_score = aspect_score * 0.7f + utilization * 0.3f;
    }

    // Small bonus for simpler grids (prefer 2x2 over 3x1, etc.)
    if (test_cols == test_rows) {
      total_score += 0.05f; // Slight preference for square grids
    }

    if (total_score > best_score) {
      best_score = total_score;
      best_cols = test_cols;
      best_rows = test_rows;
    }
  }

  *grid_cols = best_cols;
  *grid_rows = best_rows;
  return ASCIICHAT_OK;
}

/**
 * Creates a grid layout from multiple ASCII frame sources with | and _
 * separators.
 *
 * Parameters:
 *   sources       Array of ASCII frame sources to combine
 *   source_count  Number of sources in the array
 *   width         Target width of the output grid
 *   height        Target height of the output grid
 *   out_size      Output parameter for the size of the returned buffer
 *
 * Returns:
 *   A newly allocated, null-terminated string containing the grid layout,
 *   or NULL on error. Caller must free the returned buffer.
 */
char *ascii_create_grid(ascii_frame_source_t *sources, int source_count,
                        int width, int height, size_t *out_size) {
  if (!sources || source_count <= 0 || width <= 0 || height <= 0 || !out_size) {
    return NULL;
  }

  int grid_cols, grid_rows;
  if (ascii_grid_layout(source_count, width, height, &grid_cols, &grid_rows) !=
      ASCIICHAT_OK)
    return NULL;

  // Calculate dimensions for each cell (leave 1 char for separators)
  int cell_width = (width - (grid_cols - 1)) / grid_cols;
  int cell_height = (height - (grid_rows - 1)) / grid_rows;

  if (source_count > 1 && (cell_width < 10 || cell_height < 3)) {
    // Too small for grid layout, just use first source
    char *result;
    size_t buffer_size;
    if (ckd_add(&buffer_size, sources[0].frame_size, 1)) {
      SET_ERRNO(ERROR_INVALID_PARAM, "Grid source exceeds buffer limits");
      return NULL;
    }
    result = SAFE_MALLOC(buffer_size, char *);
    if (sources[0].frame_data && sources[0].frame_size > 0) {
      SAFE_MEMCPY(result, buffer_size, sources[0].frame_data,
                  sources[0].frame_size);
      result[sources[0].frame_size] = '\0';
      *out_size = sources[0].frame_size;
    } else {
      // Handle NULL or empty frame data
      result[0] = '\0';
      *out_size = 0;
    }
    return result;
  }

  if (source_count == 1) {
    source_count = 1;
    grid_cols = grid_rows = 1;
    cell_width = width;
    cell_height = height;
  }

  // ANSI bytes consume storage but no terminal columns. Build rows in order
  // instead of copying colored strings into fixed one-byte character slots.
  frame_buffer_t *buf = frame_buffer_create(1, 1);
  if (!buf)
    return NULL;
  size_t *positions =
      SAFE_CALLOC((size_t)source_count, sizeof(size_t), size_t *);
  int vertical_padding = 0;
  if (source_count == 1 && sources[0].frame_data) {
    int lines = 0;
    size_t length = strnlen(sources[0].frame_data, sources[0].frame_size);
    for (size_t i = 0; i < length && lines < height; ++i)
      if (sources[0].frame_data[i] == '\n')
        ++lines;
    if (lines < height && length && sources[0].frame_data[length - 1] != '\n')
      ++lines;
    vertical_padding = lines < height ? (height - lines) / 2 : 0;
  }

  const unsigned row_stride = (unsigned)cell_height + 1;
  for (int row = 0; row < height; ++row) {
    int grid_row = (int)((unsigned)row / row_stride);
    int cell_row = (int)((unsigned)row % row_stride);
    int columns = 0;
    for (int col = 0; col < grid_cols; ++col) {
      int64_t src = (int64_t)grid_row * grid_cols + col;
      bool separator = cell_row == cell_height && grid_row < grid_rows - 1;
      int visible = 0;
      if (!separator && src < source_count && sources[src].frame_data &&
          row >= vertical_padding) {
        const char *data = sources[src].frame_data;
        size_t start = positions[src];
        size_t end = start;
        while (end < sources[src].frame_size && data[end] && data[end] != '\n')
          ++end;
        size_t line_length = end - start;
        if (line_length > INT_MAX) {
          SAFE_FREE(positions);
          frame_buffer_destroy(buf);
          SET_ERRNO(ERROR_INVALID_PARAM,
                    "ASCII source line exceeds supported length");
          return NULL;
        }
        size_t copy =
            utf8_prefix_bytes_for_width(data + start, line_length, cell_width);
        visible = utf8_display_width_n(data + start, copy);
        int padding = source_count == 1 ? (cell_width - visible) / 2 : 0;
        for (int i = 0; i < padding; ++i)
          frame_buffer_append(buf, " ", 1);
        frame_buffer_append(buf, data + start, (size_t)copy);
        if (memchr(data + start, '\033', (size_t)copy))
          frame_buffer_append(buf, "\033[0m", 4);
        visible += padding;
        positions[src] =
            end < sources[src].frame_size && data[end] == '\n' ? end + 1 : end;
      }
      for (int i = visible; i < cell_width; ++i)
        frame_buffer_append(buf, separator ? "_" : " ", 1);
      columns += cell_width;
      if (col < grid_cols - 1) {
        frame_buffer_append(buf, separator ? "+" : "|", 1);
        ++columns;
      }
    }
    for (; columns < width; ++columns)
      frame_buffer_append(buf, " ", 1);
    if (row < height - 1)
      frame_buffer_append(buf, "\r\n", 2);
  }
  SAFE_FREE(positions);
  *out_size = frame_buffer_get_length(buf);
  char *result = SAFE_MALLOC(*out_size + 1, char *);
  memcpy(result, frame_buffer_get_content(buf), *out_size);
  result[*out_size] = '\0';
  frame_buffer_destroy(buf);
  return result;
}

/**
 * Adds vertical padding (blank lines) to center a frame vertically.
 *
 * Parameters:
 *   frame        The input ASCII frame to pad vertically.
 *   pad_top      Number of blank lines to add at the top.
 *
 * Returns:
 *   A newly allocated, null-terminated string with vertical padding,
 *   or NULL if frame is NULL.
 *
 * NOTE: Uses plain newlines instead of ANSI escape sequences to support
 * both TTY and piped/redirected output. TTY flicker prevention is handled
 * by the display layer (e.g., display.c) when appropriate.
 */
char *ascii_pad_frame_height(const char *frame, size_t pad_top) {
  if (!frame) {
    return NULL;
  }

  if (pad_top == 0) {
    // Nothing to do; return a copy because the caller knows to free() the
    // value.
    size_t orig_len = strlen(frame);
    char *copy;
    copy = SAFE_MALLOC(orig_len + 1, char *);
    SAFE_MEMCPY(copy, orig_len + 1, frame, orig_len + 1);
    return copy;
  }

  // Calculate buffer size needed
  // Each padding row needs: 1 newline character per padding row
  size_t frame_len = strlen(frame);
  size_t buffer_size;
  if (ckd_add(&buffer_size, frame_len, pad_top) ||
      ckd_add(&buffer_size, buffer_size, 1)) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Padded frame height exceeds buffer limits");
    return NULL;
  }

  char *buffer;
  buffer = SAFE_MALLOC(buffer_size, char *);

  char *position = buffer;

  // Add top padding with plain newlines
  // Use plain newlines instead of ANSI escape sequences so the output works
  // when redirected to pipes or files, not just TTY
  for (size_t i = 0; i < pad_top; i++) {
    *position++ = '\n';
  }

  // Copy the original frame
  size_t remaining = frame_len + 1;
  SAFE_MEMCPY(position, remaining, frame, frame_len);
  position += frame_len;
  *position = '\0';

  return buffer;
}

/**
 * @brief Convert image to ASCII art with terminal capabilities
 * @param image Image to convert (must not be NULL)
 * @param caps Terminal capabilities structure
 * @param palette Palette characters to use for conversion
 * @return ASCII art string, or NULL on error
 *
 * Converts an image to ASCII art using the provided terminal capabilities.
 * Automatically selects the best rendering method based on terminal
 * capabilities.
 *
 * @note Returns dynamically allocated string that must be freed by caller.
 */
char *image_print_with_capabilities(const image_t *image,
                                    const terminal_capabilities_t *caps,
                                    const char *palette) {
  if (!image || !caps || !palette) {
    return NULL;
  }

  terminal_color_mode_t color_level = caps->color_level;
  terminal_render_mode_t render_mode = caps->render_mode;

  // Half-block mode: dispatch to halfblock renderers by color depth
  if (render_mode == RENDER_MODE_HALF_BLOCK) {
    const uint8_t *rgb_data = (const uint8_t *)image->pixels;
    switch (color_level) {
    case TERM_COLOR_TRUECOLOR:
      return ascii_render_halfblocks(rgb_data, image->w, image->h, 0,
                                     ASCII_COLOR_TRUE, simd_cells_backend());
    case TERM_COLOR_256:
      return ascii_render_halfblocks(rgb_data, image->w, image->h, 0,
                                     ASCII_COLOR_256, simd_cells_backend());
    case TERM_COLOR_16:
      return ascii_render_halfblocks(rgb_data, image->w, image->h, 0,
                                     ASCII_COLOR_16, simd_cells_backend());
    case TERM_COLOR_NONE:
    case TERM_COLOR_AUTO:
    default:
      return ascii_render_halfblocks(rgb_data, image->w, image->h, 0,
                                     ASCII_COLOR_NONE, simd_cells_backend());
    }
  }

  // Foreground/background modes: dispatch by color depth
  switch (color_level) {
  case TERM_COLOR_TRUECOLOR: {
    bool use_background = (render_mode == RENDER_MODE_BACKGROUND);
    return image_print_color_simd((image_t *)image, use_background, false,
                                  palette);
  }
  case TERM_COLOR_256:
    return ascii_render(image, palette, ASCII_COLOR_256,
                        render_mode == RENDER_MODE_BACKGROUND, false,
                        simd_cells_backend());
  case TERM_COLOR_16:
    return ascii_render(image, palette, ASCII_COLOR_16,
                        render_mode == RENDER_MODE_BACKGROUND, false,
                        simd_cells_backend());
  case TERM_COLOR_NONE:
  case TERM_COLOR_AUTO:
  default:
    return image_print(image, palette);
  }
}

/** @} */
