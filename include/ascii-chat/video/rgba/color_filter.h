/**
 * @file video/color_filter.h
 * @brief Monochromatic color filter implementation for video frames
 * @ingroup video
 * @addtogroup video
 * @{
 *
 * This module provides color filtering capabilities to apply monochromatic
 * color tints to grayscale video feeds. The server processes color filters;
 * clients see each user in their chosen filter color.
 *
 * FEATURES:
 * =========
 * - 11 built-in color filters (matrix green, cyan, magenta, etc.)
 * - ITU-R BT.601 grayscale conversion formula
 * - Two colorization modes: "color on white" and "white on color"
 * - Per-pixel colorization for maximum quality
 * - Protocol integration via CLIENT_CAPABILITIES packet
 *
 * COLOR FILTERS:
 * ==============
 * 0.  none (no filtering)
 * 1.  black (dark content on white background)
 * 2.  white (white content on black background)
 * 3.  green (#00FF41)
 * 4.  magenta (#FF00FF)
 * 5.  fuchsia (#FF00AA)
 * 6.  orange (#FF8800)
 * 7.  teal (#00DDDD)
 * 8.  cyan (#00FFFF)
 * 9.  pastel-pink (#FFB6C1)
 * 10. error-red (#FF3333)
 * 11. yellow (#FFEB99)
 *
 * ARCHITECTURE:
 * ==============
 * - color_filter_registry[]: Metadata for all 11 filters (name, CLI name, RGB
 * values, mode)
 * - rgb_to_grayscale(): ITU-R BT.601 conversion (efficient fixed-point math)
 * - colorize_grayscale_pixel(): Single pixel colorization (inline for
 * performance)
 * - apply_color_filter(): Image-wide colorization (in-place operation)
 *
 * USAGE:
 * ======
 * @code{.c}
 * // Convert image to grayscale and apply filter
 * if (filter != COLOR_FILTER_NONE) {
 *     apply_color_filter(image, width, height, filter);
 * }
 * @endcode
 *
 * PROTOCOL INTEGRATION:
 * =====================
 * The color_filter field is included in the CLIENT_CAPABILITIES packet:
 * - Client sends chosen filter to server during connection
 * - Server applies filter to client's video before ASCII conversion
 * - All clients see the filtered output
 *
 * @note All filter colors are applied using ITU-R BT.601 grayscale conversion
 * @note Filters automatically set --color-mode mono (monochromatic display)
 * @note "--color-filter foo --color-mode 256" is an error
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date February 2026
 */

#pragma once

#include <libplatform/terminal.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief For color filter def, this is the live record that ties `name`,
 * `cli_name`, `r`, `g` together. The owning code creates it, updates it while
 * work is active, and releases its handles and pointed-to storage before
 * freeing the record.
 * @brief Color filter metadata structure
 *
 * Contains all information about a color filter including its name,
 * CLI identifier, RGB color values, and rendering mode.
 *
 * @ingroup video
 */
typedef struct {
  const char *name;      ///< Human-readable filter name (e.g., "matrix-green")
  const char *cli_name;  ///< CLI argument name (e.g., "matrix-green")
  uint8_t r, g, b;       ///< RGB color values for this filter
  bool foreground_on_bg; ///< true=color on white, false=white on color
} color_filter_def_t;

/**
 * @brief Get color filter metadata by enum value
 * @param filter Filter enum value (color_filter_t)
 * @return Pointer to filter metadata, or NULL if invalid filter
 *
 * Returns the metadata definition for a color filter including its name,
 * RGB values, and rendering mode.
 *
 * @note The returned pointer is statically allocated and valid for program
 * lifetime
 * @note Returns NULL for COLOR_FILTER_NONE
 *
 * @ingroup video
 */
const color_filter_def_t *color_filter_get_metadata(color_filter_t filter);

/**
 * @brief Convert color filter CLI name to enum value
 * @param cli_name CLI argument name (e.g., "matrix-green")
 * @return Filter enum value, or COLOR_FILTER_NONE if not found
 *
 * Converts a CLI argument name (like "matrix-green") to the corresponding
 * color_filter_t enum value.
 *
 * @note CLI names are case-insensitive
 * @note Returns COLOR_FILTER_NONE for unknown filter names
 *
 * @ingroup video
 */
