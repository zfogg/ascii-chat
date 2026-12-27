/**
 * @weakgroup video
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup video
 * @brief HEVC/H.265 encoder for ASCII art frames using libx265
 *
 * Encodes terminal ASCII grid data using x265 for efficient compression.
 * Handles variable-sized frames by storing dimensions in the encoded packet.
 *
 * FRAME SIZE CHANGES:
 * When terminal resize occurs (width/height change), the encoder must be
 * reconfigured. This is handled transparently - the encoder detects size
 * changes and reinitializes as needed.
 *
 * PACKET FORMAT:
 *   [flags: u8][width: u16][height: u16][encoded_data: x265]
 *   - flags: Encoding flags (keyframe, etc.)
 *   - width: Frame width in characters
 *   - height: Frame height in characters
 *   - encoded_data: x265-encoded frame data
 */

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/media/codecs.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct h265_encoder h265_encoder_t;

/**
 * Encoder flags
 */
#define H265_ENCODER_FLAG_KEYFRAME 0x01U
#define H265_ENCODER_FLAG_SIZE_CHANGE 0x02U

/**
 * Create a new x265 encoder for ASCII frames
 *
 * @param initial_width Initial frame width (characters)
 * @param initial_height Initial frame height (characters)
 * @return Encoder handle, or NULL on error
 */
ASCIICHAT_API h265_encoder_t *h265_encoder_create(uint16_t initial_width,
                                                  uint16_t initial_height);

/** Create an HEVC or H.264 RGB24 upload encoder with the shared frame envelope.
 * The legacy h265 encode/destroy functions also operate on H.264 instances.
 */
ASCIICHAT_API h265_encoder_t *video_encoder_create(video_codec_t codec,
                                                   uint16_t initial_width,
                                                   uint16_t initial_height);

/** Return whether a usable software encoder is registered for @p codec.
 *
 * This probe is side-effect free: it does not allocate, open a codec context,
 * or set errno. Automatic capture uses it to avoid probing unavailable codecs
 * and reporting expected fallback failures to the user.
 */
ASCIICHAT_API bool video_encoder_is_available(video_codec_t codec);

/**
 * Destroy an x265 encoder
 *
 * @param encoder Encoder to destroy (may be NULL)
 */
ASCIICHAT_API void h265_encoder_destroy(h265_encoder_t *encoder);

/**
 * Encode an RGB24 upload frame
 *
 * The encoder automatically detects size changes and reinitializes when needed.
 * The output packet includes frame dimensions so decoder can reconfigure.
 *
 * @param encoder Encoder handle
 * @param width Current frame width in pixels
 * @param height Current frame height in pixels
 * @param ascii_data RGB24 pixel data (width × height × 3 bytes)
 * @param output_buf Buffer for encoded output
 * @param output_size Input: buffer size, Output: actual encoded size
 * @return Error code (ASCIICHAT_OK on success)
 *
 * OUTPUT PACKET FORMAT:
 *   [flags: u8][width: u16][height: u16][x265_data...]
 */
ASCIICHAT_API asciichat_error_t h265_encode(h265_encoder_t *encoder,
                                            uint16_t width, uint16_t height,
                                            const uint8_t *ascii_data,
                                            uint8_t *output_buf,
                                            size_t *output_size);

/**
 * Request a keyframe on the next encode
 *
 * Forces the encoder to produce an I-frame (keyframe) on the next call to
 * h265_encoder_encode(). Useful for error recovery or stream synchronization.
 *
 * @param encoder Encoder handle
 */
ASCIICHAT_API void h265_encoder_request_keyframe(h265_encoder_t *encoder);

/**
 * Flush remaining buffered frames from encoder
 *
 * Sends a NULL frame to the encoder to flush all buffered frames.
 * This should be called before destroying the encoder or when you need
 * to ensure all encoded data is retrieved.
 *
 * @param encoder Encoder handle
 * @param output_buf Buffer for encoded output
 * @param output_size Input: buffer size, Output: actual encoded size
 * @return Error code (ASCIICHAT_OK on success, ASCIICHAT_OK with size=0 when no
 * more data)
 *
 * USAGE:
 *   // After final h265_encode() call, flush remaining frames
 *   while (size > 0) {
 *     size = max_size;
 *     h265_encoder_flush(encoder, buf, &size);
 *     if (size > 0) {
 *       // Send the flushed frame...
 *     }
 *   }
 */
asciichat_error_t h265_encoder_flush(h265_encoder_t *encoder,
                                     uint8_t *output_buf, size_t *output_size);

/**
 * Get encoder statistics
 *
 * @param encoder Encoder handle
 * @param total_frames Output: total frames encoded
 * @param keyframes Output: total keyframes encoded
 * @param avg_bitrate Output: average bitrate in bits per second
 */
ASCIICHAT_API void h265_encoder_get_stats(h265_encoder_t *encoder,
                                          uint64_t *total_frames,
                                          uint64_t *keyframes,
                                          uint32_t *avg_bitrate);

#ifdef __cplusplus
}
#endif

/** @} */
