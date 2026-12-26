/**
 * @weakgroup video
 * @{
 */

/**
 * @file
 * @ingroup video
 */

#pragma once
/* Archived experiment. This entry point is not built into ascii-chat. */
#include <ascii-chat/video/ascii/render/render.h>
#include <libplatform/terminal.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Render one terminal cell per 2×4 samples in an already fitted image.
 * The caller owns the returned ANSI text and frees it with SAFE_FREE.
 */
char *ascii_braille_render(const image_t *image, ascii_color_t color,
                           terminal_render_mode_t mode, bool light,
                           const simd_cells_t *ops);

#ifdef __cplusplus
}
#endif

/** @} */
