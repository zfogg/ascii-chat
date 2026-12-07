/**
 * @weakgroup acip
 * @{
 */

/**
 * @file
 * @ingroup acip
 * @brief ACIP client-side protocol API
 *
 * Client-side API for ascii-chat protocol.
 * Provides functions for:
 * - Receiving and dispatching packets from server
 * - Sending image frames to server
 * - Sending client control messages (join, leave, stream control)
 * - Sending capabilities and protocol version
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

#ifndef NETWORK_ACIP_CLIENT_H
#define NETWORK_ACIP_CLIENT_H

#include <ascii-chat/api.h>
#include "../../asciichat_errno.h"
#include "../../buffer.h"
#include "../../network/acip/handlers.h"
#include "../../network/acip/transport.h"
#include "../../network/packet/packet.h"
#include "../../video/h265/encoder.h"

#ifdef __cplusplus
extern "C" {
#endif

// =============================================================================
// Client Receive API
// =============================================================================

/* Receive and decrypt one packet with the same envelope checks as dispatch.
 * On success the caller owns envelope->allocated_buffer and must buffer_release
 * it. On failure no allocation is transferred to the caller. */
ASCIICHAT_API asciichat_error_t acip_client_receive_packet(acip_transport_t *transport,
                                             packet_envelope_t *envelope);

/**
 * @brief Receive packet from server and dispatch to callbacks
 *
 * High-level receive function for client side. Receives a single packet
 * from the transport, handles decryption, and dispatches to appropriate
 * callback handler.
 *
 * @param transport Transport instance
 * @param callbacks Callback structure for handling received packets
 * @return ASCIICHAT_OK on success, error code on failure
 */
ASCIICHAT_API asciichat_error_t
acip_client_receive_and_dispatch(acip_transport_t *transport,
                                 const acip_client_callbacks_t *callbacks);

/** Dispatch one already-decoded client packet through the shared ACIP client
 * path. */
ASCIICHAT_API asciichat_error_t
acip_client_dispatch_packet(acip_transport_t *transport, packet_type_t type,
                            const void *payload, size_t length,
                            const acip_client_callbacks_t *callbacks);

/** Shared client-session coordinator. The transport and callback context are
 * borrowed. */
typedef struct {
  acip_transport_t *transport;
  acip_client_callbacks_t callbacks;
} acip_client_session_t;

ASCIICHAT_API void acip_client_session_init(acip_client_session_t *session,
                              acip_transport_t *transport,
                              const acip_client_callbacks_t *callbacks);
ASCIICHAT_API asciichat_error_t acip_client_session_receive(acip_client_session_t *session);
ASCIICHAT_API asciichat_error_t acip_client_session_dispatch(acip_client_session_t *session,
                                               packet_type_t type,
                                               const void *payload,
                                               size_t length);
ASCIICHAT_API asciichat_error_t
acip_client_session_process_wire(acip_client_session_t *session,
                                 const void *wire, size_t length);

// =============================================================================
// Client Send API (client → server)
// =============================================================================

/**
 * @brief Send image frame to server (client → server)
 *
 * Sends webcam video frame as RGB24 pixel data.
 *
 * @param transport Transport instance
 * @param pixel_data RGB24 pixel data (width * height * 3 bytes)
 * @param width Frame width in pixels
 * @param height Frame height in pixels
 * @param pixel_format Pixel format (e.g., RGB24)
 * @return ASCIICHAT_OK on success, error code on failure
 */
ASCIICHAT_API asciichat_error_t acip_send_image_frame(acip_transport_t *transport,
                                        const void *pixel_data, uint32_t width,
                                        uint32_t height, uint32_t pixel_format);

/**
 * @brief Send H.265-encoded video frame to server (client → server)
 *
 * Encodes RGB frame to H.265 and transmits as PACKET_TYPE_IMAGE_FRAME_H265.
 * Much more efficient than raw pixel transmission for bandwidth-limited
 * connections.
 *
 * PACKET FORMAT:
 *   [flags: u8][width: u16][height: u16][h265_data...]
 *   - flags: H.265 encoding flags (keyframe, size_change)
 *   - width: Frame width in pixels
 *   - height: Frame height in pixels
 *   - h265_data: x265-encoded frame payload
 *
 * @param transport Transport instance
 * @param encoder H.265 encoder (initialized with initial frame dimensions)
 * @param pixel_data RGB pixel data from camera/source
 * @param width Frame width in pixels
 * @param height Frame height in pixels
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * @note Encoder is responsible for RGB → YUV420 conversion internally
 * @note Encoder handles frame dimension changes transparently (reconfigures on
 * size change)
 */
ASCIICHAT_API asciichat_error_t acip_send_image_frame_h265(acip_transport_t *transport,
                                             h265_encoder_t *encoder,
                                             const void *pixel_data,
                                             uint32_t width, uint32_t height);

/** Prepare RGB pixels for the selected codec, encode, and send using
 * caller-owned packet workspace. */
ASCIICHAT_API asciichat_error_t acip_send_image_frame_encoded(
    acip_transport_t *transport, h265_encoder_t *encoder, video_codec_t codec,
    const void *pixels, uint32_t width, uint32_t height,
    buffer_workspace_t *workspace, bool *encoding_failed);

/**
 * @brief Request to start media streaming (client → server)
 *
 * Notifies server that client wants to start sending video/audio.
 *
 * @param transport Transport instance
 * @param stream_types Stream type bitmask (video, audio, etc.)
 * @return ASCIICHAT_OK on success, error code on failure
 */
ASCIICHAT_API asciichat_error_t acip_send_stream_start(acip_transport_t *transport,
                                         uint8_t stream_types);

/**
 * @brief Request to stop media streaming (client → server)
 *
 * Notifies server that client wants to stop sending video/audio.
 *
 * @param transport Transport instance
 * @param stream_types Stream type bitmask (video, audio, etc.)
 * @return ASCIICHAT_OK on success, error code on failure
 */
ASCIICHAT_API asciichat_error_t acip_send_stream_stop(acip_transport_t *transport,
                                        uint8_t stream_types);

/**
 * @brief Send terminal capabilities to server (client → server)
 *
 * Reports client's terminal capabilities (color support, dimensions, etc.)
 *
 * @param transport Transport instance
 * @param cap_data Capability data buffer
 * @param cap_len Capability data length
 * @return ASCIICHAT_OK on success, error code on failure
 */
ASCIICHAT_API asciichat_error_t acip_send_capabilities(acip_transport_t *transport,
                                         const void *cap_data, size_t cap_len);

/**
 * @brief Send protocol version to server (client → server)
 *
 * Negotiates protocol version with server.
 *
 * @param transport Transport instance
 * @param version Protocol version structure
 * @return ASCIICHAT_OK on success, error code on failure
 */
ASCIICHAT_API asciichat_error_t
acip_send_protocol_version(acip_transport_t *transport,
                           const protocol_version_packet_t *version);

#ifdef __cplusplus
}
#endif

#endif // NETWORK_ACIP_CLIENT_H

/** @} */