color_filter_t color_filter_from_cli_name(const char *cli_name);

/**
 * @brief Calculate rainbow color from time (3.5s cycle)
 * @param time Current time in seconds
 * @param r Output red component (0-255)
 * @param g Output green component (0-255)
 * @param b Output blue component (0-255)
 *
 * Centralized rainbow color calculation used by both --matrix and
 * --color-filter rainbow. Cycles through full RGB spectrum over 3.5 seconds.
 *
 * @ingroup video
 */
void color_filter_calculate_rainbow(float time, uint8_t *r, uint8_t *g,
                                    uint8_t *b);

/**
 * @brief Replace all RGB ANSI codes with rainbow color
 * @param ansi_string Input string with ANSI escape sequences
 * @param time_seconds Current time in seconds (for rainbow animation)
 * @return New string with rainbow colors, or NULL if no changes needed
 *
 * Replaces all RGB foreground color codes (\x1b[38;2;R;G;Bm) in the input
 * string with a single rainbow color calculated from the current time.
 * This preserves ASCII character selection while applying rainbow colors.
 *
 * The function:
 * 1. Calculates rainbow color from time using color_filter_calculate_rainbow()
 * 2. Builds replacement ANSI code string
 * 3. Scans input for \x1b[38;2; sequences
 * 4. Replaces each RGB code with rainbow code
 * 5. Returns new string (caller must SAFE_FREE)
 *
 * @note Returns NULL if no ANSI codes found (use original string)
 * @note Caller must free returned string with SAFE_FREE()
 * @note Input string is not modified
 * @note Usable in both terminal apps (lib/session) and WASM apps (src/web)
 *
 * @ingroup video
 */
char *rainbow_replace_ansi_colors(const char *ansi_string, float time_seconds);

/**
 * @brief Convert ITU-R BT.601 RGB to grayscale using fixed-point math
 * @param r Red channel (0-255)
 * @param g Green channel (0-255)
 * @param b Blue channel (0-255)
 * @return Grayscale value (0-255)
 *
 * Converts RGB color to grayscale using the ITU-R BT.601 formula:
 * gray = 0.299 * R + 0.587 * G + 0.114 * B
 *
 * This formula is efficient using fixed-point math:
 * gray = (77 * R + 150 * G + 29 * B) >> 8
 *
 * @ingroup video
 */
static inline uint8_t rgb_to_grayscale(uint8_t r, uint8_t g, uint8_t b) {
  return (uint8_t)((77U * r + 150U * g + 29U * b) >> 8);
}

/**
 * @brief Apply color filter to entire image in-place
 * @param pixels Image pixel buffer (modified in-place)
 * @param width Image width in pixels
 * @param height Image height in pixels
 * @param stride Bytes per row (typically width * 3 for RGB24)
 * @param filter Color filter to apply (COLOR_FILTER_NONE = no-op)
 * @param time Current time in seconds (used for COLOR_FILTER_RAINBOW animation)
 * @return 0 on success, -1 on error (invalid parameters)
 *
 * Applies the specified color filter to an RGB image. The operation:
 * 1. Converts each RGB pixel to grayscale (ITU-R BT.601)
 * 2. Scales grayscale by the filter's RGB color values
 * 3. Modifies pixels in-place
 *
 * For "color on white" mode (black-on-white only):
 *   Dark pixels get full color, light pixels become white
 *
 * For "white on color" mode (all other filters):
 *   Grayscale value scales the color intensity
 *
 * For COLOR_FILTER_RAINBOW:
 *   Uses time parameter to cycle through RGB spectrum (3.5s period)
 *
 * @note This function modifies the image in-place
 * @note If filter == COLOR_FILTER_NONE, this is a no-op
 * @note Expected stride is typically width * 3 for RGB24 format
 *
 * @ingroup video
 */
int apply_color_filter(uint8_t *pixels, uint32_t width, uint32_t height,
                       uint32_t stride, color_filter_t filter, float time);

/** @} */

#ifdef __cplusplus
}
#endif
