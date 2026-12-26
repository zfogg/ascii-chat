/**
 * @file
 * @ingroup acip
 * @brief ACIP protocol packet sending functions (transport-agnostic)
 *
 * Implementation of send functions that work with any transport.
 * Refactored from lib/network/av.c to use transport abstraction.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

/**
 * @weakgroup acip
 * @{
 */

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define ACIP_OPUS_INLINE_FRAME_CAPACITY 8

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/audio/audio.h>
#include <ascii-chat/audio/limits.h>
#include <ascii-chat/buffer.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/network/acip/backpressure.h>
#include <ascii-chat/network/acip/security.h>
#include <ascii-chat/network/acip/send.h>
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/network/errors.h>
#include <ascii-chat/network/packet/packet.h>
#include <ascii-chat/otel.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/overflow.h>
#include <ascii-chat/util/time.h>
#include <math.h>
#include <recast/defer.h>
#include <string.h>
#include <time.h>
// =============================================================================
// Packet Helper (wraps payload with header and sends via transport)
// =============================================================================

/**
 * @brief Send packet via transport with proper header (exported for generic
 * wrappers)
 *
 * Wraps payload in ACIP packet header and sends via transport.
 * Handles CRC32 calculation and network byte order conversion.
 *
 * @param transport Transport instance
 * @param type Packet type
 * @param payload Payload data (may be NULL if payload_len is 0)
 * @param payload_len Payload length
 * @param client_id Client ID to include in packet header
 * @return ASCIICHAT_OK on success, error code on failure
 */
static asciichat_error_t
backend_sendv_impl(acip_transport_t *transport, const socket_buffer_t *buffers,
                   size_t count, const acip_send_options_t *options) {
  if (!transport || !transport->methods || !buffers || !count ||
      count > SOCKET_IOV_MAX)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport vectors");
  size_t total = 0;
  for (size_t i = 0; i < count; ++i) {
    if ((buffers[i].len && !buffers[i].data) ||
        buffers[i].len > SOCKET_SEND_BUFFER_MAX - total)
      return SET_ERRNO(ERROR_NETWORK_SIZE, "Invalid transport vector size");
    total += buffers[i].len;
  }
  if (transport->methods->sendv_ex)
    return transport->methods->sendv_ex(transport, buffers, count, options);
  if (transport->methods->sendv)
    return transport->methods->sendv(transport, buffers, count);
  // Message transports retain their existing queue and encryption contracts.
  buffer_domain_t *domain = NULL;
  if (buffers[0].len >= sizeof(packet_header_t)) {
    packet_header_t header;
    memcpy(&header, buffers[0].data, sizeof(header));
    packet_type_t type = NET_TO_HOST_U16(header.type);
    if (packet_is_handshake_type(type) || type == PACKET_TYPE_ERROR_MESSAGE)
      domain = buffer_control_domain();
  }
  uint8_t *packet = buffer_alloc(domain, total);
  if (!packet)
    return SET_ERRNO(ERROR_MEMORY, "Cannot assemble transport packet");
  defer(buffer_release(packet));
  size_t offset = 0;
  for (size_t i = 0; i < count; ++i) {
    if (buffers[i].len)
      memcpy(packet + offset, buffers[i].data, buffers[i].len);
    offset += buffers[i].len;
  }
  if (!transport->methods->send) {
    return SET_ERRNO(ERROR_NOT_SUPPORTED, "Transport has no send method");
  }
  asciichat_error_t result = transport->methods->send(transport, packet, total);
  return result;
}

static asciichat_error_t
transport_sendv_impl(acip_transport_t *transport,
                     const socket_buffer_t *buffers, size_t count,
                     const acip_send_options_t *options) {
  if (transport && transport->crypto_ctx &&
      transport->crypto_ctx->handshake_complete &&
      transport->crypto_ctx->encrypt_data &&
      !atomic_load_bool(&transport->packet_security_active)) {
    asciichat_error_t result = acip_security_activate(transport);
    if (result != ASCIICHAT_OK)
      return result;
  }
  asciichat_error_t result = acip_security_flush(transport);
  return result == ASCIICHAT_OK
             ? backend_sendv_impl(transport, buffers, count, options)
             : result;
}

