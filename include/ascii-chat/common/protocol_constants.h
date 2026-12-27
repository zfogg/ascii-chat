/**
 * @file
 * @ingroup protocol_constants
 */

/**
 * @defgroup protocol_constants Protocol Constants
 * @ingroup acip
 * @brief Protocol version, feature flags, compression, and frame constants
 *
 * @brief Protocol version, features, compression, and frame flag constants
 * @{
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Feature Flags
 * ============================================================================
 */

/** @brief Run-length encoding support flag */
#define FEATURE_RLE_ENCODING 0x01U

/** @brief Delta frame encoding support flag */
#define FEATURE_DELTA_FRAMES 0x02U

/* ============================================================================
 * Compression Constants
 * ============================================================================
 */

/** @brief No compression algorithm */
#define COMPRESS_ALGO_NONE 0x00

/** @brief zlib deflate compression algorithm */
#define COMPRESS_ALGO_ZLIB 0x01

/** @brief LZ4 fast compression algorithm */
#define COMPRESS_ALGO_LZ4 0x02

/** @brief zstd algorithm */
#define COMPRESS_ALGO_ZSTD 0x03

/* ============================================================================
 * Frame Flags
 * ============================================================================
 */

/** @brief Frame includes ANSI color codes */
#define FRAME_FLAG_HAS_COLOR 0x01U

/** @brief Frame data is compressed */
#define FRAME_FLAG_IS_COMPRESSED 0x02U

/** @brief Frame data is RLE compressed */
#define FRAME_FLAG_RLE_COMPRESSED 0x04U

/** @brief Frame was stretched (aspect adjusted) */
#define FRAME_FLAG_IS_STRETCHED 0x08U

/** @brief Explicit versioned render contract precedes encoded ASCII text. */
#define FRAME_FLAG_RENDER_CONTRACT 0x10U
#define FRAME_FLAG_ORDERED_DIMENSIONS 0x20U

/* ============================================================================
 * Pixel Format Constants
 * ============================================================================
 */

/** @brief Packed RGB24 pixel format used by ACIP image-frame senders */
#define PIXEL_FORMAT_RGB 1

/** @brief Packed RGBA32 pixel format */
#define PIXEL_FORMAT_RGBA 2

/** @brief BGR pixel format */
#define PIXEL_FORMAT_BGR 3

/** @brief BGRA pixel format */
#define PIXEL_FORMAT_BGRA 4

/** @} */

#ifdef __cplusplus
}
#endif
