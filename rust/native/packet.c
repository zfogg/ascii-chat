/* Private Rust ABI for the shared wire codec. */
#include <ascii-chat/network/browser/client.h>
#include <ascii-chat/network/packet/packet.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/version.h>
#include <sodium.h>

ASCIICHAT_API void asciichat_rust_v1_protocol_version(uint16_t out[3]) {
  out[0] = PROTOCOL_VERSION_MAJOR;
  out[1] = PROTOCOL_VERSION_MINOR;
  out[2] = PROTOCOL_VERSION_PATCH;
}

ASCIICHAT_API const char *asciichat_rust_v1_error_description(int code) {
  return asciichat_error_string((asciichat_error_t)code);
}

typedef void (*rust_diagnostic_fn)(int, const char *, const char *, int,
                                   const char *, void *);

ASCIICHAT_API void asciichat_rust_v1_errors(rust_diagnostic_fn visit, void *data) {
  asciichat_errno_scope_t checkpoint = errno_checkpoint();
  asciichat_error_context_t frames[ASCIICHAT_ERRNO_MAX_DEPTH];
  asciichat_errno_snapshot_t stack =
      errno_snapshot(checkpoint.thread_id, frames, ASCIICHAT_ERRNO_MAX_DEPTH);
  for (size_t i = 0; i < stack.copied; ++i)
    visit(frames[i].code, frames[i].context_message, frames[i].file,
          frames[i].line, frames[i].function, data);
}

ASCIICHAT_API void asciichat_rust_v1_wipe(void *bytes, size_t length) {
  sodium_memzero(bytes, length);
}

typedef struct {
  uint16_t type;
  uint32_t client_id, checksum;
  size_t length;
  bool encrypted, handshake, consumed;
} rust_client_packet_t;

ASCIICHAT_API int asciichat_rust_v1_client_receive(browser_transport_t *transport,
                                     bool discovery, const uint8_t *wire,
                                     size_t wire_length, uint8_t *payload,
                                     size_t capacity,
                                     rust_client_packet_t *out) {
  browser_client_packet_result_t result;
  asciichat_error_t code = browser_client_receive_packet(
      transport, discovery, wire, wire_length, payload, capacity, &result);
  if (code != ASCIICHAT_OK)
    return code;
  *out = (rust_client_packet_t){
      .type = NET_TO_HOST_U16(result.header.type),
      .client_id = NET_TO_HOST_U32(result.header.client_id),
      .checksum = NET_TO_HOST_U32(result.header.crc32),
      .length = result.payload_length,
      .encrypted = result.encrypted,
      .handshake = result.handshake,
      .consumed = result.consumed,
  };
  return ASCIICHAT_OK;
}

ASCIICHAT_API size_t asciichat_rust_v1_packet_capacity(size_t payload_length) {
  return payload_length <= MAX_PACKET_SIZE &&
                 payload_length <= SIZE_MAX - sizeof(packet_header_t)
             ? payload_length + sizeof(packet_header_t)
             : 0;
}

ASCIICHAT_API int asciichat_rust_v1_packet_encode(uint16_t type, uint32_t client_id,
                                    const void *payload, size_t length,
                                    void *output, size_t capacity,
                                    size_t *written) {
  return packet_encode((packet_type_t)type, payload, length, client_id, output,
                       capacity, written);
}

ASCIICHAT_API int asciichat_rust_v1_packet_parse(const void *wire, size_t wire_length,
                                   uint16_t *type, uint32_t *client_id,
                                   uint32_t *crc, size_t *payload_length) {
  packet_header_t header;
  asciichat_error_t code = packet_validate(wire, wire_length, 0, &header);
  if (code != ASCIICHAT_OK)
    return code;
  *type = NET_TO_HOST_U16(header.type);
  *client_id = NET_TO_HOST_U32(header.client_id);
  *crc = NET_TO_HOST_U32(header.crc32);
  *payload_length = NET_TO_HOST_U32(header.length);
  return ASCIICHAT_OK;
}
