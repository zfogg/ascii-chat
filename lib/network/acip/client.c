#include <ascii-chat/otel.h>
#include <ascii-chat/network/acip/backpressure.h>
/**
 * @file network/acip/client.c
 * @brief ACIP client-side protocol implementation
 * @ingroup acip
 *
 * Client-side packet sending and receiving for ascii-chat protocol.
 * Handles client→server communication (image frames, join/leave, streaming control).
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

#include <ascii-chat/network/acip/client.h>
#include <ascii-chat/network/acip/send.h>
#include <ascii-chat/network/acip/handlers.h>
#include <ascii-chat/network/packet/packet.h>
#include <ascii-chat/buffer.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/common.h>
#include <recast/defer.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/overflow.h>
#include <ascii-chat/crypto/crypto.h>
#include <ascii-chat/video/h265/encoder.h>
#include <string.h>

// =============================================================================
// Client Receive (from server)
// =============================================================================

asciichat_error_t acip_client_receive_packet(acip_transport_t *transport, packet_envelope_t *out) {
  if (!transport || !out) {
    log_error("[ACIP_RECV] ❌ INVALID_PARAMS: transport=%p, output=%p", (void *)transport, (void *)out);
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or packet output");
  }

  *out = (packet_envelope_t){0};
  if (!acip_transport_is_connected(transport) && !acip_transport_has_pending_data(transport))
    return SET_ERRNO(ERROR_NETWORK, "Transport not connected");
  asciichat_error_t result = packet_receive_via_transport(transport, &out->type, &out->data, &out->len, &out->allocated_buffer);
  if (result == ASCIICHAT_OK && out->allocated_buffer)
    out->allocated_size = buffer_capacity(out->allocated_buffer);
  return result;
}

asciichat_error_t acip_client_receive_and_dispatch(acip_transport_t *transport, const acip_client_callbacks_t *callbacks) {
  ASCII_OTEL_SCOPE(ACIP_CLIENT_RECEIVE_AND_DISPATCH);
  if (!callbacks)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing client packet callbacks");
  packet_envelope_t envelope = {0};
  asciichat_error_t result = acip_client_receive_packet(transport, &envelope);
  if (result == ASCIICHAT_OK)
    result = acip_client_dispatch_packet(transport, envelope.type, envelope.data, envelope.len, callbacks);
  packet_envelope_release(&envelope);
  return result;
}

asciichat_error_t acip_client_dispatch_packet(acip_transport_t *transport, packet_type_t type, const void *payload, size_t length, const acip_client_callbacks_t *callbacks) {
  if (!transport || !callbacks || (!payload && length))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid client packet dispatch input");
  return acip_handle_client_packet(transport, type, payload, length, callbacks);
}

void acip_client_session_init(acip_client_session_t *session, acip_transport_t *transport, const acip_client_callbacks_t *callbacks) {
  if (!session)
    return;
  *session = (acip_client_session_t){.transport = transport};
  if (callbacks)
    session->callbacks = *callbacks;
}

asciichat_error_t acip_client_session_receive(acip_client_session_t *session) {
  if (!session)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing ACIP client session");
  return acip_client_receive_and_dispatch(session->transport, &session->callbacks);
}

asciichat_error_t acip_client_session_dispatch(acip_client_session_t *session, packet_type_t type, const void *payload, size_t length) {
  if (!session)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing ACIP client session");
  return acip_client_dispatch_packet(session->transport, type, payload, length, &session->callbacks);
}

asciichat_error_t acip_client_session_process_wire(acip_client_session_t *session, const void *wire, size_t length) {
  if (!session || !wire)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid ACIP client wire packet");
  packet_envelope_t envelope = {0};
  asciichat_error_t result = packet_parse_envelope(wire, length, session->transport ? session->transport->crypto_ctx : NULL, &envelope);
  if (result == ASCIICHAT_OK && !envelope.consumed)
    result = acip_client_session_dispatch(session, envelope.type, envelope.data, envelope.len);
  packet_envelope_release(&envelope);
  return result;
}

// =============================================================================
// Client Send (to server)
// =============================================================================

asciichat_error_t acip_send_image_frame(acip_transport_t *transport, const void *pixel_data, uint32_t width, uint32_t height, uint32_t pixel_format) {
  ASCII_OTEL_SCOPE(ACIP_SEND_IMAGE_FRAME);
  log_dev("★ ACIP_SEND_IMAGE_FRAME: Called with %ux%u, transport=%p, pixel_data=%p", width, height, (void *)transport, pixel_data);

  if (!transport || !pixel_data) {
    log_dev("★ ACIP_SEND_IMAGE_FRAME: Invalid params");
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or pixel_data");
  }

  // Calculate pixel data size (3 bytes per pixel for RGB24)
  size_t pixel_size = (size_t)width * height * 3;
  log_dev("★ ACIP_SEND_IMAGE_FRAME: pixel_size=%zu", pixel_size);

  // Create image frame packet header
  image_frame_packet_t header;
  header.width = HOST_TO_NET_U32(width);
  header.height = HOST_TO_NET_U32(height);
  header.pixel_format = HOST_TO_NET_U32(pixel_format);
  header.compressed_size = 0;
  header.checksum = 0;
  header.timestamp = 0;

  socket_buffer_t slices[] = {{&header, sizeof(header)}, {pixel_data, pixel_size}};
  return packet_send_via_transportv(transport, PACKET_TYPE_IMAGE_FRAME, slices, 2, 0);
}

/**
 * @brief Send H.265-encoded video frame to server
 *
 * Encodes frame using H.265 codec and sends as PACKET_TYPE_IMAGE_FRAME_H265.
 * Packet format: [flags:u8][width:u16][height:u16][h265_encoded_data...]
 *
 * @param transport ACIP transport
 * @param encoder H.265 encoder instance
 * @param pixel_data RGB pixel data from capture
 * @param width Frame width in pixels
 * @param height Frame height in pixels
 * @return Error code
 */
