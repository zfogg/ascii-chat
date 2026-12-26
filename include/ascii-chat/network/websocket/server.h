/**
 * @weakgroup network
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup network
 * @brief WebSocket server for accepting browser client connections
 *
 * Provides a WebSocket server implementation using libwebsockets to accept
 * connections from browser-based WASM clients alongside the TCP server.
 *
 * This module mirrors the tcp_server API to provide consistent server-side
 * connection handling regardless of transport type.
 *
 * ## Usage Pattern
 *
 * 1. Configure server with websocket_server_config_t
 * 2. Call websocket_server_init() to create libwebsockets context
 * 3. Call websocket_server_run() to start event loop (blocks)
 * 4. Signal shutdown by setting running flag to false
 * 5. Call websocket_server_destroy() to clean up
 *
 * ## Example
 *
 * ```c
 * // Define client handler (same as TCP)
 * void *my_client_handler(void *arg) {
 *     websocket_client_context_t *ctx = (websocket_client_context_t *)arg;
 *     // Process client connection via transport
 *     acip_transport_destroy(ctx->transport);
 *     SAFE_FREE(ctx);
 *     return NULL;
 * }
 *
 * // Configure and run server
 * websocket_server_config_t config = {
 *     .port = 27224,
 *     .client_handler = my_client_handler,
 *     .user_data = NULL
 * };
 *
 * websocket_server_t server;
 * if (websocket_server_init(&server, &config) == ASCIICHAT_OK) {
 *     websocket_server_run(&server);
 *     websocket_server_destroy(&server);
 * }
 * ```
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date February 2026
 */

#include "../../common.h"
#include "../../thread_pool.h"
#include <ascii-chat/common/limits.h>
#include <libplatform/atomic.h>
#include <libwebsockets.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Forward declarations
typedef struct websocket_server websocket_server_t;
typedef struct acip_transport acip_transport_t;
typedef struct thread_pool thread_pool_t;

/**
 * @brief Connection-specific values handed to a WebSocket client worker
 * @brief Runtime state for the WebSocket listener and its client-handler pool
 * @brief Client handler function type
 *
 * Called when a new WebSocket client connects.
 * The handler receives a fully initialized transport ready for ACIP packets.
 *
 * @param arg websocket_client_context_t* containing connection info
 * @return Thread exit value (ignored)
 */
typedef void *(*websocket_client_handler_fn)(void *arg);

/**
 * @brief Listener settings and callbacks used to create a WebSocket server
 * @brief Connection-specific values handed to a WebSocket client worker.
 *
 * The context identifies the ACIP transport and peer address, records whether
 * TLS and authentication apply, and carries the server's borrowed user data.
 *
 * Contains all information needed to handle a WebSocket client connection.
 */
typedef struct {
  acip_transport_t *transport;            ///< ACIP transport for this client
  char client_ip[IP_ADDRESS_BUFFER_SIZE]; ///< Client IP address (for
                                          ///< logging/rate limiting)
  int client_port;                        ///< Client port
  void *user_data;    ///< User-provided data from server config
  bool is_secure;     ///< True if connection is using TLS (wss://)
  bool auth_required; ///< True if client authentication is required
} websocket_client_context_t;

/**
 * @brief Listener settings and callbacks used to create a WebSocket server.
 */
typedef struct {
  int port;                 ///< Port to listen on
  const char *bind_address; ///< Numeric local address to listen on (never a
                            ///< wildcard by default)
  websocket_client_handler_fn client_handler; ///< Handler for new connections
  void *user_data;                            ///< User data passed to handlers
  const char
      *tls_cert_path; ///< TLS certificate PEM or path (optional, for wss://)
  const char
      *tls_key_path; ///< TLS private key PEM or path (optional, for wss://)
  const char *tls_key_password; ///< Optional password for the TLS private key
} websocket_server_config_t;

/**
 * @brief Runtime state for the WebSocket listener and its client-handler pool.
 */
struct websocket_server {
  struct lws_context *context;         ///< libwebsockets context
  websocket_client_handler_fn handler; ///< Client handler function
  void *user_data;                     ///< User data for handlers
  atomic_t running;                    ///< Server running flag
  int port;                            ///< Listening port
  bool tls_enabled; ///< True when this listener is configured with TLS
                    ///< credentials
  const websocket_server_config_t
      *tls_setup;                   ///< Borrowed during context creation
  struct thread_pool *handler_pool; ///< Thread pool for queueing handler work
};

/**
 * @brief Initialize WebSocket server
 *
 * Creates libwebsockets context and prepares for accepting connections.
 *
 * @param server Server instance to initialize
 * @param config Server configuration
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t
websocket_server_init(websocket_server_t *server,
                      const websocket_server_config_t *config);

/**
 * @brief Run WebSocket server event loop
 *
 * Blocks until server is signaled to stop via running flag.
 *
 * @param server Server instance
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t websocket_server_run(websocket_server_t *server);

/**
 * @brief Destroy WebSocket server and free resources
 *
 * @param server Server instance to destroy
 */
void websocket_server_destroy(websocket_server_t *server);

/**
 * @brief Wake the WebSocket server event loop immediately
 *
 * Thread-safe. Wakes lws_service() from its timeout wait, allowing the
 * event loop to check the running flag without waiting for the full
 * service timeout (50ms).
 *
 * @param server Server instance (must have a valid context)
 */
void websocket_server_cancel_service(websocket_server_t *server);

#ifdef __cplusplus
}
#endif

/** @} */
