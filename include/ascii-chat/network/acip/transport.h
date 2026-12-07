/**
 * @weakgroup acip
 * @{
 */

/**
 * @file
 * @ingroup acip
 * @brief Transport abstraction layer for ACIP protocol
 *
 * Provides a transport-agnostic interface that allows ACIP protocol handlers
 * to work with any underlying transport (TCP, WebSocket, HTTP, etc.).
 *
 * # Transport Layer Design
 *
 * ## Architecture
 * The transport layer abstracts protocol delivery, allowing the same ACIP
 * protocol handlers to work with multiple underlying transports:
 *
 * - **TCP** (acip_tcp_transport_create): Raw TCP sockets, binary packet
 * streaming
 * - **WebSocket** (acip_websocket_client_transport_create): HTTP upgrade,
 * frame-based
 * - **WebRTC** (acip_webrtc_transport_create): P2P data channels, encryption at
 * transport
 * - **HTTP** (reserved): Long-polling, REST-style transport slot
 * - **QUIC**: UDP-based transport with congestion control and optional
 * datagrams
 *
 * ## Design Principles
 * 1. Protocol code never calls socket()/send()/recv() directly
 * 2. Same ACIP handlers work with any transport implementation
 * 3. Each transport handles its own connection state and reliability
 * 4. Clean separation between protocol logic (acip_*) and transport logic
 *
 * ## Packet Framing
 * Transports handle packet framing transparently:
 * - **TCP**: Uses packet_header_t (magic + type + length + CRC32 + client_id)
 * - **WebSocket**: Wraps packets in WebSocket frames
 * - **WebRTC**: Sends packets directly on data channel
 *
 * ## Version Information
 * - **Transport API Version**: 1.0 (stable)
 * - **Supported ACIP Version**: 1.0
 *
 * DESIGN GOALS:
 * =============
 * 1. Protocol code never calls socket()/send()/recv() directly
 * 2. Same ACIP handlers work with TCP, WebSocket, WebRTC, QUIC, or another
 * backend
 * 3. Transport implementations handle their own connection state
 * 4. Clean separation between protocol logic and transport logic
 *
 * USAGE PATTERN:
 * ==============
 * ```c
 * // Create TCP transport from existing socket
 * acip_transport_t *tcp = acip_tcp_transport_create(sockfd, crypto_ctx);
 *
 * // Send packet with type-specific helper
 * asciichat_error_t result = acip_send_ascii_frame(tcp, frame_data, frame_size,
 * ...);
 *
 * // Receive packet with dispatcher
 * acip_client_receive_and_dispatch(tcp, &callbacks);
 *
 * // Or create WebSocket client transport
 * acip_transport_t *ws =
 * acip_websocket_client_transport_create("ws://localhost:27225", crypto_ctx);
 * asciichat_error_t result = acip_send_ascii_frame(ws, frame_data, frame_size,
 * ...);
 *
 * // Cleanup
 * acip_transport_destroy(tcp);
 * acip_transport_destroy(ws);
 * ```
 *
 * MEMORY OWNERSHIP:
 * =================
 * - Transport owns its connection state (socket, pointers, etc.)
 * - send() does NOT take ownership of data (caller must keep it valid)
 * - recv() allocates buffer, caller must free via out_allocated_buffer
 * - destroy() cleans up all transport resources and frees transport structure
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 * @version 1.0 (Transport API)
 */

#pragma once
#include <ascii-chat/api.h>
#include <ascii-chat/network/acip/backpressure.h>
#include <ascii-chat/network/acip/traffic.h>

#include "../../asciichat_errno.h"
#include "../../common.h"
#include "../../crypto/crypto.h"
#include <ascii-chat/stats/runtime.h>
#include <libplatform/atomic.h>
#include <libplatform/socket.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Transport method table (virtual function table)
 * @brief This is the handoff point for acip transport. Callers fill `outbound`,
 * `stats_peer`, `methods`, `crypto_ctx` before passing it on; consumers read
 * the values during the operation and return ownership only where the member
 * contract explicitly says they do.
 * @brief Transport type enumeration
 *
 * Identifies which transport implementation is being used.
 * Useful for debugging and conditional logic.
 */
