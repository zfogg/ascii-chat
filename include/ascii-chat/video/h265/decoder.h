/**
 * @weakgroup video
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup video
 * @brief HEVC/H.265 decoder for ASCII art frames using libde265
 *
 * Decodes x265-encoded ASCII art frames back into terminal grid data.
 * Automatically reconfigures when frame size changes.
 *
 * FRAME SIZE CHANGES:
 * The decoder reads width/height from each packet and reconfigures as needed.
 * No explicit API call required - handled transparently during decode.
 *
 * PACKET FORMAT:
 *   [flags: u8][width: u16][height: u16][encoded_data: x265]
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

typedef struct h265_decoder h265_decoder_t;

/**
 * Decoder flags (from packet)
 */
#define H265_DECODER_FLAG_KEYFRAME 0x01
#define H265_DECODER_FLAG_SIZE_CHANGE 0x02

/**
 * Create a new x265 decoder for ASCII frames
 *
 * @return Decoder handle, or NULL on error
 */
ASCIICHAT_API h265_decoder_t *h265_decoder_create(void);

/**
 * Destroy an x265 decoder
 *
 * @param decoder Decoder to destroy (may be NULL)
 */
ASCIICHAT_API void h265_decoder_destroy(h265_decoder_t *decoder);

/**
 * Decode an x265-encoded ASCII frame
 *
 * The decoder reads width/height from the packet and automatically
 * reconfigures when frame dimensions change.
 *
 * @param decoder Decoder handle
 * @param encoded_packet Encoded packet (flags+width+height+x265_data)
 * @param packet_size Size of encoded packet
 * @param output_width Output: decoded frame width
 * @param output_height Output: decoded frame height
 * @param output_buf Buffer for decoded ASCII data (should be at least
 * width×height)
 * @param output_size Input: buffer size, Output: actual decoded size
 * @return Error code (ASCIICHAT_OK on success)
 *
 * INPUT PACKET FORMAT:
 *   [flags: u8][width: u16][height: u16][x265_data...]
 *
 * Call this as:
 *   uint16_t width, height;
 *   uint8_t ascii_grid[256*64];
 *   size_t decoded_size = sizeof(ascii_grid);
 *   h265_decode(decoder, packet, packet_size, &width, &height,
 *               ascii_grid, &decoded_size);
 */
ASCIICHAT_API asciichat_error_t h265_decode(h265_decoder_t *decoder,
                              const uint8_t *encoded_packet, size_t packet_size,
                              uint16_t *output_width, uint16_t *output_height,
                              uint8_t *output_buf, size_t *output_size);

/**
 * Get decoder statistics
 *
 * @param decoder Decoder handle
 * @param total_frames Output: total frames decoded
 * @param keyframes Output: total keyframes decoded
 * @param last_width Output: width of last decoded frame
 * @param last_height Output: height of last decoded frame
 */
ASCIICHAT_API void h265_decoder_get_stats(h265_decoder_t *decoder, uint64_t *total_frames,
                            uint64_t *keyframes, uint16_t *last_width,
                            uint16_t *last_height);

/** Persistent Annex B decoder for call video. */
struct video_rgb_decoder;
/** Return false to skip conversion of a decoded picture. */
typedef bool (*video_rgb_admit_fn)(uint32_t width, uint32_t height,
                                   void *context);
/** Pixels are borrowed for the callback only. Copy any pixels needed
 * afterwards. */
typedef void (*video_rgb_frame_fn)(const uint8_t *pixels, size_t stride,
                                   uint32_t width, uint32_t height,
                                   void *context);

/** Codec bits for the call decoders available in this build, including raw
 * video. */
ASCIICHAT_API uint32_t video_rgb_decoder_capabilities(void);
ASCIICHAT_API void video_rgb_decoder_destroy(struct video_rgb_decoder *decoder);

/** Decode an access unit and convert pictures accepted by the optional
 * admission callback. */
ASCIICHAT_API asciichat_error_t video_rgb_decode(struct video_rgb_decoder **decoder,
                                   video_codec_t codec, uint32_t width,
                                   uint32_t height, uint8_t flags,
                                   const void *data, size_t size,
                                   video_rgb_admit_fn admit,
                                   video_rgb_frame_fn output, void *context);

#ifdef __cplusplus
}
#endif

/** @} */
