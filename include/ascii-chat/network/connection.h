/**
 * @weakgroup network
 * @{
 */

/**
 * @file
 * @ingroup network
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/crypto/handshake/common.h>
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/network/connection_endpoint.h>
#include <ascii-chat/network/packet/packet.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct network_connection network_connection_t;
typedef struct network_server network_server_t;
typedef struct quic_endpoint quic_endpoint_t;

typedef enum {
  NETWORK_NEGOTIATING,
  NETWORK_READY,
  NETWORK_CLOSING,
  NETWORK_CLOSED,
} network_connection_state_t;

/** All hooks run serially for a connection, outside backend event loops.
 * @brief Callbacks and operations used by network connection callbacks.
 * Packet payloads are borrowed until return. closing stops application
 * producers; closed releases application state after the transport and
 * callbacks have drained. An open failure still receives closing/closed,
 * including partial application init.
 */
typedef struct {
  asciichat_error_t (*open)(network_connection_t *, void *);
  asciichat_error_t (*packet)(network_connection_t *, packet_type_t,
                              const void *, size_t, void *);
  asciichat_error_t (*closing)(network_connection_t *, void *);
  void (*closed)(network_connection_t *, void *);
} network_connection_callbacks_t;

typedef struct {
  int port;
  const char *ipv4_address, *ipv6_address;
  bool bind_ipv4, bind_ipv6;
  bool websocket_enabled;
  int websocket_port;
  const char *tls_cert_path, *tls_key_path;
  network_connection_callbacks_t callbacks;
  void *user_data;
  void (*tick)(void *);
  void *tick_context;
  size_t max_connections, max_payload;
  uint64_t handshake_timeout_ms, partial_timeout_ms, idle_timeout_ms;
  /** Optional borrowed native QUIC listener. It must outlive server shutdown.
   */
  quic_endpoint_t *quic_endpoint;
  /** Optional borrowed HTTP/3 WebTransport listener. */
  quic_endpoint_t *webtransport_endpoint;
  const char *tls_key_password;
} network_server_config_t;

asciichat_error_t network_server_create(const network_server_config_t *,
                                        network_server_t **);
asciichat_error_t network_server_start(network_server_t *);
asciichat_error_t network_server_run(network_server_t *);
/** Atomic-only request, including from a native signal handler. */
ASCIICHAT_API void network_server_request_stop(network_server_t *);
/** Call after run returns (join its owner when running on another thread).
 * Drains backend workers and connections, retaining dependencies on failure. */
asciichat_error_t network_server_stop(network_server_t *);
void network_server_destroy(network_server_t **);
size_t network_server_connection_count(network_server_t *);
bool network_server_websocket_enabled(network_server_t *);
ASCIICHAT_API const network_server_config_t *
network_server_config(network_server_t *);

/** Adopt an authenticated peer transport on success; the caller retains it on
 * failure. */
ASCIICHAT_API asciichat_error_t network_server_adopt(network_server_t *,
                                                     acip_transport_t *,
                                                     const char *peer,
                                                     bool secure);
/** Adopt a connected transport before application authentication. The caller
 * retains it on failure; on success the server owns it and drives negotiation.
 */
asciichat_error_t network_server_adopt_negotiating(network_server_t *,
                                                   acip_transport_t *,
                                                   const char *peer,
                                                   bool secure);

/** Iteration pins connections and application state, without holding registry
 * locks across callbacks or sends. The callback must not wait for server
 * shutdown.
 */
typedef void (*network_connection_visit_fn)(network_connection_t *, void *);
ASCIICHAT_API void network_server_foreach(network_server_t *,
                                          network_connection_visit_fn, void *);

ASCIICHAT_API acip_transport_t *
network_connection_transport(network_connection_t *);
ASCIICHAT_API void *network_connection_context(network_connection_t *);
ASCIICHAT_API void network_connection_set_context(network_connection_t *,
                                                  void *);
ASCIICHAT_API const char *network_connection_peer(network_connection_t *);
ASCIICHAT_API bool network_connection_secure(network_connection_t *);
ASCIICHAT_API network_connection_state_t
network_connection_state(network_connection_t *);
ASCIICHAT_API void network_connection_ready(network_connection_t *);
ASCIICHAT_API void network_connection_request_stop(network_connection_t *);

/** Security storage follows connection ownership, including a retained
 * fallback. */
ASCIICHAT_API crypto_handshake_context_t *
network_connection_handshake(network_connection_t *);
ASCIICHAT_API asciichat_error_t network_connection_prepare_security(
    network_connection_t *, bool server, const char *password);
/** Wrap an already authenticated transport in the same ownership contract. */
asciichat_error_t network_connection_adopt(acip_transport_t *,
                                           network_connection_t **);
/** Wrap a connected transport before application negotiation. Ownership
 * transfers only on success. The caller drives negotiation before run(). */
asciichat_error_t network_connection_adopt_negotiating(acip_transport_t *,
                                                       const char *peer,
                                                       bool secure,
                                                       network_connection_t **);

/** Shared outbound establishment. Native TCP is adopted into the event backend;
 * @brief For network connect config, this is the live record that ties
 * `timeout_ms`, `callback_data`, `tls_ca_file`, `quic_visual_datagrams`
 * together. The owning code creates it, updates it while work is active, and
 * releases its handles and pointed-to storage before freeing the record.
 * WebSocket establishes its library-managed transport. Returns one owned
 * object.
 */
/**
 * @brief For network server config, this is the live record that ties `port`,
 * `ipv4_address`, `ipv6_address`, `bind_ipv4` together. The owning code creates
 * it, updates it while work is active, and releases its handles and pointed-to
 * storage before freeing the record.
 */
typedef struct {
  uint32_t timeout_ms;
  bool (*should_exit_callback)(void *);
  void *callback_data;
  const char *tls_ca_file;    /**< Optional trust anchors for secure network
                                 connections. */
  bool quic_visual_datagrams; /**< Prefer negotiated visual datagrams. */
  bool quic_audio_datagrams;  /**< Prefer datagrams for audio when supported by
                                 the peer. */
} network_connect_config_t;

/** A NULL config uses backend defaults and the application's exit callback.
 * A supplied config preserves its timeout, including zero, and also checks its
 * cancellation callback before dialing and while waiting for establishment. */
asciichat_error_t network_connection_open(const char *name, const char *address,
                                          uint16_t default_port,
                                          const network_connect_config_t *,
                                          network_connection_t **,
                                          connection_endpoint_t *);
ASCIICHAT_API void network_connection_destroy(network_connection_t **);

ASCIICHAT_API uint8_t network_connection_crypto_mode(network_connection_t *);

/** Execute an outbound connection on its controlling worker. The owner joins
 * that worker before destroy; this call retains all resources on return.
 */
ASCIICHAT_API asciichat_error_t network_connection_run(
    network_connection_t *, const network_connection_callbacks_t *, void *);
/** Run with an absolute time_get_ns() deadline. Zero leaves the run unbounded.
 */
asciichat_error_t
network_connection_run_until(network_connection_t *,
                             const network_connection_callbacks_t *, void *,
                             uint64_t deadline_ns);

#ifdef __cplusplus
}
#endif

/** @} */
