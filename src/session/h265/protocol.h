/**
 * @weakgroup session
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup session
 * @brief H.265 codec transport protocol definitions
 */

#include <stddef.h>
#include <stdint.h>

/**
 * @brief For h265 packet header, this is the live record that ties `type`,
 * `client_id`, `frame_num`, `flags` together. The owning code creates it,
 * updates it while work is active, and releases its handles and pointed-to
 * storage before freeing the record. H.265 frame packet type identifier Maps to
 * PACKET_TYPE_IMAGE_FRAME_H265 (3002) from network/packet.h
 */
#define H265_PACKET_TYPE PACKET_TYPE_IMAGE_FRAME_H265

/**
 * H.265 packet header structure
 * Embedded in network packets for codec frames
 *
 * Layout:
 *   [type: u8][client_id: u32][frame_num: u32][flags: u8][reserved:
 * u8][payload...]
 */
typedef struct {
  uint8_t type;       // PACKET_TYPE_IMAGE_FRAME_H265
  uint32_t client_id; // Client identifier
  uint32_t frame_num; // Frame sequence number
  uint8_t flags;      // H265_FLAG_* flags
  uint8_t reserved;   // Reserved for future use
} h265_packet_header_t;

/**
 * H.265 frame flags
 */
#define H265_FLAG_KEYFRAME 0x01    // IDR frame (keyframe)
#define H265_FLAG_SIZE_CHANGE 0x02 // Frame dimensions changed

/** @} */
