/**
 * @file
 * @ingroup acip
 * @brief ACIP protocol packet handlers implementation
 *
 * Implements packet dispatching for both client and server sides.
 * Parses packet payloads and dispatches to registered callbacks.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

/**
 * @weakgroup acip
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define NETWORK_ACIP_HANDLERS_MSG_BUFFER_SIZE 512
#define NETWORK_ACIP_HANDLERS_HEX_BUFFER_SIZE 512

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/audio/audio.h>
#include <ascii-chat/common.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/network/acip/acds.h>
#include <ascii-chat/network/acip/handlers.h>
#include <ascii-chat/network/acip/messages.h>
#include <ascii-chat/network/packet/packet.h>
#include <ascii-chat/network/packet/parsing.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/overflow.h>
#include <ascii-chat/video/rgba/image.h>
#include <string.h>

// =============================================================================
// Handler Function Pointer Types
// =============================================================================

typedef asciichat_error_t (*acip_server_handler_func_t)(
    const void *payload, size_t payload_len, void *client_ctx,
    const acip_server_callbacks_t *callbacks);

// =============================================================================
// Client-Side Packet Handlers
// =============================================================================

// Forward declarations for client handlers
static asciichat_error_t
handle_client_ascii_frame(const void *payload, size_t payload_len,
                          const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_audio_batch(const void *payload, size_t payload_len,
                          const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_audio_opus_batch(const void *payload, size_t payload_len,
                               const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_server_state(const void *payload, size_t payload_len,
                           const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_error_message(const void *payload, size_t payload_len,
                            const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_remote_log(const void *payload, size_t payload_len,
                         const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_ping(const void *payload, size_t payload_len,
                   const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_pong(const void *payload, size_t payload_len,
                   const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_clear_console(const void *payload, size_t payload_len,
                            const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_webrtc_sdp(const void *payload, size_t payload_len,
                         const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_webrtc_ice(const void *payload, size_t payload_len,
                         const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_session_joined(const void *payload, size_t payload_len,
                             const acip_client_callbacks_t *callbacks);
static asciichat_error_t handle_client_crypto_key_exchange_init(
    const void *payload, size_t payload_len,
    const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_crypto_auth_challenge(const void *payload, size_t payload_len,
                                    const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_crypto_server_auth_resp(const void *payload, size_t payload_len,
                                      const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_crypto_auth_failed(const void *payload, size_t payload_len,
                                 const acip_client_callbacks_t *callbacks);
static asciichat_error_t handle_client_crypto_handshake_complete(
    const void *payload, size_t payload_len,
    const acip_client_callbacks_t *callbacks);
static asciichat_error_t
handle_client_crypto_parameters(const void *payload, size_t payload_len,
                                const acip_client_callbacks_t *callbacks);

static asciichat_error_t
handle_client_video_upload_target(acip_transport_t *transport,
                                  const void *payload, size_t payload_len) {
  if (!payload || payload_len != sizeof(video_upload_target_packet_t))
    return SET_ERRNO(ERROR_NETWORK_PROTOCOL,
                     "Invalid video upload target length");
  video_upload_target_packet_t target;
  memcpy(&target, payload, sizeof(target));
  uint32_t width = NET_TO_HOST_U32(target.width);
  uint32_t height = NET_TO_HOST_U32(target.height);
  uint32_t fit = NET_TO_HOST_U32(target.fit);
  uint32_t generation = NET_TO_HOST_U32(target.generation);
  if (width > IMAGE_MAX_WIDTH || height > IMAGE_MAX_HEIGHT || fit > 1 ||
      (width == 0) != (height == 0) || (!width && fit) || !generation)
    return SET_ERRNO(ERROR_NETWORK_PROTOCOL,
                     "Invalid video upload target dimensions or fit");
  uint64_t current = atomic_load_u64(&transport->video_upload_target);
  uint64_t next = ((uint64_t)generation << 32U) | ((uint64_t)fit << 31U) |
                  ((uint64_t)width << 16U) | (uint64_t)height;
  while (generation > (uint32_t)(current >> 32U) &&
         !atomic_cas_u64(&transport->video_upload_target, &current, next)) {
  }
  return ASCIICHAT_OK;
}

asciichat_error_t
acip_handle_client_packet(acip_transport_t *transport, packet_type_t type,
                          const void *payload, size_t payload_len,
                          const acip_client_callbacks_t *callbacks) {
  stats_runtime_packet(transport ? transport->stats_peer : NULL, type,
                       payload_len, false, true);
  if (!transport || !callbacks) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or callbacks");
  }
  // Participant lifecycle notifications have no generic client callback.
#define CLIENT_HANDLER(handler) return handler(payload, payload_len, callbacks)
#define CLIENT_TRANSPORT_HANDLER(handler)                                      \
  return handler(transport, payload, payload_len)
#define CLIENT_IGNORE return ASCIICHAT_OK
#define CLIENT_UNHANDLED break
#define CLIENT_ROUTE(packet, value, legacy, client, server, discovery)         \
  case packet:                                                                 \
    client;
  // NOLINTBEGIN(bugprone-branch-clone) - macro-generated packet route table
  switch (type) {
    ASCIICHAT_PACKET_ROUTES(CLIENT_ROUTE)
  default:
    break;
  }
  // NOLINTEND(bugprone-branch-clone)
#undef CLIENT_ROUTE
#undef CLIENT_UNHANDLED
#undef CLIENT_IGNORE
#undef CLIENT_TRANSPORT_HANDLER
#undef CLIENT_HANDLER
  return SET_ERRNO(ERROR_INVALID_PARAM, "Unhandled client packet type: %d",
                   type);
}

// =============================================================================
// Client Handler Implementations
// =============================================================================

static asciichat_error_t
handle_client_ascii_frame(const void *payload, size_t payload_len,
                          const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_ascii_frame) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(ascii_frame_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "ASCII_FRAME payload too small");
  }

  // Extract header
  ascii_frame_packet_t header;
  memcpy(&header, payload, sizeof(header));

  // Convert from network byte order
  header.width = NET_TO_HOST_U32(header.width);
  header.height = NET_TO_HOST_U32(header.height);
  header.original_size = NET_TO_HOST_U32(header.original_size);
  header.compressed_size = NET_TO_HOST_U32(header.compressed_size);
  header.checksum = NET_TO_HOST_U32(header.checksum);
  header.flags = NET_TO_HOST_U32(header.flags);

  // Get frame data (after header)
  const void *frame_data =
      (const uint8_t *)payload + sizeof(ascii_frame_packet_t);
  size_t frame_data_len = payload_len - sizeof(ascii_frame_packet_t);

  // Validate frame dimensions to prevent DoS and buffer overflow attacks
  if (header.width == 0 || header.height == 0) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Invalid frame dimensions: %ux%u (width and height must be > 0)",
        header.width, header.height);
  }

  // Sanity check: prevent unreasonably large frames (e.g., > 16K resolution)
  // This protects against resource exhaustion attacks
  const uint32_t MAX_WIDTH = 16384;  // 16K
  const uint32_t MAX_HEIGHT = 16384; // 16K
  if (header.width > MAX_WIDTH || header.height > MAX_HEIGHT) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Frame dimensions too large: %ux%u (max: %ux%u)",
                     header.width, header.height, MAX_WIDTH, MAX_HEIGHT);
  }

  log_debug_once("Received first ASCII frame");
  callbacks->on_ascii_frame(&header, frame_data, frame_data_len,
                            callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_audio_batch(const void *payload, size_t payload_len,
                          const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_audio_batch) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(audio_batch_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "AUDIO_BATCH payload too small");
  }

  // Parse batch header
  const audio_batch_packet_t *batch_header =
      (const audio_batch_packet_t *)payload;
  uint32_t batch_count = NET_TO_HOST_U32(batch_header->batch_count);
  uint32_t total_samples = NET_TO_HOST_U32(batch_header->total_samples);
  uint32_t sample_rate = NET_TO_HOST_U32(batch_header->sample_rate);
  uint32_t channels = NET_TO_HOST_U32(batch_header->channels);

  // Validate sample rate and channels
  // Supported sample rates: 8000, 16000, 24000, 32000, 44100, 48000, 96000,
  // 192000 Hz
  if (sample_rate == 0 || (sample_rate < 8000 || sample_rate > 192000) ||
      (sample_rate != 8000 && sample_rate != 16000 && sample_rate != 24000 &&
       sample_rate != 32000 && sample_rate != 44100 && sample_rate != 48000 &&
       sample_rate != 96000 && sample_rate != 192000)) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid audio sample rate: %u Hz (expected: 8000, 16000, "
                     "24000, 32000, 44100, 48000, 96000, or 192000)",
                     sample_rate);
  }

  // Validate channel count (1-8 channels supported)
  if (channels == 0 || channels > 8) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid audio channel count: %u (expected: 1-8)",
                     channels);
  }

  // Validate batch count
  (void)batch_count;

  // Validate size
  size_t expected_size =
      sizeof(audio_batch_packet_t) + (total_samples * sizeof(uint32_t));
  if (payload_len != expected_size) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "AUDIO_BATCH size mismatch");
  }

  // Extract quantized samples
  const uint8_t *samples_ptr =
      (const uint8_t *)payload + sizeof(audio_batch_packet_t);

  // Dequantize samples to float
  float *samples = SAFE_MALLOC(total_samples * sizeof(float), float *);
  if (!samples) {
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate audio batch buffer");
  }

  asciichat_error_t result =
      audio_dequantize_samples(samples_ptr, total_samples, samples);
  if (result != ASCIICHAT_OK) {
    SAFE_FREE(samples);
    return result;
  }

  // Copy header for callback
  audio_batch_packet_t header_copy = *batch_header;
  header_copy.batch_count = batch_count;
  header_copy.total_samples = total_samples;
  header_copy.sample_rate = sample_rate;
  header_copy.channels = channels;

  callbacks->on_audio_batch(&header_copy, samples, total_samples,
                            callbacks->app_ctx);

  SAFE_FREE(samples);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_audio_opus_batch(const void *payload, size_t payload_len,
                               const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_audio_opus_batch) {
    return ASCIICHAT_OK;
  }

  // Opus batch data (header + sizes + opus frames)
  callbacks->on_audio_opus_batch(payload, payload_len, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_server_state(const void *payload, size_t payload_len,
                           const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_server_state) {
    return ASCIICHAT_OK;
  }

  if (payload_len != sizeof(server_state_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "SERVER_STATE size mismatch");
  }

  callbacks->on_server_state((const server_state_packet_t *)payload,
                             callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_error_message(const void *payload, size_t payload_len,
                            const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_error) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(error_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "ERROR_MESSAGE payload too small");
  }

  const error_packet_t *header = (const error_packet_t *)payload;
  const char *message = (const char *)payload + sizeof(error_packet_t);
  size_t msg_len = payload_len - sizeof(error_packet_t);

  // Ensure null-terminated message
  char msg_buffer[MAX_ERROR_MESSAGE_LENGTH + 1];
  size_t copy_len =
      msg_len < MAX_ERROR_MESSAGE_LENGTH ? msg_len : MAX_ERROR_MESSAGE_LENGTH;
  memcpy(msg_buffer, message, copy_len);
  msg_buffer[copy_len] = '\0';

  callbacks->on_error(header, msg_buffer, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_remote_log(const void *payload, size_t payload_len,
                         const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_remote_log) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(remote_log_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "REMOTE_LOG payload too small");
  }

  const remote_log_packet_t *header = (const remote_log_packet_t *)payload;
  const char *message = (const char *)payload + sizeof(remote_log_packet_t);
  size_t msg_len = payload_len - sizeof(remote_log_packet_t);

  // Ensure null-terminated message
  char msg_buffer[NETWORK_ACIP_HANDLERS_MSG_BUFFER_SIZE];
  size_t copy_len =
      msg_len < sizeof(msg_buffer) - 1 ? msg_len : sizeof(msg_buffer) - 1;
  memcpy(msg_buffer, message, copy_len);
  msg_buffer[copy_len] = '\0';

  callbacks->on_remote_log(header, msg_buffer, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_ping(const void *payload, size_t payload_len,
                   const acip_client_callbacks_t *callbacks) {
  (void)payload;
  (void)payload_len;

  if (callbacks->on_ping) {
    callbacks->on_ping(callbacks->app_ctx);
  }
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_pong(const void *payload, size_t payload_len,
                   const acip_client_callbacks_t *callbacks) {
  (void)payload;
  (void)payload_len;

  if (callbacks->on_pong) {
    callbacks->on_pong(callbacks->app_ctx);
  }
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_clear_console(const void *payload, size_t payload_len,
                            const acip_client_callbacks_t *callbacks) {
  (void)payload;
  (void)payload_len;

  if (callbacks->on_clear_console) {
    callbacks->on_clear_console(callbacks->app_ctx);
  }
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_webrtc_sdp(const void *payload, size_t payload_len,
                         const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_webrtc_sdp) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(acip_webrtc_sdp_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "WEBRTC_SDP payload too small");
  }

  const acip_webrtc_sdp_t *sdp = (const acip_webrtc_sdp_t *)payload;
  callbacks->on_webrtc_sdp(sdp, payload_len, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_webrtc_ice(const void *payload, size_t payload_len,
                         const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_webrtc_ice) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(acip_webrtc_ice_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "WEBRTC_ICE payload too small");
  }

  const acip_webrtc_ice_t *ice = (const acip_webrtc_ice_t *)payload;
  callbacks->on_webrtc_ice(ice, payload_len, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_session_joined(const void *payload, size_t payload_len,
                             const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_session_joined) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(acip_session_joined_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "SESSION_JOINED payload too small (got %zu, need %zu)",
                     payload_len, sizeof(acip_session_joined_t));
  }

  // Parse the session_joined response
  const acip_session_joined_t *joined = (const acip_session_joined_t *)payload;

  // Log the result
  if (joined->success) {
    log_debug("Session join succeeded: session_id=%.16s, participant_id=%.16s, "
              "server=%s:%u, type=%s",
              (const char *)joined->session_id,
              (const char *)joined->participant_id, joined->server_address,
              joined->server_port,
              joined->session_type == 1 ? "WebRTC" : "DirectTCP");
  } else {
    log_warn("Session join failed: error %d: %s", joined->error_code,
             joined->error_message);
  }

  // Dispatch to application callback
  callbacks->on_session_joined(joined, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t handle_client_crypto_key_exchange_init(
    const void *payload, size_t payload_len,
    const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_crypto_key_exchange_init) {
    return ASCIICHAT_OK;
  }

  // Dispatch to application callback with packet type
  callbacks->on_crypto_key_exchange_init(PACKET_TYPE_CRYPTO_KEY_EXCHANGE_INIT,
                                         payload, payload_len,
                                         callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_crypto_auth_challenge(const void *payload, size_t payload_len,
                                    const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_crypto_auth_challenge) {
    return ASCIICHAT_OK;
  }

  // Dispatch to application callback with packet type
  callbacks->on_crypto_auth_challenge(PACKET_TYPE_CRYPTO_AUTH_CHALLENGE,
                                      payload, payload_len, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t handle_client_crypto_server_auth_resp(
    const void *payload, size_t payload_len,
    const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_crypto_server_auth_resp) {
    return ASCIICHAT_OK;
  }

  // Dispatch to application callback with packet type
  callbacks->on_crypto_server_auth_resp(PACKET_TYPE_CRYPTO_SERVER_AUTH_RESP,
                                        payload, payload_len,
                                        callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_crypto_auth_failed(const void *payload, size_t payload_len,
                                 const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_crypto_auth_failed) {
    return ASCIICHAT_OK;
  }

  // Dispatch to application callback with packet type
  callbacks->on_crypto_auth_failed(PACKET_TYPE_CRYPTO_AUTH_FAILED, payload,
                                   payload_len, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t handle_client_crypto_handshake_complete(
    const void *payload, size_t payload_len,
    const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_crypto_handshake_complete) {
    return ASCIICHAT_OK;
  }

  // Dispatch to application callback with packet type
  callbacks->on_crypto_handshake_complete(PACKET_TYPE_CRYPTO_HANDSHAKE_COMPLETE,
                                          payload, payload_len,
                                          callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_client_crypto_parameters(const void *payload, size_t payload_len,
                                const acip_client_callbacks_t *callbacks) {
  if (!callbacks->on_crypto_parameters) {
    return ASCIICHAT_OK;
  }

  // Dispatch to application callback with packet type
  callbacks->on_crypto_parameters(PACKET_TYPE_CRYPTO_PARAMETERS, payload,
                                  payload_len, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

// =============================================================================
// Server-Side Packet Handlers
// =============================================================================

// Forward declarations for server handlers
static asciichat_error_t
handle_server_image_frame(const void *payload, size_t payload_len,
                          void *client_ctx,
                          const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_image_frame_h264(const void *payload, size_t payload_len,
                               void *client_ctx,
                               const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_image_frame_h265(const void *payload, size_t payload_len,
                               void *client_ctx,
                               const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_audio_batch(const void *payload, size_t payload_len,
                          void *client_ctx,
                          const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_audio_opus_batch(const void *payload, size_t payload_len,
                               void *client_ctx,
                               const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_client_join(const void *payload, size_t payload_len,
                          void *client_ctx,
                          const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_client_leave(const void *payload, size_t payload_len,
                           void *client_ctx,
                           const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_stream_start(const void *payload, size_t payload_len,
                           void *client_ctx,
                           const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_stream_stop(const void *payload, size_t payload_len,
                          void *client_ctx,
                          const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_capabilities(const void *payload, size_t payload_len,
                           void *client_ctx,
                           const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_ping(const void *payload, size_t payload_len, void *client_ctx,
                   const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_remote_log(const void *payload, size_t payload_len,
                         void *client_ctx,
                         const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_protocol_version(const void *payload, size_t payload_len,
                               void *client_ctx,
                               const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_pong(const void *payload, size_t payload_len, void *client_ctx,
                   const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_error_message(const void *payload, size_t payload_len,
                            void *client_ctx,
                            const acip_server_callbacks_t *callbacks);
static asciichat_error_t handle_server_crypto_key_exchange_resp(
    const void *payload, size_t payload_len, void *client_ctx,
    const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_crypto_auth_response(const void *payload, size_t payload_len,
                                   void *client_ctx,
                                   const acip_server_callbacks_t *callbacks);
static asciichat_error_t
handle_server_crypto_no_encryption(const void *payload, size_t payload_len,
                                   void *client_ctx,
                                   const acip_server_callbacks_t *callbacks);

static acip_server_handler_func_t server_packet_handler(packet_type_t type) {
#define SERVER_ROUTE(packet, value, legacy, client, server, discovery)         \
  case packet:                                                                 \
    return server;
  // NOLINTBEGIN(bugprone-branch-clone) - macro-generated packet route table
  switch (type) {
    ASCIICHAT_PACKET_ROUTES(SERVER_ROUTE)
  default:
    return NULL;
  }
  // NOLINTEND(bugprone-branch-clone)
#undef SERVER_ROUTE
}

const char *acip_packet_type_name(uint16_t type) {
#define PACKET_NAME(packet, value, legacy, client, server, discovery)          \
  case packet:                                                                 \
    return &#packet[sizeof("PACKET_TYPE_") - 1];
  switch (type) {
    ASCIICHAT_PACKET_ROUTES(PACKET_NAME)
  default:
    return "UNKNOWN";
  }
#undef PACKET_NAME
}

asciichat_error_t
acip_handle_server_packet(acip_transport_t *transport, packet_type_t type,
                          const void *payload, size_t payload_len,
                          void *client_ctx,
                          const acip_server_callbacks_t *callbacks) {
  stats_runtime_packet(transport ? transport->stats_peer : NULL, type,
                       payload_len, false, true);
  if (!transport || !callbacks) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or callbacks");
  }
  (void)transport;

  // DEBUG: Log all packet types received
  log_dev("ACIP_HANDLE: type=%d payload_len=%zu", type, payload_len);

  acip_server_handler_func_t handler = server_packet_handler(type);
  if (!handler) {
    log_error("ACIP_HANDLER_NOT_FOUND: No handler for packet type=%d (0x%04x, "
              "name=%s)",
              type, type, acip_packet_type_name(type));
    return SET_ERRNO(ERROR_INVALID_PARAM, "Unhandled server packet type: %d",
                     type);
  }

  log_dev("HANDLER_DISPATCH: type=%d (%s), payload=%zu bytes", type,
          acip_packet_type_name(type), payload_len);
  asciichat_error_t result =
      handler(payload, payload_len, client_ctx, callbacks);

  if (result != ASCIICHAT_OK) {
    log_error("❌ [HANDLER_ERROR] Handler failed: type=%d (%s), result=%s",
              type, acip_packet_type_name(type),
              asciichat_error_format(NULL, result));
  } else {
    log_dev("HANDLER_COMPLETE: type=%d (%s), payload=%zu bytes", type,
            acip_packet_type_name(type), payload_len);
  }

  return result;
}

// =============================================================================
// Server Handler Implementations
// =============================================================================

static asciichat_error_t
handle_server_image_frame(const void *payload, size_t payload_len,
                          void *client_ctx,
                          const acip_server_callbacks_t *callbacks) {
  log_dev("ACIP_IMAGE_FRAME_HANDLER: payload_len=%zu", payload_len);

  if (!callbacks->on_image_frame) {
    log_warn(
        "ACIP_IMAGE_FRAME_HANDLER: No callback registered for on_image_frame");
    return ASCIICHAT_OK;
  }

  log_dev("ACIP_IMAGE_FRAME_HANDLER: Callback registered (header=%zu)",
          sizeof(image_frame_packet_t));

  if (payload_len < sizeof(uint32_t) * 2) {
    log_error("ACIP_IMAGE_FRAME_HANDLER: Payload too small: %zu bytes (need at "
              "least 8)",
              payload_len);
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "IMAGE_FRAME payload too small: %zu bytes (need at least 8)",
        payload_len);
  }

  // Debug: Log raw payload bytes
  const uint8_t *payload_bytes = (const uint8_t *)payload;
  log_dev_every(4500 * US_PER_MS_INT,
                "IMAGE_FRAME payload (%zu bytes):", payload_len);
  char hex_buf[NETWORK_ACIP_HANDLERS_HEX_BUFFER_SIZE];
  size_t hex_pos = 0;
  size_t max_bytes = (payload_len < 48) ? payload_len : 48;
  for (size_t i = 0; i < max_bytes && hex_pos < sizeof(hex_buf) - 4; i++) {
    hex_pos += snprintf(hex_buf + hex_pos, sizeof(hex_buf) - hex_pos, "%02x ",
                        payload_bytes[i]);
  }
  log_dev_every(4500 * US_PER_MS_INT, "   First bytes: %s", hex_buf);

  // Older browser clients send [width:u32][height:u32][RGB24 pixels]. Accept
  // that exact size alongside the current image_frame_packet_t wire header.
  uint32_t legacy_width_net;
  uint32_t legacy_height_net;
  memcpy(&legacy_width_net, payload_bytes, sizeof(legacy_width_net));
  memcpy(&legacy_height_net, payload_bytes + sizeof(legacy_width_net),
         sizeof(legacy_height_net));
  uint32_t legacy_width = NET_TO_HOST_U32(legacy_width_net);
  uint32_t legacy_height = NET_TO_HOST_U32(legacy_height_net);
  size_t legacy_pixels = 0;
  size_t legacy_rgb_size = 0;
  size_t legacy_payload_size = 0;
  if (legacy_width > 0 && legacy_height > 0 && legacy_width <= 8192 &&
      legacy_height <= 8192 &&
      checked_size_mul(legacy_width, legacy_height, &legacy_pixels) ==
          ASCIICHAT_OK &&
      checked_size_mul(legacy_pixels, 3, &legacy_rgb_size) == ASCIICHAT_OK &&
      checked_size_add(sizeof(uint32_t) * 2, legacy_rgb_size,
                       &legacy_payload_size) == ASCIICHAT_OK &&
      payload_len == legacy_payload_size) {
    image_frame_packet_t legacy_header = {0};
    legacy_header.width = legacy_width;
    legacy_header.height = legacy_height;
    legacy_header.pixel_format = 1; // RGB24
    callbacks->on_image_frame(&legacy_header,
                              payload_bytes + sizeof(uint32_t) * 2,
                              legacy_rgb_size, client_ctx, callbacks->app_ctx);
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(image_frame_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "IMAGE_FRAME payload too small: %zu bytes (need %zu)",
                     payload_len, sizeof(image_frame_packet_t));
  }

  // Extract header
  image_frame_packet_t header;
  memcpy(&header, payload, sizeof(header));

  // Debug: Log raw header before byte order conversion
  log_dev_every(4500 * US_PER_MS_INT,
                "IMAGE_FRAME header (raw network order):");
  log_dev_every(4500 * US_PER_MS_INT,
                "   width=0x%08x height=0x%08x pixel_format=0x%08x "
                "compressed_size=0x%08x",
                header.width, header.height, header.pixel_format,
                header.compressed_size);

  // Convert from network byte order
  header.width = NET_TO_HOST_U32(header.width);
  header.height = NET_TO_HOST_U32(header.height);
  header.pixel_format = NET_TO_HOST_U32(header.pixel_format);
  header.compressed_size = NET_TO_HOST_U32(header.compressed_size);
  header.checksum = NET_TO_HOST_U32(header.checksum);
  header.timestamp = NET_TO_HOST_U32(header.timestamp);

  // Debug: Log header after byte order conversion
  log_dev_every(4500 * US_PER_MS_INT,
                "IMAGE_FRAME header (after host byte order):");
  log_dev_every(4500 * US_PER_MS_INT,
                "   width=%u height=%u pixel_format=%u compressed_size=%u",
                header.width, header.height, header.pixel_format,
                header.compressed_size);

  // Get pixel data (after header)
  const void *pixel_data =
      (const uint8_t *)payload + sizeof(image_frame_packet_t);
  size_t pixel_data_len = payload_len - sizeof(image_frame_packet_t);

  // Validate frame dimensions to prevent DoS and buffer overflow attacks
  if (header.width == 0 || header.height == 0) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Invalid image dimensions: %ux%u (width and height must be > 0)",
        header.width, header.height);
  }

  // Sanity check: prevent unreasonably large frames (e.g., > 8K resolution for
  // RGB) This protects against resource exhaustion attacks
  const uint32_t MAX_WIDTH = 8192;  // 8K for RGB data
  const uint32_t MAX_HEIGHT = 8192; // 8K for RGB data
  if (header.width > MAX_WIDTH || header.height > MAX_HEIGHT) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Image dimensions too large: %ux%u (max: %ux%u)",
                     header.width, header.height, MAX_WIDTH, MAX_HEIGHT);
  }

  // Validate pixel format
  // Valid formats: RGB24 (3), RGBA32 (4), YUV420 (1.5)
  if (header.pixel_format == 0 || header.pixel_format > 4) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid pixel format: %u (expected: 1-4)",
                     header.pixel_format);
  }

  log_dev("📹 [IMAGE_FRAME_CALLBACK] Invoking on_image_frame callback: %ux%u "
          "pixels, format=%u, %zu bytes, client_ctx=%p",
          header.width, header.height, header.pixel_format, pixel_data_len,
          client_ctx);

  callbacks->on_image_frame(&header, pixel_data, pixel_data_len, client_ctx,
                            callbacks->app_ctx);

  log_dev("IMAGE_FRAME_DONE");
  return ASCIICHAT_OK;
}

static asciichat_error_t handle_server_encoded_frame(
    const void *payload, size_t payload_len, void *client_ctx,
    const acip_server_callbacks_t *callbacks, bool h264) {
  if (!payload || payload_len <= 5)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Encoded video payload must contain "
                                          "a five-byte header and access unit");
  const uint8_t *bytes = payload;
  uint8_t flags = bytes[0];
  uint16_t width = (uint16_t)(((uint32_t)bytes[1] << 8U) | (uint32_t)bytes[2]);
  uint16_t height = (uint16_t)(((uint32_t)bytes[3] << 8U) | (uint32_t)bytes[4]);
  if (flags & VIDEO_UPLOAD_GENERATION_FLAG) {
    if (payload_len <= 5 + sizeof(uint32_t))
      return SET_ERRNO(ERROR_NETWORK_PROTOCOL,
                       "Truncated encoded upload generation");
    payload_len -= sizeof(uint32_t);
    flags &= (uint8_t)~VIDEO_UPLOAD_GENERATION_FLAG;
  }
  if (!width || !height || width > IMAGE_MAX_WIDTH ||
      height > IMAGE_MAX_HEIGHT ||
      payload_len > (h264 ? MAX_H264_VIDEO_PAYLOAD : MAX_H265_VIDEO_PAYLOAD) ||
      ((unsigned int)flags & ~3U))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid encoded video dimensions or flags");
  if (h264) {
    if (callbacks->on_image_frame_h264)
      callbacks->on_image_frame_h264(width, height, flags, bytes + 5,
                                     payload_len - 5, client_ctx,
                                     callbacks->app_ctx);
  } else if (callbacks->on_image_frame_h265) {
    callbacks->on_image_frame_h265(width, height, flags, bytes + 5,
                                   payload_len - 5, client_ctx,
                                   callbacks->app_ctx);
  }
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_image_frame_h264(const void *payload, size_t payload_len,
                               void *client_ctx,
                               const acip_server_callbacks_t *callbacks) {
  return handle_server_encoded_frame(payload, payload_len, client_ctx,
                                     callbacks, true);
}

static asciichat_error_t
handle_server_image_frame_h265(const void *payload, size_t payload_len,
                               void *client_ctx,
                               const acip_server_callbacks_t *callbacks) {
  return handle_server_encoded_frame(payload, payload_len, client_ctx,
                                     callbacks, false);
}

static asciichat_error_t
handle_server_audio_batch(const void *payload, size_t payload_len,
                          void *client_ctx,
                          const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_audio_batch) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(audio_batch_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "AUDIO_BATCH payload too small");
  }

  // Parse batch header
  const audio_batch_packet_t *batch_header =
      (const audio_batch_packet_t *)payload;
  uint32_t batch_count = NET_TO_HOST_U32(batch_header->batch_count);
  uint32_t total_samples = NET_TO_HOST_U32(batch_header->total_samples);
  uint32_t sample_rate = NET_TO_HOST_U32(batch_header->sample_rate);
  uint32_t channels = NET_TO_HOST_U32(batch_header->channels);

  // Validate size
  size_t expected_size =
      sizeof(audio_batch_packet_t) + (total_samples * sizeof(uint32_t));
  if (payload_len != expected_size) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "AUDIO_BATCH size mismatch");
  }

  // Extract quantized samples
  const uint8_t *samples_ptr =
      (const uint8_t *)payload + sizeof(audio_batch_packet_t);

  // Dequantize samples to float
  float *samples = SAFE_MALLOC(total_samples * sizeof(float), float *);
  if (!samples) {
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate audio batch buffer");
  }

  asciichat_error_t result =
      audio_dequantize_samples(samples_ptr, total_samples, samples);
  if (result != ASCIICHAT_OK) {
    SAFE_FREE(samples);
    return result;
  }

  // Copy header for callback
  audio_batch_packet_t header_copy = *batch_header;
  header_copy.batch_count = batch_count;
  header_copy.total_samples = total_samples;
  header_copy.sample_rate = sample_rate;
  header_copy.channels = channels;

  callbacks->on_audio_batch(&header_copy, samples, total_samples, client_ctx,
                            callbacks->app_ctx);

  SAFE_FREE(samples);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_audio_opus_batch(const void *payload, size_t payload_len,
                               void *client_ctx,
                               const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_audio_opus_batch) {
    return ASCIICHAT_OK;
  }

  callbacks->on_audio_opus_batch(payload, payload_len, client_ctx,
                                 callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_client_join(const void *payload, size_t payload_len,
                          void *client_ctx,
                          const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_client_join) {
    return ASCIICHAT_OK;
  }

  callbacks->on_client_join(payload, payload_len, client_ctx,
                            callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_client_leave(const void *payload, size_t payload_len,
                           void *client_ctx,
                           const acip_server_callbacks_t *callbacks) {
  (void)payload;
  (void)payload_len;

  if (!callbacks->on_client_leave) {
    return ASCIICHAT_OK;
  }

  callbacks->on_client_leave(client_ctx, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_stream_start(const void *payload, size_t payload_len,
                           void *client_ctx,
                           const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_stream_start) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(uint32_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "STREAM_START payload too small (got %zu, expected %zu)",
                     payload_len, sizeof(uint32_t));
  }

  // Read stream_types as uint32_t (network byte order)
  uint32_t stream_types_net;
  memcpy(&stream_types_net, payload, sizeof(uint32_t));
  uint32_t stream_types = NET_TO_HOST_U32(stream_types_net);

  callbacks->on_stream_start(stream_types, client_ctx, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_stream_stop(const void *payload, size_t payload_len,
                          void *client_ctx,
                          const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_stream_stop) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(uint32_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "STREAM_STOP payload too small (got %zu, expected %zu)",
                     payload_len, sizeof(uint32_t));
  }

  // Read stream_types as uint32_t (network byte order)
  uint32_t stream_types_net;
  memcpy(&stream_types_net, payload, sizeof(uint32_t));
  uint32_t stream_types = NET_TO_HOST_U32(stream_types_net);

  callbacks->on_stream_stop(stream_types, client_ctx, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_capabilities(const void *payload, size_t payload_len,
                           void *client_ctx,
                           const acip_server_callbacks_t *callbacks) {
  log_debug("payload_len=%zu, client_ctx=%p, callbacks=%p", payload_len,
            client_ctx, (const void *)callbacks);

  if (!callbacks->on_capabilities) {
    log_error("on_capabilities callback is NULL!");
    return ASCIICHAT_OK;
  }

  log_error("Calling on_capabilities callback...");
  callbacks->on_capabilities(payload, payload_len, client_ctx,
                             callbacks->app_ctx);
  log_error("on_capabilities callback returned");
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_ping(const void *payload, size_t payload_len, void *client_ctx,
                   const acip_server_callbacks_t *callbacks) {
  (void)payload;
  (void)payload_len;

  if (callbacks->on_ping) {
    callbacks->on_ping(client_ctx, callbacks->app_ctx);
  }
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_remote_log(const void *payload, size_t payload_len,
                         void *client_ctx,
                         const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_remote_log) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(remote_log_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "REMOTE_LOG payload too small");
  }

  const remote_log_packet_t *header = (const remote_log_packet_t *)payload;
  const char *message = (const char *)payload + sizeof(remote_log_packet_t);
  size_t msg_len = payload_len - sizeof(remote_log_packet_t);

  // Ensure null-terminated message
  char msg_buffer[NETWORK_ACIP_HANDLERS_MSG_BUFFER_SIZE];
  size_t copy_len =
      msg_len < sizeof(msg_buffer) - 1 ? msg_len : sizeof(msg_buffer) - 1;
  memcpy(msg_buffer, message, copy_len);
  msg_buffer[copy_len] = '\0';

  callbacks->on_remote_log(header, msg_buffer, client_ctx, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_protocol_version(const void *payload, size_t payload_len,
                               void *client_ctx,
                               const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_protocol_version) {
    return ASCIICHAT_OK;
  }

  if (payload_len != sizeof(protocol_version_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "PROTOCOL_VERSION size mismatch");
  }

  callbacks->on_protocol_version((const protocol_version_packet_t *)payload,
                                 client_ctx, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_pong(const void *payload, size_t payload_len, void *client_ctx,
                   const acip_server_callbacks_t *callbacks) {
  (void)payload;
  (void)payload_len;

  if (callbacks->on_pong) {
    callbacks->on_pong(client_ctx, callbacks->app_ctx);
  }
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_error_message(const void *payload, size_t payload_len,
                            void *client_ctx,
                            const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_error) {
    return ASCIICHAT_OK;
  }

  if (payload_len < sizeof(error_packet_t)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "ERROR_MESSAGE payload too small");
  }

  const error_packet_t *header = (const error_packet_t *)payload;
  const char *message = (const char *)payload + sizeof(error_packet_t);
  size_t msg_len = payload_len - sizeof(error_packet_t);

  // Ensure null-terminated message
  char msg_buffer[MAX_ERROR_MESSAGE_LENGTH + 1];
  size_t copy_len =
      msg_len < MAX_ERROR_MESSAGE_LENGTH ? msg_len : MAX_ERROR_MESSAGE_LENGTH;
  memcpy(msg_buffer, message, copy_len);
  msg_buffer[copy_len] = '\0';

  callbacks->on_error(header, msg_buffer, client_ctx, callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t handle_server_crypto_key_exchange_resp(
    const void *payload, size_t payload_len, void *client_ctx,
    const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_crypto_key_exchange_resp) {
    return ASCIICHAT_OK;
  }

  // Dispatch to application callback with packet type
  callbacks->on_crypto_key_exchange_resp(PACKET_TYPE_CRYPTO_KEY_EXCHANGE_RESP,
                                         payload, payload_len, client_ctx,
                                         callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_crypto_auth_response(const void *payload, size_t payload_len,
                                   void *client_ctx,
                                   const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_crypto_auth_response) {
    return ASCIICHAT_OK;
  }

  // Dispatch to application callback with packet type
  callbacks->on_crypto_auth_response(PACKET_TYPE_CRYPTO_AUTH_RESPONSE, payload,
                                     payload_len, client_ctx,
                                     callbacks->app_ctx);
  return ASCIICHAT_OK;
}

static asciichat_error_t
handle_server_crypto_no_encryption(const void *payload, size_t payload_len,
                                   void *client_ctx,
                                   const acip_server_callbacks_t *callbacks) {
  if (!callbacks->on_crypto_no_encryption) {
    return ASCIICHAT_OK;
  }

  // Dispatch to application callback with packet type
  callbacks->on_crypto_no_encryption(PACKET_TYPE_CRYPTO_NO_ENCRYPTION, payload,
                                     payload_len, client_ctx,
                                     callbacks->app_ctx);
  return ASCIICHAT_OK;
}

/** @} */