typedef enum {
  ACIP_TRANSPORT_TCP = 1,       ///< Raw TCP socket
  ACIP_TRANSPORT_WEBSOCKET = 2, ///< WebSocket over TCP
  ACIP_TRANSPORT_WEBRTC = 3,    ///< WebRTC DataChannel (P2P)
  ACIP_TRANSPORT_HTTP = 4,      ///< HTTP long-polling (future)
  ACIP_TRANSPORT_QUIC = 5       ///< QUIC/UDP (future)
} acip_transport_type_t;

/**
 * @brief Forward declaration of transport implementation
 *
 * Opaque handle to transport-specific state.
 * Each transport implementation defines its own state structure.
 */
typedef struct acip_transport acip_transport_t;

/** Snapshot of negotiated transport features. Datagram payload is the maximum
 * @brief The useful part of acip transport capabilities is in
 * `independent_streams`, `datagrams`, `max_datagram_payload`: together they
 * describe what is pending, who owns it, and how much data is valid. Keep the
 * object with its parent operation and use the parent cleanup path. application
 * data in one QUIC DATAGRAM frame on the current path, including any
 * transport-specific envelope. Query again after path changes. */
typedef struct {
  bool independent_streams;
  bool datagrams;
  size_t max_datagram_payload;
} acip_transport_capabilities_t;

/** Ownership transfers only after successful registration. */
typedef enum {
  ACIP_TRANSPORT_BORROWED,
  ACIP_TRANSPORT_OWNED,
} acip_transport_ownership_t;

/**
 * @brief Transport method table (virtual function table)
 *
 * Each transport implementation provides these methods.
 * ACIP protocol code calls these instead of socket functions.
 */
typedef struct {
  /**
   * @brief Send data through this transport
   *
   * @param transport Transport instance
   * @param data Data to send (NOT owned by transport)
   * @param len Data length in bytes
   * @return ASCIICHAT_OK on success, error code on failure
   *
   * @note Does NOT take ownership of data buffer
   * @note May block until send completes
   * @note For TCP: calls socket_send_all()
   * @note For WebSocket: wraps in WebSocket frame
   */
  asciichat_error_t (*send)(acip_transport_t *transport, const void *data,
                            size_t len);

  /**
   * @brief Receive data from this transport
   *
   * @param transport Transport instance
   * @param buffer Output buffer (allocated by transport)
   * @param out_len Received data length
   * @param out_allocated_buffer Buffer to free (may differ from buffer)
   * @return ASCIICHAT_OK on success, error code on failure
   *
   * @note Allocates buffer, caller must free via out_allocated_buffer
   * @note May block until data arrives
   * @note For TCP: calls socket_recv_all()
   * @note For WebSocket: unwraps WebSocket frame
   */
  asciichat_error_t (*recv)(acip_transport_t *transport, void **buffer,
                            size_t *out_len, void **out_allocated_buffer);

  /**
   * @brief Close this transport
   *
   * @param transport Transport instance
   * @return ASCIICHAT_OK on success, error code on failure
   *
   * @note Should be idempotent (safe to call multiple times)
   * @note Does NOT free the transport structure itself
   */
  asciichat_error_t (*close)(acip_transport_t *transport);

  /** Interrupt pending I/O from normal thread context without freeing the
   * transport, joining workers, or taking a mutex held by a blocked sender.
   * The owner retains the transport until all users have stopped. */
  void (*interrupt)(acip_transport_t *transport);

  /**
   * @brief Get transport type
   *
   * @param transport Transport instance
   * @return Transport type enum value
   */
  acip_transport_type_t (*get_type)(acip_transport_t *transport);

  /**
   * @brief Get underlying socket (if applicable)
   *
   * @param transport Transport instance
   * @return Socket descriptor or INVALID_SOCKET_VALUE
   *
   * @note Returns INVALID_SOCKET_VALUE for transports without sockets
   * @note Useful for select()/poll() integration
   */
  socket_t (*get_socket)(acip_transport_t *transport);

  /**
   * @brief Check if transport is connected
   *
   * @param transport Transport instance
   * @return true if connected, false otherwise
   */
  bool (*is_connected)(acip_transport_t *transport);

  /**
   * @brief Check whether the transport has pending readable data
   *
   * @param transport Transport instance
   * @return true if data is ready to read, false otherwise
   *
   * @note This is a lightweight readiness hint, not a guarantee that recv()
   *       will succeed.
   */
  bool (*has_pending_data)(acip_transport_t *transport);

  /**
   * @brief Custom destroy implementation (optional)
   *
   * @param transport Transport instance
   *
   * @note Called by acip_transport_destroy() before freeing impl_data
   * @note Should free transport-specific resources (peer connections, etc.)
   * @note May be NULL if no custom cleanup needed
   */
  /** Borrow slices until return. Queued transports must copy into owned
   * storage. NULL selects the contiguous fallback, preserving WebSocket/WebRTC
   * messages.
   */
  asciichat_error_t (*sendv)(acip_transport_t *transport,
                             const socket_buffer_t *buffers, size_t count);

  /** Bytes retained by this backend, including an in-progress packet. */
  size_t (*queued_bytes)(acip_transport_t *transport);
  /** Wait until backend-owned output becomes writable or timeout expires. */
  asciichat_error_t (*wait_writable)(acip_transport_t *transport,
                                     uint64_t timeout_ns);
  size_t reserved_bytes; ///< Bound for backend-owned pending data not exposed
                         ///< by queued_bytes.
  void (*destroy_impl)(acip_transport_t *transport);
  /** Receives plaintext packet metadata alongside borrowed packet slices. */
  asciichat_error_t (*sendv_ex)(acip_transport_t *transport,
                                const socket_buffer_t *buffers, size_t count,
                                const acip_send_options_t *options);
  asciichat_error_t (*get_capabilities)(acip_transport_t *transport,
                                        acip_transport_capabilities_t *out);
  /** Validate optional delivery semantics without enqueuing data. */
  asciichat_error_t (*validate_send_options)(
      acip_transport_t *transport, const acip_send_options_t *options);
  /** Consume a peer request to restart an encoded stream with a keyframe. */
  bool (*consume_keyframe_request)(acip_transport_t *transport, uint16_t type,
                                   uint32_t stream_id);
  /** Schedule a key rotation on the transport crypto lane. */
} acip_transport_methods_t;

