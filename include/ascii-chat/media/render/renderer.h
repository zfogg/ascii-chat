/**
 * @weakgroup media
 * @{
 */

/**
 * @file
 * @ingroup media
 * @brief Terminal-to-pixel renderer and render-file output (audio + video)
 *
 * Supports theme-aware rendering that adapts colors based on the terminal's
 * background theme (dark or light) for optimal readability.
 */
#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <libplatform/filesystem.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ── Platform renderer ─────────────────────────────────────────────────────

typedef struct terminal_renderer_s terminal_renderer_t;

/**
 * @brief Terminal rendering theme
 *
 * Determines color palette for pixel-based ANSI text rendering.
 * When TERM_RENDERER_THEME_AUTO is used, theme is detected from
 * terminal_has_dark_background() to adapt colors to user's theme.
 */
typedef enum {
  TERM_RENDERER_THEME_DARK =
      0, /**< Dark theme: use light colors for dark background */
  TERM_RENDERER_THEME_LIGHT =
      1, /**< Light theme: use dark colors for light background */
  TERM_RENDERER_THEME_AUTO =
      2, /**< Auto-detect theme from terminal (default) */
} term_renderer_theme_t;

typedef struct {
  int cols;
  int rows;
  double font_size_pt; // point size, default 12.0 (fractional sizes supported)
  term_renderer_theme_t theme;
  char font_spec[PLATFORM_MAX_PATH_LENGTH]; // resolved by
                                            // platform_font_resolve()
  bool font_is_path;        // true = file path, false = name or bundled data
  const uint8_t *font_data; // non-NULL → load from memory
  size_t font_data_size;
  /**
   * @brief For term renderer config, this is the live record that ties `cols`,
   * `rows`, `font_size_pt`, `theme` together. The owning code creates it,
   * updates it while work is active, and releases its handles and pointed-to
   * storage before freeing the record.
   */
} term_renderer_config_t;

/**
 * @brief Calculate a renderer grid for a pixel surface.
 *
 * A zero configured dimension derives the cell count from the target surface
 * and font size. Non-zero dimensions are preserved exactly, which lets live
 * options override only one axis without duplicating terminal-cell geometry
 * in platform UI code.
 */
asciichat_error_t term_renderer_calculate_surface_grid(int pixel_width, int pixel_height, double font_size_pt,
                                                       int configured_cols, int configured_rows, int *out_cols,
                                                       int *out_rows);

// Implemented in lib/media/render/terminal.c using FreeType on all platforms.
ASCIICHAT_API asciichat_error_t term_renderer_create(
    const term_renderer_config_t *cfg, terminal_renderer_t **out);
/** Enable raster Zalgo (1-10), or disable with zero. */
ASCIICHAT_API asciichat_error_t term_renderer_set_zalgo(terminal_renderer_t *r,
                                                        int level);

ASCIICHAT_API asciichat_error_t term_renderer_feed(terminal_renderer_t *r,
                                                   const char *ansi_frame,
                                                   size_t len);
ASCIICHAT_API const uint8_t *term_renderer_pixels(terminal_renderer_t *r);
ASCIICHAT_API int term_renderer_width_px(terminal_renderer_t *r);
ASCIICHAT_API int term_renderer_height_px(terminal_renderer_t *r);
ASCIICHAT_API int term_renderer_pitch(terminal_renderer_t *r);
ASCIICHAT_API int term_renderer_get_cols(terminal_renderer_t *r);
ASCIICHAT_API int term_renderer_get_rows(terminal_renderer_t *r);
ASCIICHAT_API void term_renderer_destroy(terminal_renderer_t *r);

// ── Render-file orchestrator ──────────────────────────────────────────────

typedef struct render_file_ctx_s render_file_ctx_t;
typedef asciichat_error_t (*render_file_caption_audio_fn)(const float *samples,
                                                          size_t count);

/** Set the CLI recording's PCM consumer and optional staging output before
 * launch. */
ASCIICHAT_API void
render_file_set_caption_export(render_file_caption_audio_fn audio,
                               const char *staging_output);

/** Paint timed cues on a completed recording or stream the captioned MP4. */
ASCIICHAT_API asciichat_error_t caption_burn_recording(const char *output,
                                                       const char *staging,
                                                       const char *words);

// Create: allocates renderer + FFmpeg encoder.
// cols/rows from terminal size; fps/theme from GET_OPTION().
ASCIICHAT_API asciichat_error_t render_file_create(const char *output_path,
                                                   int cols, int rows, int fps,
                                                   int theme,
                                                   render_file_ctx_t **out);

// Feed one ANSI frame string — renders pixels then writes to encoder, synced
// with audio. captured_ns is the wall-clock timestamp (in nanoseconds) when the
// frame was captured for proper frame timing in the output video.
ASCIICHAT_API asciichat_error_t render_file_write_frame(render_file_ctx_t *ctx,
                                                        const char *ansi_frame,
                                                        uint64_t captured_ns);

/* Live sessions use capture timestamps; file conversion retains
 * constant-frame-rate timing. */
ASCIICHAT_API void render_file_set_live_timing(render_file_ctx_t *ctx);

// Set actual wall-clock duration for snapshot mode (passes through to encoder).
ASCIICHAT_API void
render_file_set_snapshot_actual_duration(render_file_ctx_t *ctx,
                                         double actual_duration_sec);

// Show terminal progress while accepted frames drain. Safe alongside frame
// writes.
ASCIICHAT_API void render_file_begin_drain(render_file_ctx_t *ctx,
                                           uint64_t total, bool total_known);

// Flush encoder and close file.  Always frees *ctx regardless of error.
ASCIICHAT_API asciichat_error_t render_file_destroy(render_file_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

/** @} */
