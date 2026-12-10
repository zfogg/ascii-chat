/**
 * @file
 * @ingroup packet_parsing
 */

/**
 * @weakgroup packet_parsing
 * @{
 */

#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/network/packet/decoder.h>
#include <ascii-chat/util/endian.h>
#include <string.h>

void packet_decoder_reset(packet_decoder_t *decoder) {
  if (decoder) {
    buffer_release(decoder->packet);
    memset(decoder, 0, sizeof(*decoder));
  }
}

bool packet_decoder_pending(const packet_decoder_t *decoder) {
  return decoder && decoder->header_used != 0;
}

asciichat_error_t packet_decoder_feed(packet_decoder_t *decoder,
                                      const void *data, size_t length,
                                      packet_decoder_fn emit, void *arg) {
  if (!decoder || (!data && length) || !emit || decoder->failed)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid packet decoder input");
  const uint8_t *input = data;
  while (length) {
    if (decoder->header_used < sizeof(packet_header_t)) {
      size_t take = MIN(length, sizeof(packet_header_t) - decoder->header_used);
      memcpy(decoder->header + decoder->header_used, input, take);
      decoder->header_used += take;
      input += take;
      length -= take;
      if (decoder->header_used != sizeof(packet_header_t))
        break;
      packet_header_t header;
      memcpy(&header, decoder->header, sizeof(header));
      size_t payload = NET_TO_HOST_U32(header.length);
      size_t type_limit =
          packet_type_max_payload((packet_type_t)NET_TO_HOST_U16(header.type));
      size_t limit = decoder->max_payload
                         ? MIN(decoder->max_payload, type_limit)
                         : type_limit;
      if (NET_TO_HOST_U64(header.magic) != PACKET_MAGIC || payload > limit) {
        decoder->failed = true;
        return SET_ERRNO(ERROR_NETWORK_PROTOCOL,
                         "Invalid incremental packet header");
      }
      decoder->size = sizeof(header) + payload;
      buffer_workspace_t workspace = {.data = decoder->packet};
      if (buffer_workspace_reserve(&workspace, NULL, decoder->size) !=
          ASCIICHAT_OK) {
        decoder->failed = true;
        return SET_ERRNO(ERROR_MEMORY,
                         "Incremental packet exceeds buffer budget");
      }
      decoder->packet = workspace.data;
      memcpy(decoder->packet, &header, sizeof(header));
      decoder->used = sizeof(header);
    }
    size_t take = MIN(length, decoder->size - decoder->used);
    if (take)
      memcpy(decoder->packet + decoder->used, input, take);
    decoder->used += take;
    input += take;
    length -= take;
    if (decoder->used != decoder->size)
      break;
    asciichat_error_t result = packet_validate(decoder->packet, decoder->size,
                                               decoder->max_payload, NULL);
    if (result == ASCIICHAT_OK)
      result = emit(decoder->packet, decoder->size, arg);
    // The callback borrows this storage; retain it for the next framed packet.
    decoder->header_used = decoder->used = decoder->size = 0;
    if (result != ASCIICHAT_OK) {
      decoder->failed = true;
      return result;
    }
  }
  return ASCIICHAT_OK;
}

/** @} */