/**
 * @brief Transport instance structure
 *
 * Base structure for all transport implementations.
 * Specific transports extend this with their own state.
 */
struct acip_transport {
  struct acip_outbound
      *outbound; ///< Per-connection plaintext admission and scheduling.
  stats_peer_t
      *stats_peer; ///< Owned statistics handle, destroyed with transport.
  const acip_transport_methods_t *methods; ///< Method table (virtual functions)
  crypto_context_t *crypto_ctx;            ///< Optional encryption context
  atomic_t packet_security_active; ///< Publishes the stable post-handshake
                                   ///< crypto owner.
  atomic_t
      send_render_dimensions; ///< Peer accepts explicit ASCII frame dimensions.
  atomic_t video_upload_target; ///< Client-side dimensions, fit and generation.
  atomic_t video_upload_encoded_generation; ///< Last queued encoded generation.
  uint64_t receive_timeout_ns;  ///< Optional TCP receive timeout override; zero
                                ///< uses the normal polling timeout
  bool prefer_visual_datagrams; ///< Select negotiated visual datagrams when
                                ///< supported.
  bool prefer_audio_datagrams;  ///< Select negotiated datagrams for audio,
                                ///< otherwise reliable delivery.
  void *impl_data;              ///< Transport-specific state
  void *user_data; ///< Application-specific context (e.g., per-client data)
};

// =============================================================================
// Transport Lifecycle
// =============================================================================

/**
 * @brief Destroy transport and free all resources
 *
 * @param transport Transport to destroy (may be NULL)
 *
 * @note Calls close() first if still connected
 * @note Frees the transport structure itself
 * @note Safe to pass NULL
 */
ASCIICHAT_API void acip_transport_destroy(acip_transport_t *transport);

// =============================================================================
// Transport Operations (convenience wrappers)
// =============================================================================

/**
 * @brief Send data through transport
 *
 * Convenience wrapper around transport->methods->send().
 *
 * @param transport Transport instance
 * @param data Data to send
 * @param len Data length
 * @return ASCIICHAT_OK on success, error code on failure
 */
ASCIICHAT_API asciichat_error_t acip_transport_sendv(acip_transport_t *transport,
                                       const socket_buffer_t *buffers,
                                       size_t count);