asciichat_error_t
acip_transport_get_capabilities(acip_transport_t *transport,
                                acip_transport_capabilities_t *out) {
  if (!out)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing transport capabilities output");
  *out = (acip_transport_capabilities_t){0};
  if (!transport || !transport->methods)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid transport capabilities query");
  return transport->methods->get_capabilities
             ? transport->methods->get_capabilities(transport, out)
             : ASCIICHAT_OK;
}

asciichat_error_t acip_transport_sendv_ex(acip_transport_t *transport,
                                          const socket_buffer_t *buffers,
                                          size_t count,
                                          const acip_send_options_t *options) {
  if (!transport || !transport->methods || !buffers || !count ||
      count > SOCKET_IOV_MAX || !options ||
      (unsigned)options->traffic_class > ACIP_TRAFFIC_VISUAL ||
      (options->delivery != ACIP_DELIVERY_RELIABLE &&
       options->delivery != ACIP_DELIVERY_DATAGRAM))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport send options");
  if (options->delivery != ACIP_DELIVERY_RELIABLE || options->deadline_ns) {
    if (!transport->methods->sendv_ex ||
        !transport->methods->validate_send_options)
      return SET_ERRNO(
          ERROR_NOT_SUPPORTED,
          "Datagrams and deadlines are not supported by this transport");
    asciichat_error_t result =
        transport->methods->validate_send_options(transport, options);
    if (result != ASCIICHAT_OK)
      return result;
  }
#ifndef __EMSCRIPTEN__
  if (transport && transport->outbound) {
    acip_admission_t admission;
    asciichat_error_t result = acip_outbound_submitv_ex(
        transport, buffers, count, options, &admission);
    if (result != ASCIICHAT_OK)
      return result;
    if (admission != ACIP_ADMISSION_ACCEPTED)
      return SET_ERRNO(ERROR_BUFFER_FULL, "Outbound media not admitted (%d)",
                       admission);
    return ASCIICHAT_OK;
  }
#endif
  return transport_sendv_impl(transport, buffers, count, options);
}

asciichat_error_t acip_transport_sendv(acip_transport_t *transport,
                                       const socket_buffer_t *buffers,
                                       size_t count) {
  acip_send_options_t options = {.traffic_class = ACIP_TRAFFIC_CONTROL,
                                 .delivery = ACIP_DELIVERY_RELIABLE};
  if (buffers && count && buffers[0].data &&
      buffers[0].len >= sizeof(packet_header_t)) {
    packet_header_t header;
    memcpy(&header, buffers[0].data, sizeof(header));
    options.traffic_class =
        acip_packet_traffic_class(NET_TO_HOST_U16(header.type));
  }
  return acip_transport_sendv_ex(transport, buffers, count, &options);
}

asciichat_error_t acip_transport_send(acip_transport_t *transport,
                                      const void *data, size_t len) {
  socket_buffer_t buffer = {data, len};
  return acip_transport_sendv(transport, &buffer, 1);
}

asciichat_error_t packet_send_via_transportv(acip_transport_t *transport,
                                             packet_type_t type,
                                             const socket_buffer_t *payload,
                                             size_t count, uint32_t client_id) {
  ASCII_OTEL_SCOPE(PACKET_SEND_VIA_TRANSPORTV);
  if (!transport || !payload || !count || count >= SOCKET_IOV_MAX)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid packet vectors");
  packet_header_t header;
  asciichat_error_t result =
      packet_header_build(&header, type, payload, count, client_id);
  if (result != ASCIICHAT_OK)
    return result;
  size_t len = NET_TO_HOST_U32(header.length);
  socket_buffer_t slices[SOCKET_IOV_MAX] = {{&header, sizeof(header)}};
  memcpy(slices + 1, payload, count * sizeof(*payload));
  acip_send_options_t options = {.traffic_class =
                                     acip_packet_traffic_class(type),
                                 .delivery = ACIP_DELIVERY_RELIABLE};
  bool encoded = type == PACKET_TYPE_IMAGE_FRAME_H264 ||
                 type == PACKET_TYPE_IMAGE_FRAME_H265;
  bool prefer_datagram = (transport->prefer_audio_datagrams &&
                          options.traffic_class == ACIP_TRAFFIC_AUDIO) ||
                         (transport->prefer_visual_datagrams &&
                          options.traffic_class == ACIP_TRAFFIC_VISUAL &&
                          len <= 64 * 1024 && (!encoded || client_id == 0));
  if (prefer_datagram) {
    acip_transport_capabilities_t caps;
    asciichat_error_t result =
        acip_transport_get_capabilities(transport, &caps);
    if (result != ASCIICHAT_OK)
      return result;
    if (caps.datagrams) {
      options.delivery = ACIP_DELIVERY_DATAGRAM;
      options.deadline_ns = time_get_ns() + 100 * NS_PER_MS_INT;
    }
  }
  result = acip_transport_sendv_ex(transport, slices, count + 1, &options);
  stats_runtime_packet(transport->stats_peer, type, len, true,
                       result == ASCIICHAT_OK);
#ifndef __EMSCRIPTEN__
  ASCII_OTEL_PACKET(type, len, "send", acip_transport_get_type(transport));
#endif
  return result;
}

