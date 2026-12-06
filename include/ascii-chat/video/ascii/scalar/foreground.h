/**
 * @weakgroup video
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup video
 * @brief Scalar foreground color ASCII rendering
 *
 * Scalar (non-SIMD) implementations for converting RGB images to
 * ASCII art with foreground colors using various color palettes
 * (greyscale, 256-color, 16-color).
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date March 2026
 */

#include <ascii-chat/video/rgba/image.h>
#include <libplatform/terminal.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Greyscale functions
char *image_print(const image_t *p, const char *palette);
char *image_print_color(const image_t *p, const char *palette);

// 256-color functions
char *image_print_256color(const image_t *p, const char *palette);

// 16-color functions
char *image_print_16color(const image_t *p, const char *palette);

// Truecolor foreground compatibility entry point; shares UTF-8 and RLE
// handling.
char *image_print_color_utf8(const image_t *p, const char *palette);

// 16-color dithered functions
char *image_print_16color_dithered(const image_t *p, const char *palette);
char *image_print_16color_dithered_with_background(const image_t *image,
                                                   bool use_background,
                                                   const char *palette);

/** @} */

#ifdef __cplusplus
}
#endif

/** @} */