/** Send with explicit delivery metadata. Unsupported datagrams or deadlines
 * return ERROR_NOT_SUPPORTED and are never silently changed into reliable
 * delivery. A deadline uses time_get_ns()'s monotonic clock.
 */
ASCIICHAT_API asciichat_error_t acip_transport_sendv_ex(acip_transport_t *transport,
                                          const socket_buffer_t *buffers,
                                          size_t count,
                                          const acip_send_options_t *options);

/** A backend with no capability method reports no optional capabilities.
 * Negotiated backends can return ERROR_INVALID_STATE until negotiation
 * finishes. */
ASCIICHAT_API asciichat_error_t
acip_transport_get_capabilities(acip_transport_t *transport,
                                acip_transport_capabilities_t *out);

ASCIICHAT_API asciichat_error_t acip_transport_send(acip_transport_t *transport,
                                      const void *data, size_t len);

/**
 * @brief Receive data from transport
 *
 * Convenience wrapper around transport->methods->recv().
 *
 * @param transport Transport instance
 * @param buffer Output buffer (allocated by transport)
 * @param out_len Received data length
 * @param out_allocated_buffer Buffer to free
 * @return ASCIICHAT_OK on success, error code on failure
 */
static inline asciichat_error_t
acip_transport_recv(acip_transport_t *transport, void **buffer, size_t *out_len,
                    void **out_allocated_buffer) {
  if (!transport || !transport->methods || !transport->methods->recv) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport");
  }
  return transport->methods->recv(transport, buffer, out_len,
                                  out_allocated_buffer);
}

/**
 * @brief Close transport
 *
 * Convenience wrapper around transport->methods->close().
 *
 * @param transport Transport instance
 * @return ASCIICHAT_OK on success, error code on failure
 */
static inline asciichat_error_t
acip_transport_close(acip_transport_t *transport) {
  if (!transport || !transport->methods || !transport->methods->close) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport");
  }
#ifndef __EMSCRIPTEN__
  acip_outbound_stop(transport);
#endif
  return transport->methods->close(transport);
}

/**
 * @brief Get transport type
 *
 * @param transport Transport instance
 * @return Transport type or 0 on error
 */
static inline acip_transport_type_t
acip_transport_get_type(acip_transport_t *transport) {
  if (!transport || !transport->methods || !transport->methods->get_type) {
    return (acip_transport_type_t)0;
  }
  return transport->methods->get_type(transport);
}

/** Stop outbound admission and interrupt I/O while retaining transport and
 * callback contexts. NULL is safe; backend interruption is used when supported.
 */
static inline void acip_transport_interrupt(acip_transport_t *transport) {
#ifndef __EMSCRIPTEN__
  acip_outbound_stop(transport);
#endif
  if (transport && transport->methods && transport->methods->interrupt)
    transport->methods->interrupt(transport);
}

/**
 * @brief Get underlying socket
 *
 * @param transport Transport instance
 * @return Socket descriptor or INVALID_SOCKET_VALUE
 */
static inline socket_t acip_transport_get_socket(acip_transport_t *transport) {
  if (!transport || !transport->methods || !transport->methods->get_socket) {
    return INVALID_SOCKET_VALUE;
  }
  return transport->methods->get_socket(transport);
}

/**
 * @brief Check if transport is connected
 *
 * @param transport Transport instance
 * @return true if connected, false otherwise
 */
static inline bool acip_transport_is_connected(acip_transport_t *transport) {
  if (!transport || !transport->methods || !transport->methods->is_connected) {
    return false;
  }
  return transport->methods->is_connected(transport);
}

static inline bool
acip_transport_has_pending_data(acip_transport_t *transport) {
  if (!transport || !transport->methods ||
      !transport->methods->has_pending_data) {
    return false;
  }
  return transport->methods->has_pending_data(transport);
}

// =============================================================================
// Transport Implementations (defined in separate files)
// =============================================================================

/**
 * @brief Create TCP transport from existing socket
 *
 * @param name Debug name for tracking this transport (required, e.g.,
 * "transport_client_5")
 * @param sockfd Connected socket descriptor
 * @param crypto_ctx Optional crypto context (may be NULL)
 * @return Transport instance or NULL on error
 *
 * @note Caller retains socket ownership (transport doesn't close on destroy)
 */