asciichat_error_t packet_send_via_transport(acip_transport_t *transport,
                                            packet_type_t type,
                                            const void *payload,
                                            size_t payload_len,
                                            uint32_t client_id) {
  socket_buffer_t slice = {payload, payload_len};
  return packet_send_via_transportv(transport, type, &slice, 1, client_id);
}

// =============================================================================
// Packet Receive Helper (receives via transport, parses header)
// =============================================================================

static asciichat_error_t
packet_receive_with_policy(acip_transport_t *transport, packet_type_t *type,
                           void **payload, size_t *payload_len,
                           void **alloc_buffer, bool require_encryption) {
  ASCII_OTEL_SCOPE(PACKET_RECEIVE_VIA_TRANSPORT);
  if (!transport || !type || !payload || !payload_len || !alloc_buffer) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  *type = 0;
  *payload = NULL;
  *payload_len = 0;
  *alloc_buffer = NULL;

receive_again:;
  // Receive raw bytes via transport
  void *recv_buffer = NULL;
  size_t recv_len = 0;
  asciichat_error_t result =
      acip_transport_recv(transport, &recv_buffer, &recv_len, alloc_buffer);
  if (result == ERROR_NETWORK_INCOMPLETE)
    goto receive_again;
  if (result != ASCIICHAT_OK) {
    if (result != ERROR_NETWORK_TIMEOUT)
      stats_runtime_packet(transport->stats_peer, 0, 0, false, false);
    return result;
  }

  // Parse packet header
  if (recv_len < sizeof(packet_header_t)) {
    log_warn("packet too small (%zu bytes, need %zu)", recv_len,
             sizeof(packet_header_t));
    if (*alloc_buffer) {
      buffer_release(*alloc_buffer);
      *alloc_buffer = NULL;
    }
    stats_runtime_packet(transport->stats_peer, 0, 0, false, false);
    return SET_ERRNO(ERROR_NETWORK_PROTOCOL,
                     "Received packet smaller than header");
  }

  packet_header_t wire_header;
  result = packet_validate(recv_buffer, recv_len, 0, &wire_header);
  if (result != ASCIICHAT_OK) {
    buffer_release(*alloc_buffer);
    *alloc_buffer = NULL;
    return result;
  }
  bool encrypted = NET_TO_HOST_U16(wire_header.type) == PACKET_TYPE_ENCRYPTED;
  if (require_encryption && !encrypted) {
    buffer_release(*alloc_buffer);
    *alloc_buffer = NULL;
    return SET_ERRNO(ERROR_CRYPTO,
                     "Transport requires an encrypted wire record");
  }
  if (encrypted) {
    packet_envelope_t envelope = {
        .type = PACKET_TYPE_ENCRYPTED,
        .data = (uint8_t *)recv_buffer + sizeof(wire_header),
        .len = recv_len - sizeof(wire_header),
        .allocated_buffer = *alloc_buffer,
        .allocated_size = *alloc_buffer ? buffer_capacity(*alloc_buffer) : 0};
    result = packet_decrypt_envelope(&envelope, transport->crypto_ctx);
    *alloc_buffer = envelope.allocated_buffer;
    if (result != ASCIICHAT_OK || envelope.consumed) {
      buffer_release(*alloc_buffer);
      *alloc_buffer = NULL;
      if (result == ASCIICHAT_OK)
        goto receive_again;
      return result;
    }
    recv_buffer = envelope.allocated_buffer;
    recv_len = sizeof(packet_header_t) + envelope.len;
    if (require_encryption &&
        (envelope.type == PACKET_TYPE_ENCRYPTED ||
         packet_validate(recv_buffer, recv_len, 0, NULL) != ASCIICHAT_OK)) {
      buffer_release(*alloc_buffer);
      *alloc_buffer = NULL;
      return SET_ERRNO(ERROR_NETWORK_PROTOCOL,
                       "Invalid encrypted inner packet");
    }
  }
  const packet_header_t *header = (const packet_header_t *)recv_buffer;
  *type = (packet_type_t)NET_TO_HOST_U16(header->type);
  size_t plen = NET_TO_HOST_U32(header->length);

  if (recv_len < sizeof(packet_header_t) + plen) {
    log_warn("truncated packet (header says %zu payload, got %zu total)", plen,
             recv_len);
    if (*alloc_buffer) {
      buffer_release(*alloc_buffer);
      *alloc_buffer = NULL;
    }
    stats_runtime_packet(transport->stats_peer, 0, 0, false, false);
    return SET_ERRNO(ERROR_NETWORK_PROTOCOL, "Truncated packet payload");
  }

  if (plen > 0) {
    *payload = (uint8_t *)recv_buffer + sizeof(packet_header_t);
  }
  *payload_len = plen;
#ifndef __EMSCRIPTEN__
  ASCII_OTEL_PACKET(*type, plen, "receive", acip_transport_get_type(transport));
#endif
  stats_runtime_packet(transport->stats_peer, *type, plen, false, true);

  return ASCIICHAT_OK;
}