asciichat_error_t acip_send_image_frame_h265(acip_transport_t *transport, h265_encoder_t *encoder, const void *pixel_data, uint32_t width, uint32_t height) {
  ASCII_OTEL_SCOPE(ACIP_SEND_IMAGE_FRAME_H265);
  buffer_workspace_t workspace = {0};
  defer(buffer_workspace_destroy(&workspace));
  bool encoding_failed;
  return acip_send_image_frame_encoded(transport, encoder, VIDEO_CODEC_H265, pixel_data, width, height, &workspace, &encoding_failed);
}

asciichat_error_t acip_send_image_frame_encoded(acip_transport_t *transport, h265_encoder_t *encoder, video_codec_t codec, const void *pixels, uint32_t width, uint32_t height,
                                                buffer_workspace_t *workspace, bool *encoding_failed) {
  if (!encoding_failed)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing encoding status");
  *encoding_failed = false;
  if (!transport || !encoder || !pixels || !workspace || !width || !height || width > UINT16_MAX || height > UINT16_MAX || (codec != VIDEO_CODEC_H264 && codec != VIDEO_CODEC_H265))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid compressed video send");
  size_t capacity;
  if (checked_size_mul((size_t)width * height, 3, &capacity) != ASCIICHAT_OK || checked_size_add(capacity, 5 + 65536, &capacity) != ASCIICHAT_OK)
    return SET_ERRNO(ERROR_NETWORK_SIZE, "Compressed video workspace exceeds limits");
  asciichat_error_t result = buffer_workspace_reserve(workspace, NULL, capacity);
  if (result != ASCIICHAT_OK)
    return result;
  const packet_type_t type = codec == VIDEO_CODEC_H264 ? PACKET_TYPE_IMAGE_FRAME_H264 : PACKET_TYPE_IMAGE_FRAME_H265;
#ifndef __EMSCRIPTEN__
  if (acip_outbound_needs_keyframe(transport, type, 0))
    h265_encoder_request_keyframe(encoder);
#endif
  size_t size = capacity;
  result = h265_encode(encoder, (uint16_t)width, (uint16_t)height, pixels, workspace->data, &size);
  *encoding_failed = result != ASCIICHAT_OK;
  if (result != ASCIICHAT_OK || !size)
    return result;
  return packet_send_via_transport(transport, type, workspace->data, size, 0);
}

asciichat_error_t acip_send_stream_start(acip_transport_t *transport, uint8_t stream_types) {
  ASCII_OTEL_SCOPE(ACIP_SEND_STREAM_START);
  if (!transport) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport");
  }

  // Server expects uint32_t (4 bytes), not uint8_t
  uint32_t stream_types_net = HOST_TO_NET_U32((uint32_t)stream_types);
  return packet_send_via_transport(transport, PACKET_TYPE_STREAM_START, &stream_types_net, sizeof(stream_types_net), 0);
}

asciichat_error_t acip_send_stream_stop(acip_transport_t *transport, uint8_t stream_types) {
  ASCII_OTEL_SCOPE(ACIP_SEND_STREAM_STOP);
  if (!transport) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport");
  }

  // Server expects uint32_t (4 bytes), not uint8_t
  uint32_t stream_types_net = HOST_TO_NET_U32((uint32_t)stream_types);
  return packet_send_via_transport(transport, PACKET_TYPE_STREAM_STOP, &stream_types_net, sizeof(stream_types_net), 0);
}

asciichat_error_t acip_send_capabilities(acip_transport_t *transport, const void *cap_data, size_t cap_len) {
  if (!transport || !cap_data) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or cap_data");
  }

  return packet_send_via_transport(transport, PACKET_TYPE_CLIENT_CAPABILITIES, cap_data, cap_len, 0);
}

asciichat_error_t acip_send_protocol_version(acip_transport_t *transport, const protocol_version_packet_t *version) {
  if (!transport || !version) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or version");
  }

  return packet_send_via_transport(transport, PACKET_TYPE_PROTOCOL_VERSION, version, sizeof(*version), 0);
}
