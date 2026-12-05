#pragma once

/**
 * @file video/ascii/ssse3.h
 * @brief SSSE3-optimized ASCII rendering functions
 * @ingroup video
 * @addtogroup video
 * @{
 *
 * This header provides SSSE3 (Supplemental Streaming SIMD Extensions 3)
 * optimized functions for converting images to ASCII art on x86-64 CPUs.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date August 2025
 */

#include <ascii-chat/video/rgba/image.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if SIMD_SUPPORT_SSSE3

/**
 * @brief Render image as monochrome ASCII using SSSE3
 * @param image Source image
 * @param ascii_chars Character palette
 * @return Allocated ASCII string (caller must free), or NULL on error
 *
 * Matches scalar image_print() interface for compatibility.
 *
 * @ingroup video
 */
char *render_ascii_mono_ssse3(const image_t *image, const char *ascii_chars);

/**
 * @brief Render image as ASCII with color using SSSE3
 * @param image Source image
 * @param use_background Use background colors
 * @param use_256color Use 256-color mode (vs truecolor)
 * @param ascii_chars Character palette
 * @return Allocated ASCII string with ANSI codes (caller must free), or NULL on
 * error
 *
 * @ingroup video
 */
char *render_ascii_color_ssse3(const image_t *image, bool use_background,
                               bool use_256color, const char *ascii_chars);

/**
 * @brief Destroy SSSE3 caches
 *
 * @ingroup video
 */
void ssse3_caches_destroy(void);

#endif /* SIMD_SUPPORT_SSSE3 */

/** @} */

#if SIMD_SUPPORT_SSSE3
char *rgb_to_truecolor_halfblocks_ssse3(const uint8_t *rgb, int width,
                                        int height, int stride);
#endif

#if SIMD_SUPPORT_SSSE3
char *rgb_to_256color_halfblocks_ssse3(const uint8_t *rgb, int width,
                                       int height, int stride,
                                       const char *palette);
#endif

#if SIMD_SUPPORT_SSSE3
char *rgb_to_16color_halfblocks_ssse3(const uint8_t *rgb, int width, int height,
                                      int stride, const char *palette);
#endif

#if SIMD_SUPPORT_SSSE3
char *rgb_to_halfblocks_ssse3(const uint8_t *rgb, int width, int height,
                              int stride, const char *palette);
#endif

#ifdef __cplusplus
}
#endif