asciichat_error_t packet_receive_via_transport(acip_transport_t *transport,
                                               packet_type_t *type,
                                               void **payload,
                                               size_t *payload_len,
                                               void **alloc_buffer) {
  return packet_receive_with_policy(transport, type, payload, payload_len,
                                    alloc_buffer, false);
}

asciichat_error_t packet_receive_encrypted_via_transport(
    acip_transport_t *transport, packet_type_t *type, void **payload,
    size_t *payload_len, void **alloc_buffer) {
  return packet_receive_with_policy(transport, type, payload, payload_len,
                                    alloc_buffer, true);
}

// ASCII/Video frame functions moved to:
// - acip_send_ascii_frame → lib/network/acip/server.c (server → client)
// - acip_send_image_frame → lib/network/acip/client.c (client → server)

// =============================================================================
// Audio Sending
// =============================================================================

asciichat_error_t acip_send_audio_batch(acip_transport_t *transport,
                                        const float *samples,
                                        uint32_t num_samples,
                                        uint32_t batch_count) {
  ASCII_OTEL_SCOPE(ACIP_SEND_AUDIO_BATCH);
  if (!transport || !samples || num_samples == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  if (num_samples >
      (MAX_PACKET_SIZE - sizeof(audio_batch_packet_t)) / sizeof(uint32_t))
    return SET_ERRNO(ERROR_NETWORK_SIZE,
                     "PCM batch exceeds the packet size limit");

  // The receiver consumes network-order signed PCM32, rather than host floats.
  audio_batch_packet_t header;
  header.batch_count = HOST_TO_NET_U32(batch_count);
  header.total_samples = HOST_TO_NET_U32(num_samples);
  header.sample_rate = HOST_TO_NET_U32(AUDIO_SAMPLE_RATE);
  header.channels = HOST_TO_NET_U32(1);
  uint32_t inline_samples[OPUS_FRAME_SAMPLES];
  uint32_t *wire =
      num_samples <= OPUS_FRAME_SAMPLES
          ? inline_samples
          : buffer_alloc(NULL, (size_t)num_samples * sizeof(uint32_t));
  if (!wire)
    return SET_ERRNO(ERROR_MEMORY, "Cannot allocate PCM batch samples");
  defer({
    if (wire != inline_samples)
      buffer_release(wire);
  });
  _Static_assert(sizeof(float) == sizeof(uint32_t),
                 "ACIP audio requires 32-bit floats");
  for (uint32_t i = 0; i < num_samples; ++i) {
    // Inspect the exponent before arithmetic, including builds that assume
    // finite floats.
    uint32_t sample_bits;
    memcpy(&sample_bits, &samples[i], sizeof(sample_bits));
    if ((sample_bits & UINT32_C(0x7f800000)) == UINT32_C(0x7f800000)) {
      return SET_ERRNO(ERROR_INVALID_PARAM, "PCM samples must be finite");
    }
    double sample = fmax(-1.0, fmin(1.0, samples[i]));
    int32_t scaled = (int32_t)(sample * INT32_MAX);
    wire[i] = HOST_TO_NET_U32((uint32_t)scaled);
  }
  socket_buffer_t slices[] = {{&header, sizeof(header)},
                              {wire, (size_t)num_samples * sizeof(uint32_t)}};
  asciichat_error_t result = packet_send_via_transportv(
      transport, PACKET_TYPE_AUDIO_BATCH, slices, 2, 0);
  return result;
}

asciichat_error_t acip_send_audio_opus(acip_transport_t *transport,
                                       const void *opus_data, size_t opus_len) {
  ASCII_OTEL_SCOPE(ACIP_SEND_AUDIO_OPUS);
  if (!transport || !opus_data || opus_len == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  if (opus_len > UINT16_MAX)
    return SET_ERRNO(ERROR_NETWORK_SIZE, "Opus frame exceeds its wire length");

  // Convert single opus frame to batch format (frame_count=1) with standard
  // parameters Standard: 48kHz sample rate, 20ms frame duration
  uint16_t frame_sizes[1] = {(uint16_t)opus_len};
  return acip_send_audio_opus_batch(transport, opus_data, opus_len, frame_sizes,
                                    1, AUDIO_SAMPLE_RATE,
                                    CLIENT_AUDIO_PIPELINE_FRAME_MS);
}

asciichat_error_t
acip_send_audio_opus_batch(acip_transport_t *transport, const void *opus_data,
                           size_t opus_len, const uint16_t *frame_sizes,
                           uint32_t frame_count, uint32_t sample_rate,
                           uint32_t frame_duration) {
  ASCII_OTEL_SCOPE(ACIP_SEND_AUDIO_OPUS_BATCH);
  if (!transport || !opus_data || !frame_sizes || frame_count == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  // Build batch header (16 bytes)
  uint8_t header[ACIP_OPUS_BATCH_HEADER_SIZE];
  *(uint32_t *)(header + 0) = HOST_TO_NET_U32(sample_rate);
  *(uint32_t *)(header + 4) = HOST_TO_NET_U32(frame_duration);
  *(uint32_t *)(header + 8) = HOST_TO_NET_U32(frame_count);
  *(uint32_t *)(header + 12) = 0; // reserved

  size_t sizes_len, packet_size;
  if (checked_size_mul(frame_count, sizeof(uint16_t), &sizes_len) !=
          ASCIICHAT_OK ||
      checked_size_add(sizeof(header), sizes_len, &packet_size) !=
          ASCIICHAT_OK ||
      checked_size_add(packet_size, opus_len, &packet_size) != ASCIICHAT_OK ||
      packet_size > MAX_PACKET_SIZE)
    return SET_ERRNO(ERROR_NETWORK_SIZE, "Opus batch exceeds the packet limit");
  uint16_t inline_sizes[ACIP_OPUS_INLINE_FRAME_CAPACITY];
  uint16_t *sizes = frame_count <= ACIP_OPUS_INLINE_FRAME_CAPACITY
                        ? inline_sizes
                        : buffer_alloc(NULL, sizes_len);
  if (!sizes)
    return SET_ERRNO(ERROR_MEMORY, "Cannot allocate Opus lengths");
  for (uint32_t i = 0; i < frame_count; ++i)
    sizes[i] = HOST_TO_NET_U16(frame_sizes[i]);
  socket_buffer_t slices[] = {
      {header, sizeof(header)}, {sizes, sizes_len}, {opus_data, opus_len}};
  asciichat_error_t result = packet_send_via_transportv(
      transport, PACKET_TYPE_AUDIO_OPUS_BATCH, slices, 3, 0);
  if (sizes != inline_sizes)
    buffer_release(sizes);
  return result;
}

// =============================================================================
// Control/Signaling
// =============================================================================

asciichat_error_t acip_send_ping(acip_transport_t *transport) {
  ASCII_OTEL_SCOPE(ACIP_SEND_PING);
  if (!transport) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport");
  }

  // Ping has no payload
  return packet_send_via_transport(transport, PACKET_TYPE_PING, NULL, 0, 0);
}

asciichat_error_t acip_send_pong(acip_transport_t *transport) {
  if (!transport) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport");
  }

  // Pong has no payload
  return packet_send_via_transport(transport, PACKET_TYPE_PONG, NULL, 0, 0);
}

// Client control functions moved to lib/network/acip/client.c:
// - acip_send_stream_start, acip_send_stream_stop
// - acip_send_capabilities, acip_send_protocol_version
//
// Server control functions moved to lib/network/acip/server.c:
// - acip_send_clear_console, acip_send_server_state

// =============================================================================
// Messages/Errors
// =============================================================================

asciichat_error_t acip_send_error(acip_transport_t *transport,
                                  uint32_t error_code, const char *message) {
  ASCII_OTEL_SCOPE(ACIP_SEND_ERROR);
  if (!transport) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport");
  }

  error_code = network_error_public_code((asciichat_error_t)error_code);
  // Error packets can be sent before authentication. Never let a caller's
  // context or source locations cross the network boundary.
  (void)message;
  message = asciichat_error_string((asciichat_error_t)error_code);

  // Calculate message length (max MAX_ERROR_MESSAGE_LENGTH)
  size_t msg_len = 0;
  if (message) {
    msg_len = strlen(message);
    if (msg_len > MAX_ERROR_MESSAGE_LENGTH) {
      msg_len = MAX_ERROR_MESSAGE_LENGTH;
    }
  }

  error_packet_t header;
  header.error_code = HOST_TO_NET_U32(error_code);
  header.message_length = HOST_TO_NET_U32((uint32_t)msg_len);

  // Allocate buffer for header + message
  size_t total_size = sizeof(header) + msg_len;
  uint8_t *buffer = buffer_alloc(buffer_control_domain(), total_size);
  if (!buffer) {
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate buffer");
  }

  // Build packet
  memcpy(buffer, &header, sizeof(header));
  if (msg_len > 0) {
    memcpy(buffer + sizeof(header), message, msg_len);
  }

  asciichat_error_t result = packet_send_via_transport(
      transport, PACKET_TYPE_ERROR_MESSAGE, buffer, total_size, 0);

  buffer_release(buffer);
  return result;
}

