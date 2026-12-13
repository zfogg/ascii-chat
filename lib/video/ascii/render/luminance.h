/**
 * @weakgroup video
 * @{
 */

/**
 * @file
 * @ingroup video
 */

#pragma once
#include <ascii-chat/video/ascii/render/render.h>
char *ascii_luminance_halfblocks(const uint8_t *rgb, int width, int height,
                                 int stride, ascii_color_t color,
                                 const simd_cells_t *ops);

/** @} */
