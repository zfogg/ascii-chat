#pragma once

/**
 * @file video/ascii/neon.h
 * @brief NEON-optimized ASCII rendering functions
 * @ingroup video
 * @addtogroup video
 * @{
 *
 * This header provides NEON (Advanced SIMD) optimized functions for
 * converting images to ASCII art on ARM processors.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date August 2025
 */

#include <ascii-chat/video/rgba/image.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if SIMD_SUPPORT_NEON
#include <arm_neon.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Quantize RGB to 256-color palette with dithering (NEON)
 * @param r Red components (16 pixels)
 * @param g Green components (16 pixels)
 * @param b Blue components (16 pixels)
 * @param pixel_offset Pixel offset for dithering
 * @return 256-color palette indices (16 pixels)
 *
 * @ingroup video
 */
uint8x16_t palette256_index_dithered_neon(uint8x16_t r, uint8x16_t g,
                                          uint8x16_t b, int pixel_offset);

/**
 * @brief Render image as monochrome ASCII using NEON
 * @param image Source image
 * @param ascii_chars Character palette
 * @return Allocated ASCII string (caller must free), or NULL on error
 *
 * Matches scalar image_print() interface for compatibility.
 *
 * @ingroup video
 */
char *render_ascii_mono_neon(const image_t *image, const char *ascii_chars);

/**
 * @brief Render image as ASCII with color using NEON
 * @param image Source image
 * @param use_background Use background colors
 * @param use_256color Use 256-color mode (vs truecolor)
 * @param ascii_chars Character palette
 * @return Allocated ASCII string with ANSI codes (caller must free), or NULL on
 * error
 *
 * @ingroup video
 */
char *render_ascii_color_neon(const image_t *image, bool use_background,
                              bool use_256color, const char *ascii_chars);

/**
 * @brief Convert RGB to truecolor half-blocks using NEON
 * @param rgb RGB pixel data
 * @param width Image width in pixels
 * @param height Image height in pixels
 * @param stride_bytes Row stride in bytes
 * @return Allocated ASCII string with half-block characters (caller must free),
 * or NULL on error
 *
 * Uses Unicode half-block characters (▀▄) for improved rendering.
 *
 * @ingroup video
 */
char *rgb_to_truecolor_halfblocks_neon(const uint8_t *rgb, int width,
                                       int height, int stride_bytes);

/**
 * @brief Flip image horizontally in-place using NEON acceleration
 * @param image Image to flip (modified in-place)
 *
 * Flips the image horizontally by reversing pixel order in each row.
 * Uses NEON for fast bulk byte swaps.
 *
 * @ingroup video
 */
void image_flip_horizontal_neon(image_t *image);

#endif

/** @} */

#if SIMD_SUPPORT_NEON
char *rgb_to_256color_halfblocks_neon(const uint8_t *rgb, int width, int height,
                                      int stride, const char *palette);
#endif

#if SIMD_SUPPORT_NEON
char *rgb_to_16color_halfblocks_neon(const uint8_t *rgb, int width, int height,
                                     int stride, const char *palette);
#endif

#if SIMD_SUPPORT_NEON
char *rgb_to_halfblocks_neon(const uint8_t *rgb, int width, int height,
                             int stride, const char *palette);
#endif

#ifdef __cplusplus
}
#endif