asciichat_error_t acip_send_remote_log(acip_transport_t *transport,
                                       uint8_t log_level, uint8_t direction,
                                       const char *message) {
  if (!transport || !message) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or message");
  }

  size_t msg_len = strlen(message);

  remote_log_packet_t header;
  header.log_level = log_level;
  header.direction = direction;
  header.flags = 0;
  header.message_length = HOST_TO_NET_U32((uint32_t)msg_len);

  size_t total_size = sizeof(header) + msg_len;

  uint8_t *buffer = buffer_alloc(NULL, total_size);
  if (!buffer) {
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate buffer");
  }

  // Build packet
  memcpy(buffer, &header, sizeof(header));
  // NOLINTNEXTLINE(bugprone-not-null-terminated-result) - binary packet data
  memcpy(buffer + sizeof(header), message, msg_len);

  asciichat_error_t result = packet_send_via_transport(
      transport, PACKET_TYPE_REMOTE_LOG, buffer, total_size, 0);

  buffer_release(buffer);
  return result;
}

// =============================================================================
// ACDS (Discovery Server) Response Sending
// =============================================================================

asciichat_error_t
acip_send_session_created(acip_transport_t *transport,
                          const acip_session_created_t *response) {
  if (!transport || !response) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or response");
  }

  return packet_send_via_transport(transport, PACKET_TYPE_ACIP_SESSION_CREATED,
                                   response, sizeof(*response), 0);
}

asciichat_error_t acip_send_session_info(acip_transport_t *transport,
                                         const acip_session_info_t *info) {
  if (!transport || !info) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or info");
  }

  return packet_send_via_transport(transport, PACKET_TYPE_ACIP_SESSION_INFO,
                                   info, sizeof(*info), 0);
}

asciichat_error_t
acip_send_session_joined(acip_transport_t *transport,
                         const acip_session_joined_t *response) {
  if (!transport || !response) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or response");
  }

  if (!response->success)
    stats_counter_add(stats_runtime_scope(), STATS_COUNTER_REQUEST_FAILURES, 1);
  return packet_send_via_transport(transport, PACKET_TYPE_ACIP_SESSION_JOINED,
                                   response, sizeof(*response), 0);
}

/** @} */
