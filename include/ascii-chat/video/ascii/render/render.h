/**
 * @weakgroup video
 * @{
 */

/**
 * @file
 * @ingroup video
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/video/ascii/output_buffer.h>
#include <ascii-chat/video/ascii/render/types.h>
#include <ascii-chat/video/ascii/simd/cells.h>
#include <ascii-chat/video/ascii/stabilize.h>
#include <ascii-chat/video/rgba/image.h>

typedef struct image image_t;

/** Shared terminal-cell contract for every ISA and scalar fallback.
 * Palettes use complete UTF-8 glyphs from cache64. Runs never cross rows.
 * Background mode sets a contrasting foreground. Colored rows finish with
 * SGR reset before newline; monochrome rows carry no SGR or erase sequences.
 * The returned buffer is owned by the caller and freed with SAFE_FREE.
 * ISA entry points select their vector stages; callers must check CPU support.
 */
typedef enum {
  ASCII_COLOR_NONE,
  ASCII_COLOR_16,
  ASCII_COLOR_256,
  ASCII_COLOR_TRUE
} ascii_color_t;

/** Rendering parameters; the caller retains ownership of palette and backend.
 */
typedef struct {
  ascii_renderer_t kind;
  ascii_color_t color;
  const char *palette;
  const simd_cells_t
      *backend; /**< Optional; NULL selects the current SIMD backend. */
  bool background;
  bool dither;
} ascii_render_options_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Render an image using the chosen renderer. The caller frees the returned
 * text. Luminance maps one input pixel to one terminal cell. Glyph matching
 * consumes an 8×8 pixel region per cell and requires both image dimensions to
 * be positive multiples of eight. Callers select and scale the input to their
 * desired cell dimensions before calling this function.
 */
ASCIICHAT_API char *ascii_render_image(const image_t *image,
                                       const ascii_render_options_t *options);
/**
 * Map each pixel to one terminal cell by luminance.
 * Pass NULL for the automatic SIMD backend. Release the returned text with
 * asciichat_free().
 */
ASCIICHAT_API char *ascii_luminance_render(const image_t *image,
                                           const char *palette,
                                           ascii_color_t color, bool background,
                                           bool dither,
                                           const simd_cells_t *ops);

/**
 * Match each 8x8 pixel region to a glyph. Both dimensions must be positive
 * multiples of eight. Pass NULL for the automatic SIMD backend and release the
 * returned text with asciichat_free().
 */
ASCIICHAT_API char *ascii_glyph_render(const image_t *image,
                                       ascii_color_t color,
                                       const simd_cells_t *ops,
                                       const char *palette, bool background);

/** Check whether a renderer accepts a nonempty palette. */
ASCIICHAT_API bool ascii_render_palette_supported(ascii_renderer_t kind,
                                                  const char *palette);

ASCIICHAT_API char *ascii_render(const image_t *image, const char *palette,
                                 ascii_color_t color, bool background,
                                 bool dither, const simd_cells_t *ops);

ASCIICHAT_API char *ascii_render_glyph_match(const image_t *image,
                                             ascii_color_t color,
                                             const simd_cells_t *ops,
                                             const char *palette);
ASCIICHAT_API char *ascii_render_glyph_match_mode(const image_t *image,
                                                  ascii_color_t color,
                                                  const simd_cells_t *ops,
                                                  const char *palette,
                                                  bool background);

/** Two source rows per terminal row; the supplied backend processes both rows.
 */
ASCIICHAT_API char *ascii_render_halfblocks(const uint8_t *rgb, int width,
                                            int height, int stride_bytes,
                                            ascii_color_t color,
                                            const simd_cells_t *ops);

/** Internal one-shot output target, consumed by the next frame initializer.
 * Returns the prior target so capability conversion can restore its scope.
 */
ASCIICHAT_API outbuf_t *ascii_render_set_output_target(outbuf_t *target);

#ifdef __cplusplus
}
#endif

/** @} */
