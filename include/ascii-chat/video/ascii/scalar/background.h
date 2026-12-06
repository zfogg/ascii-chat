/**
 * @weakgroup video
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup video
 * @brief Scalar background color rendering functions
 *
 * Scalar (non-SIMD) functions for rendering ASCII art with background colors.
 */

#include <ascii-chat/video/rgba/image.h>
#include <libplatform/terminal.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Convert image to colored ASCII art with background colors
 * @param p Image pointer
 * @param palette Character palette for luminance mapping
 * @return Allocated ASCII string with background color codes (caller must
 * free), or NULL on error
 */
char *image_print_color_background(const image_t *p, const char *palette);

#ifdef __cplusplus
}
#endif

/** @} */