ASCIICHAT_API acip_transport_t *acip_tcp_transport_create(const char *name, socket_t sockfd,
                                            crypto_context_t *crypto_ctx);

/**
 * @brief Create a TCP transport that owns its connected socket.
 * @param name Debug name for the transport
 * @param sockfd Connected socket; ownership transfers only on success
 * @param crypto_ctx Optional borrowed crypto context
 * @return Transport instance or NULL on error
 * Closing or destroying the transport closes the socket.
 */
ASCIICHAT_API acip_transport_t *acip_tcp_transport_create_owned(const char *name,
                                                  socket_t sockfd,
                                                  crypto_context_t *crypto_ctx);

/** Override the automatic kernel copy-avoidance policy for this TCP transport.
 * Large Linux encrypted sends may pin pages; other platforms fall back to
 * vectors. Copy avoidance is attempted automatically and disabled after copied
 * completions.
 */
ASCIICHAT_API asciichat_error_t acip_tcp_transport_set_zerocopy(acip_transport_t *transport,
                                                  bool enabled);

/**
 * @brief Create WebSocket client transport
 *
 * Connects to a WebSocket server at the specified URL and creates a transport
 * for sending/receiving ACIP packets over the WebSocket connection.
 *
 * @param name Debug name for tracking this transport (required, e.g.,
 * "transport_websocket_client")
 * @param url WebSocket URL (e.g., "ws://localhost:27225" or
 * "wss://example.com/path")
 * @param crypto_ctx Optional encryption context (can be NULL)
 * @return Transport instance or NULL on failure
 *
 * @note The URL must include the protocol (ws:// or wss://)
 * @note Port defaults to 80 for ws:// and 443 for wss:// if not specified
 * @note Connection is established synchronously during creation
 */
/** Wait for queued messages to reach their writable completion callback.
 * Call from a worker, never from the libwebsockets service thread. */
ASCIICHAT_API asciichat_error_t acip_websocket_transport_flush(acip_transport_t *transport,
                                                 uint64_t timeout_ns);

/** Application lifetime reference for libwebsockets TLS initialization.
 * Keep it alive across connection contexts and release it after the last user.
 */
typedef struct acip_websocket_runtime acip_websocket_runtime_t;
ASCIICHAT_API asciichat_error_t acip_websocket_runtime_create(acip_websocket_runtime_t **out);
ASCIICHAT_API void acip_websocket_runtime_destroy(acip_websocket_runtime_t **runtime);

ASCIICHAT_API acip_transport_t *
acip_websocket_client_transport_create(const char *name, const char *url,
                                       crypto_context_t *crypto_ctx);

/**
 * @brief Create WebSocket server transport from existing connection
 *
 * Wraps an already-established libwebsockets connection for server-side use.
 * Used by the WebSocket server to create transports for incoming connections.
 *
 * @param name Debug name for tracking this transport (required, e.g.,
 * "transport_client_5")
 * @param wsi Established libwebsockets connection
 * @param crypto_ctx Optional encryption context (can be NULL)
 * @return Transport instance or NULL on failure
 *
 * @note The transport does NOT take ownership of wsi - server manages lifecycle
 * @note This is for server-side only - clients use
 * acip_websocket_client_transport_create()
 */
struct lws;
ASCIICHAT_API acip_transport_t *
acip_websocket_server_transport_create(const char *name, struct lws *wsi,
                                       crypto_context_t *crypto_ctx);

/**
 * @brief Create WebRTC transport from peer connection and data channel
 *
 * @param peer_conn WebRTC peer connection handle
 * @param data_channel WebRTC data channel for ACIP packets
 * @param crypto_ctx Optional crypto context (may be NULL)
 * @return Transport instance or NULL on error
 *
 * @note The peer manager retains ownership of peer_conn and data_channel
 * @note destroy() closes the peer connection and data channel but does not free
 * their wrappers
 */
struct webrtc_peer_connection;
struct webrtc_data_channel;
ASCIICHAT_API acip_transport_t *
acip_webrtc_transport_create(struct webrtc_peer_connection *peer_conn,
                             struct webrtc_data_channel *data_channel,
                             crypto_context_t *crypto_ctx);

#ifdef __cplusplus
}
#endif

/** @} */
