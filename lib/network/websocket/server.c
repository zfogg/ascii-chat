/**
 * @file
 * @ingroup network
 * @brief WebSocket server implementation
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date February 2026
 */

/**
 * @weakgroup network
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define NETWORK_WEBSOCKET_SERVER_WS_TRANSPORT_NAME_BUFFER_SIZE 64
#define NETWORK_WEBSOCKET_SERVER_SSL_ERR_BUFFER_SIZE 256
#define NETWORK_WEBSOCKET_SERVER_WS_PORT_NAME_BUFFER_SIZE 32

#include <ascii-chat/common/limits.h>
#include <ascii-chat/tui/notice.h>

#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/common/protocol_constants.h>
#include <ascii-chat/debug/named.h>
#include <ascii-chat/discovery/database.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/log/websocket.h>
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/network/websocket/server.h>
#include <ascii-chat/ringbuffer.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/version.h>
#include <crypto/tls.h>
#include <discovery-service/server.h>
#include <errno.h>
#include <libplatform/compiler.h>
#include <libplatform/cond.h>
#include <libplatform/mutex.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <libwebsockets.h>
#include <openssl/err.h>
#include <openssl/opensslv.h>
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
#include <openssl/provider.h>
#endif
#include <string.h>
#include <time.h>
#include <yyjson.h>
#ifndef _WIN32
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#ifndef R_OK
#define R_OK 4
#endif
#endif

// Shared internal types (websocket_recv_msg_t, websocket_transport_data_t)
#include <ascii-chat/network/websocket/callback_timing.h>
#include <ascii-chat/network/websocket/internal.h>

/**
 * @brief Libwebsockets callback state for one ACIP WebSocket connection
 *
 * Libwebsockets allocates one instance as the protocol's per-session user
 * data and passes it back to every callback for that socket.  It ties the
 * socket to the server and ACIP transport, records the handler thread and
 * cleanup state, and keeps the partially-written outbound message until the
 * next writable callback.  The callback counters are used to observe races
 * during connection teardown; the transport and pending-send buffer are
 * released by the WebSocket close path.
 */
typedef struct {
  websocket_server_t *server;       ///< Back-reference to server
  acip_transport_t *transport;      ///< ACIP transport for this connection
  platform_thread_t handler_thread; ///< Client handler thread
  bool handler_started;             ///< True if handler thread was started
  bool cleaning_up; ///< True if cleanup is in progress (prevents race with
                    ///< remove_client)

  // Pending message send state (for LWS_CALLBACK_SERVER_WRITEABLE)
  uint8_t *pending_send_data; ///< Current message being sent
  size_t pending_send_len;    ///< Total length of message being sent
  size_t
      pending_send_offset; ///< Current offset in message (bytes already sent)
  bool has_pending_send;   ///< True if there's an in-progress message
  atomic_t receive_callback_count; ///< RECEIVE callbacks for this connection
  atomic_t
      writeable_callback_count; ///< WRITEABLE callbacks for this connection
  /**
   */
} websocket_connection_data_t;

// Forward declaration for websocket_protocols (defined later in file)
static struct lws_protocols websocket_protocols[3];

static void websocket_configure_socket(struct lws *wsi) {
  // Optimize TCP for high-throughput large message transfer.
  // TCP delayed ACK (default ~40ms) causes the sender to stall waiting for
  // ACKs, creating ~30ms gaps between 128KB chunk deliveries for large
  // messages. TCP_QUICKACK forces immediate ACKs so the sender can push data
  // continuously (Linux only). TCP_NODELAY disables Nagle's algorithm for the
  // send path.
#ifdef __linux__
  {
    int fd = lws_get_socket_fd(wsi);
    if (fd >= 0) {
      int quickack = 1;
      if (setsockopt(fd, IPPROTO_TCP, TCP_QUICKACK, &quickack,
                     sizeof(quickack)) < 0) {
        log_warn("Failed to set TCP_QUICKACK: %s", SAFE_STRERROR(errno));
      }
      int nodelay = 1;
      if (setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay)) <
          0) {
        log_warn("Failed to set TCP_NODELAY: %s", SAFE_STRERROR(errno));
      }
      // Do NOT set SO_RCVBUF/SO_SNDBUF manually.
      // Setting SO_RCVBUF disables TCP autotuning on Linux, which locks the
      // receive buffer at the rmem_default (212KB). Without manual override,
      // the kernel can autotune up to tcp_rmem max (typically 6MB), allowing
      // the entire 921KB video frame to fit in one TCP window without flow
      // control stalls.
      int actual_rcv = 0, actual_snd = 0;
      socklen_t optlen = sizeof(int);
      getsockopt(fd, SOL_SOCKET, SO_RCVBUF, &actual_rcv, &optlen);
      getsockopt(fd, SOL_SOCKET, SO_SNDBUF, &actual_snd, &optlen);
      log_debug("[WS_SOCKET] TCP_QUICKACK=1, TCP_NODELAY=1, SO_RCVBUF=%d "
                "(autotuned), SO_SNDBUF=%d",
                actual_rcv, actual_snd);
    }
  }
#else
  (void)wsi;
#endif
}

static asciichat_error_t
websocket_establish_connection(struct lws *wsi,
                               websocket_connection_data_t *conn_data) {
  // New WebSocket connection established
  uint64_t established_ns = time_get_ns();
  log_debug("🔵🔵🔵 LWS_CALLBACK_ESTABLISHED FIRED! wsi=%p", (void *)wsi);
  log_debug("[LWS_CALLBACK_ESTABLISHED] WebSocket client connection "
            "established at timestamp=%llu",
            (unsigned long long)established_ns);

  // Get server instance from protocol user data
  const struct lws_protocols *protocol = lws_get_protocol(wsi);
  log_debug("[LWS_CALLBACK_ESTABLISHED] Got protocol: %p", (void *)protocol);
  if (!protocol || !protocol->user) {
    log_error("[LWS_CALLBACK_ESTABLISHED] FAILED: Missing protocol user data "
              "(protocol=%p, user=%p)",
              (void *)protocol, protocol ? protocol->user : NULL);
    return SET_ERRNO(ERROR_INVALID_STATE,
                     "WebSocket protocol user data is missing");
  }
  websocket_server_t *server = (websocket_server_t *)protocol->user;
  log_debug("[LWS_CALLBACK_ESTABLISHED] Got server: %p, handler: %p",
            (void *)server, (void *)server->handler);

  // Initialize connection data
  conn_data->server = server;
  conn_data->transport = NULL;
  conn_data->handler_started = false;
  conn_data->pending_send_data = NULL;
  conn_data->pending_send_len = 0;
  conn_data->pending_send_offset = 0;
  conn_data->has_pending_send = false;
  atomic_store_u64(&conn_data->receive_callback_count, 0);
  atomic_store_u64(&conn_data->writeable_callback_count, 0);

  // Get client address
  char client_ip[IP_ADDRESS_BUFFER_SIZE] = {0};
  if (!lws_get_peer_simple(wsi, client_ip, sizeof(client_ip)) ||
      client_ip[0] == '\0') {
    safe_snprintf(client_ip, sizeof(client_ip), "unknown");
    log_warn("Could not determine WebSocket client IP address");
  }

  log_info("WebSocket client connected from %s", client_ip);
  log_debug("[LWS_CALLBACK_ESTABLISHED] Client IP: %s", client_ip);

  websocket_configure_socket(wsi);

  // Create ACIP WebSocket server transport for this connection
  // Note: We pass NULL for crypto_ctx here - crypto handshake happens at ACIP
  // level
  log_debug("[LWS_CALLBACK_ESTABLISHED] Creating ACIP WebSocket transport...");
  char
      ws_transport_name[NETWORK_WEBSOCKET_SERVER_WS_TRANSPORT_NAME_BUFFER_SIZE];
  snprintf(ws_transport_name, sizeof(ws_transport_name), "server_%p",
           (void *)wsi);
  conn_data->transport =
      acip_websocket_server_transport_create(ws_transport_name, wsi, NULL);
  if (!conn_data->transport) {
    log_error("[LWS_CALLBACK_ESTABLISHED] FAILED: "
              "acip_websocket_server_transport_create returned NULL");
    return SET_ERRNO(ERROR_NETWORK,
                     "Failed to create WebSocket server transport");
  }
  log_debug("[LWS_CALLBACK_ESTABLISHED] Transport created: %p",
            (void *)conn_data->transport);

  // Create client context for handler
  websocket_client_context_t *client_ctx = SAFE_CALLOC(
      1, sizeof(websocket_client_context_t), websocket_client_context_t *);
  if (!client_ctx) {
    log_error("Failed to allocate client context");
    acip_transport_destroy(conn_data->transport);
    conn_data->transport = NULL;
    return SET_ERRNO(ERROR_MEMORY,
                     "Failed to allocate WebSocket client context");
  }

  client_ctx->transport = conn_data->transport;
  SAFE_STRNCPY(client_ctx->client_ip, client_ip, sizeof(client_ctx->client_ip));
  client_ctx->client_port = 0; // WebSocket doesn't expose client port easily
  client_ctx->user_data = server->user_data;
  // Global SSL initialization does not mean this listener uses TLS. Require
  // both listener TLS configuration and an SSL connection before skipping
  // the ACIP handshake.
  client_ctx->is_secure = server->tls_enabled && lws_is_ssl(wsi) > 0;
  client_ctx->auth_required =
      false; // Set by server handler if authentication is required

  // Queue handler to thread pool (no pthread_create from callback context)
  // The handler_pool was created at server startup with pre-allocated workers
  log_debug("🔵 ABOUT TO QUEUE HANDLER: handler=%p, ctx=%p",
            (void *)server->handler, (void *)client_ctx);
  log_debug("[LWS_CALLBACK_ESTABLISHED] Queueing handler to work pool "
            "(handler=%p, ctx=%p)...",
            (void *)server->handler, (void *)client_ctx);

  if (!server->handler_pool) {
    log_error("[LWS_CALLBACK_ESTABLISHED] FAILED: handler_pool is NULL");
    SAFE_FREE(client_ctx);
    acip_transport_destroy(conn_data->transport);
    conn_data->transport = NULL;
    return SET_ERRNO(ERROR_INVALID_STATE, "WebSocket handler pool is missing");
  }

  // Mark the handler as owning the transport before it becomes visible to a
  // worker. A peer can close immediately after the upgrade; CLOSED must not
  // destroy a transport that has already been queued for handling.
  atomic_store_bool(
      &((websocket_transport_data_t *)conn_data->transport->impl_data)
           ->server_handler_owned,
      true);
  conn_data->handler_started = true;
  asciichat_error_t queue_result =
      thread_pool_queue_work("websocket_handler_established",
                             server->handler_pool, server->handler, client_ctx);
  log_debug("🔵 thread_pool_queue_work returned: %s",
            queue_result == ASCIICHAT_OK ? "OK" : "ERROR");

  if (queue_result != ASCIICHAT_OK) {
    log_error("[LWS_CALLBACK_ESTABLISHED] FAILED: thread_pool_queue_work "
              "returned error");
    conn_data->handler_started = false;
    atomic_store_bool(
        &((websocket_transport_data_t *)conn_data->transport->impl_data)
             ->server_handler_owned,
        false);
    SAFE_FREE(client_ctx);
    acip_transport_destroy(conn_data->transport);
    conn_data->transport = NULL;
    return queue_result;
  }

  log_debug("[LWS_CALLBACK_ESTABLISHED] Handler work queued successfully");
  log_debug("★★★ ESTABLISHED CALLBACK SUCCESS - handler work queued! ★★★");
  return ASCIICHAT_OK;
}

static void websocket_close_connection(struct lws *wsi,
                                       websocket_connection_data_t *conn_data,
                                       void *in, size_t len) {
  // Connection closed
  uint64_t close_callback_start_ns = time_get_ns();
  log_debug("★★★ LWS_CALLBACK_CLOSED FIRED - WHY IS CONNECTION CLOSING? ★★★");
  log_info("WebSocket client disconnected, wsi=%p, handler_started=%d, "
           "timestamp=%llu",
           (void *)wsi, conn_data ? conn_data->handler_started : -1,
           (unsigned long long)close_callback_start_ns);

  // Try to extract close code from 'in' parameter if available
  uint16_t close_code = 0;
  if (in && len >= 2) {
    close_code = (uint16_t)(((unsigned int)((uint8_t *)in)[0] << 8U) |
                            (unsigned int)((uint8_t *)in)[1]);
    log_debug("[LWS_CALLBACK_CLOSED] Close frame received with code=%u "
              "(1000=normal, 1001=going away, 1006=abnormal, "
              "1009=message too big)",
              close_code);
  } else {
    log_info("[LWS_CALLBACK_CLOSED] No close frame (in=%p, len=%zu) - "
             "connection closed without WebSocket close handshake",
             in, len);
  }

  // Mark cleanup in progress to prevent race conditions with other threads
  // accessing transport
  if (conn_data) {
    conn_data->cleaning_up = true;
  }

  // Clean up pending send data only if not already freed
  if (conn_data && conn_data->has_pending_send &&
      conn_data->pending_send_data) {
    SAFE_FREE(conn_data->pending_send_data);
    conn_data->pending_send_data = NULL;
    conn_data->has_pending_send = false;
  }

  // Close the transport to mark it as disconnected.
  // This signals the receive thread to exit, allowing clean shutdown.
  // Guard against use-after-free: check both conn_data and transport are valid
  websocket_transport_data_t *detached = conn_data && conn_data->transport
                                             ? conn_data->transport->impl_data
                                             : NULL;
  acip_transport_t *transport_snapshot = NULL;
  if (conn_data && conn_data->transport) {
    transport_snapshot = conn_data->transport;
    conn_data->transport =
        NULL; // NULL out immediately to prevent race condition

    log_debug("[LWS_CALLBACK_CLOSED] Closing transport=%p for wsi=%p",
              (void *)transport_snapshot, (void *)wsi);
    // The handler may already be destroying the outbound queue. CLOSED owns
    // only backend notification; its storage stays alive until server_detached.
    if (transport_snapshot->methods && transport_snapshot->methods->close)
      transport_snapshot->methods->close(transport_snapshot);
  }

  if (conn_data && conn_data->handler_started) {
    // Handler is managed by thread pool - no join needed
    // The pool worker will finish handling the transport and return to the pool
    // Transport was already closed above, signaling the handler to exit
    // DO NOT destroy the transport here - the handler might still be using it!
    // The handler will free the context, and the transport will be cleaned up
    // through the client structure (remove_client handles transport cleanup)
    conn_data->handler_started = false;
    log_debug("[LWS_CALLBACK_CLOSED] Handler was queued to pool (it will "
              "cleanup when done)");
    log_debug("[LWS_CALLBACK_CLOSED] NOT destroying transport here - handler "
              "is still executing");
    transport_snapshot = NULL; // Don't destroy below
  }

  if (detached && atomic_load_bool(&detached->server_handler_owned)) {
    mutex_lock(&detached->state_mutex);
    detached->context = NULL;
    detached->wsi = NULL;
    mutex_unlock(&detached->state_mutex);
    atomic_store_bool(&detached->server_detached, true);
  }

  // Destroy the transport only if the handler is NOT running
  // (Handler manages cleanup when it's running)
  if (transport_snapshot) {
    log_debug("[LWS_CALLBACK_CLOSED] Destroying transport=%p",
              (void *)transport_snapshot);
    acip_transport_destroy(transport_snapshot);
  }

  // Ensure transport pointer is NULL
  if (conn_data) {
    conn_data->transport = NULL;
  }

  uint64_t close_callback_end_ns = time_get_ns();
  char total_duration_str[TIME_DURATION_BUFFER_SIZE];
  time_pretty(close_callback_end_ns - close_callback_start_ns, -1,
              total_duration_str, sizeof(total_duration_str));
  log_debug("[LWS_CALLBACK_CLOSED] Complete cleanup took %s",
            total_duration_str);
}

static void
websocket_send_queued_messages(struct lws *wsi,
                               websocket_connection_data_t *conn_data) {
  if (conn_data)
    atomic_fetch_add_u64(&conn_data->writeable_callback_count, 1);
  if (!conn_data || conn_data->cleaning_up || !conn_data->transport)
    return;
  uint64_t started = time_get_ns();
  websocket_transport_data_t *ws_data = conn_data->transport->impl_data;
  websocket_transport_write_pending(wsi, ws_data);
  websocket_callback_timing_record(&g_ws_callback_timing.server_writeable,
                                   started, time_get_ns());
}

static asciichat_error_t
websocket_receive_fragment(struct lws *wsi,
                           websocket_connection_data_t *conn_data, void *in,
                           size_t len) {
  // Received data from client - may be fragmented for large messages
  log_dev_every(4500 * US_PER_MS_INT,
                "LWS_CALLBACK_RECEIVE: conn_data=%p, transport=%p, len=%zu",
                (void *)conn_data,
                conn_data ? (void *)conn_data->transport : NULL, len);

  if (!conn_data) {
    log_error("LWS_CALLBACK_RECEIVE: conn_data is NULL! Need to initialize "
              "from ESTABLISHED or handle here");
    return ASCIICHAT_OK;
  }

  // Check if cleanup is in progress to avoid race condition with remove_client
  if (conn_data->cleaning_up) {
    log_debug(
        "LWS_CALLBACK_RECEIVE: Cleanup in progress, discarding received data");
    return ASCIICHAT_OK;
  }

  // Snapshot the transport pointer to avoid race condition with cleanup thread
  acip_transport_t *transport_snapshot = conn_data->transport;
  log_dev(
      "🔵 [WS_RECEIVE] conn_data=%p transport_snapshot=%p handler_started=%d",
      (void *)conn_data, (void *)transport_snapshot,
      conn_data ? conn_data->handler_started : -1);
  if (!transport_snapshot) {
    return SET_ERRNO(ERROR_INVALID_STATE, "Transport snapshot is NULL");
  }

  if (!in || len == 0) {
    return ASCIICHAT_OK;
  }

  // Check if cleanup is already in progress to avoid race condition with
  // LWS_CALLBACK_CLOSED
  if (conn_data && conn_data->cleaning_up) {
    log_debug("RECEIVE: Cleanup in progress, ignoring fragment");
    return ASCIICHAT_OK;
  }

  // Handler thread was spawned in LWS_CALLBACK_ESTABLISHED (or RECEIVE
  // fallback) (It fires for server-side connections and properly initializes
  // client_info_t)

  // Get transport data using snapshotted pointer
  websocket_transport_data_t *ws_data =
      (websocket_transport_data_t *)transport_snapshot->impl_data;
  if (!ws_data || !ws_data->recv_queue) {
    log_error("WebSocket transport has no implementation data or recv_queue "
              "(ws_data=%p, recv_queue=%p)",
              (void *)ws_data, ws_data ? (void *)ws_data->recv_queue : NULL);
    return ASCIICHAT_OK;
  }

  uint64_t callback_enter_ns =
      time_get_ns(); // Capture entry time for duration measurement
  log_debug("[WS_TIMING] callback_enter_ns captured: %llu",
            (unsigned long long)callback_enter_ns);

  bool is_first = lws_is_first_fragment(wsi);
  bool is_final = lws_is_final_fragment(wsi);
  log_debug(
      "[WS_TIMING] is_first=%d is_final=%d, about to increment callback count",
      is_first, is_final);
  log_dev("[WS_FRAG_DEBUG] === RECEIVE CALLBACK: is_first=%d is_final=%d "
          "len=%zu ===",
          is_first, is_final, len);

  atomic_fetch_add_u64(&conn_data->receive_callback_count, 1);
  log_debug("[WS_TIMING] incremented callback count");

  // OPTIMIZATION: Only enable TCP_QUICKACK on first fragment of each message.
  // Re-enabling on EVERY fragment is too expensive (syscall overhead).
  // Linux resets TCP_QUICKACK after each ACK, but we only need it for the first
  // chunk.
#ifdef __linux__
  if (is_first) {
    int fd = lws_get_socket_fd(wsi);
    if (fd >= 0) {
      int quickack = 1;
      setsockopt(fd, IPPROTO_TCP, TCP_QUICKACK, &quickack, sizeof(quickack));
    }
  }
#endif

  if (is_first) {
    // Reset fragment counters at start of new message
    atomic_store_u64(&conn_data->writeable_callback_count, 0);
    atomic_store_u64(&conn_data->receive_callback_count, 1);
  }

  // Log fragment arrival
  // Note: Timing calculation with global g_receive_first_fragment_ns is broken
  // for multi-fragment messages and will be fixed with per-connection tracking
  {
    uint64_t frag_num = atomic_load_u64(&conn_data->receive_callback_count);
    log_dev("[WS_FRAG] Fragment #%llu: %zu bytes (first=%d final=%d)",
            (unsigned long long)frag_num, len, is_first, is_final);
  }

  websocket_recv_msg_t msg;
  msg.data = buffer_alloc(NULL, len);
  if (!msg.data) {
    return SET_ERRNO(ERROR_MEMORY,
                     "Cannot admit WebSocket fragment (%zu bytes)", len);
  }

  memcpy(msg.data, in, len);
  msg.len = len;
  msg.first = is_first;
  msg.final = is_final;

  mutex_lock(&ws_data->recv_mutex);

  if (!ws_data->recv_queue) {
    log_warn("recv_queue was cleared during lock wait, dropping fragment");
    mutex_unlock(&ws_data->recv_mutex);
    buffer_release(msg.data);
    return ASCIICHAT_OK;
  }

  if (is_first) {
    size_t queue_current_size = ringbuffer_size(ws_data->recv_queue);
    size_t queue_capacity = ws_data->recv_queue->capacity;
    size_t queue_free = queue_capacity - queue_current_size;
    log_dev_every(4500 * US_PER_MS_INT,
                  "[WS_FLOW] Queue: free=%zu/%zu (used=%zu)", queue_free,
                  queue_capacity, queue_current_size);
  }

  bool success = ringbuffer_write(ws_data->recv_queue, &msg);
  if (!success) {
    // Reject the connection rather than losing part of an ordered packet.
    log_warn("[WS_FLOW] Receive queue FULL - closing connection (len=%zu, "
             "first=%d, final=%d)",
             len, is_first, is_final);
    buffer_release(msg.data);

    mutex_unlock(&ws_data->recv_mutex);
    return SET_ERRNO(ERROR_BUFFER, "WebSocket receive queue exhausted");
  }

  // Signal waiting recv() call that a fragment is available
  log_dev("[WS_DEBUG] RECEIVE: About to signal recv_cond (queue size=%zu)",
          ringbuffer_size(ws_data->recv_queue));
  cond_signal(&ws_data->recv_cond);
  mutex_unlock(&ws_data->recv_mutex);
  log_dev("[WS_DEBUG] RECEIVE: Unlocked recv_mutex");

  // Signal handler to process queued fragments via the condition variable
  // (cond_signal already called above - do not call lws_callback_on_writable
  // here as it interferes with fragmented frame processing in libwebsockets)

  log_dev(
      "[WS_FRAG] Queued fragment: %zu bytes (first=%d final=%d, "
      "total_fragments=%llu)",
      len, is_first, is_final,
      (unsigned long long)atomic_load_u64(&conn_data->receive_callback_count));

  // Record timing for this callback
  websocket_callback_timing_record(&g_ws_callback_timing.receive,
                                   callback_enter_ns,
                                   websocket_callback_timing_start());
  return ASCIICHAT_OK;
}

// Consumes the JSON document and returns whether the HTTP connection stays
// open.
static bool websocket_write_json(struct lws *wsi, yyjson_mut_doc *doc,
                                 unsigned char *buf, size_t buf_size) {
  size_t json_len = 0;
  char *json = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, &json_len);
  yyjson_mut_doc_free(doc);
  if (!json)
    return false;

  unsigned char *start = buf + LWS_PRE;
  unsigned char *p = start;
  unsigned char *end = buf + buf_size;

  if (lws_add_http_header_status(wsi, HTTP_STATUS_OK, &p, end) ||
      lws_add_http_header_by_token(wsi, WSI_TOKEN_HTTP_CONTENT_TYPE,
                                   (const unsigned char *)"application/json",
                                   16, &p, end) ||
      lws_add_http_header_content_length(wsi, (lws_filepos_t)json_len, &p,
                                         end) ||
      lws_finalize_http_header(wsi, &p, end)) {
    free(json);
    return false;
  }

  memcpy(p, json, json_len);
  p += json_len;
  free(json);

  if (lws_write(wsi, start, (size_t)(p - start), LWS_WRITE_HTTP_HEADERS) < 0)
    return false;
  if (lws_http_transaction_completed(wsi))
    return false;
  return true;
}

static bool websocket_serve_health(struct lws *wsi) {
  yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
  yyjson_mut_val *root = yyjson_mut_obj(doc);
  yyjson_mut_doc_set_root(doc, root);
  yyjson_mut_obj_add_str(doc, root, "status", "ok");
  yyjson_mut_obj_add_str(doc, root, "version", ASCII_CHAT_VERSION_FULL);
  yyjson_mut_obj_add_str(doc, root, "protocol", PROTOCOL_VERSION_STRING);

  unsigned char buf[LWS_PRE + 1024];
  return websocket_write_json(wsi, doc, buf, sizeof(buf));
}

// HTTP helpers return whether libwebsockets should keep the connection open.
static bool websocket_handle_http(struct lws *wsi, const char *path) {
  if (path && (strcmp(path, "/health") == 0 || strcmp(path, "health") == 0)) {
    return websocket_serve_health(wsi);
  }
  lws_return_http_status(wsi, HTTP_STATUS_NOT_FOUND, "Not Found");
  return !lws_http_transaction_completed(wsi);
}

static asciichat_error_t websocket_request_writable_callbacks(struct lws *wsi) {
  if (!wsi) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Cannot request WebSocket writable callbacks without a connection");
  }
  // Fired on the service thread when lws_cancel_service() is called from
  // another thread. This is how we safely convert cross-thread send requests
  // into writable callbacks. lws_callback_on_writable() is only safe from the
  // service thread context.
  //
  // lws_cancel_service() wakes the event loop, which fires this callback.
  // The `wsi` parameter may be the listening socket or any random connection,
  // so we CANNOT rely on lws_get_protocol(wsi) to get the correct protocol.
  // Instead, we MUST trigger WRITEABLE on ALL protocols that handle WebSocket
  // frames:
  // - "http" protocol (browser connects here for initial HTTP upgrade to
  // WebSocket)
  // - "acip" protocol (for ACIP over WebSocket connections)
  // Both protocols use the same callback and handle frame transmission.
  log_debug_every(1 * US_PER_SEC_INT,
                  ">>> LWS_CALLBACK_EVENT_WAIT_CANCELLED triggered - "
                  "requesting writable callbacks for all protocols");

  struct lws_context *ctx = lws_get_context(wsi);
  if (!ctx) {
    return SET_ERRNO(ERROR_INVALID_STATE,
                     "EVENT_WAIT_CANCELLED: Could not get context from wsi");
  }

  // Trigger WRITEABLE on both protocols
  for (int i = 0; i < 2; i++) {
    log_dev_every(1 * US_PER_SEC_INT,
                  ">>> EVENT_WAIT_CANCELLED: Calling "
                  "lws_callback_on_writable_all_protocol for protocol '%s'",
                  websocket_protocols[i].name);
    int result =
        lws_callback_on_writable_all_protocol(ctx, &websocket_protocols[i]);
    if (result != 0) {
      return SET_ERRNO(ERROR_NETWORK,
                       "Failed to request WebSocket writable callbacks for "
                       "protocol '%s': %d",
                       websocket_protocols[i].name, result);
    }
  }
  return ASCIICHAT_OK;
}

/**
 * @brief Libwebsockets callback state for one ACIP WebSocket connection
 * @brief libwebsockets callback for ACIP protocol
 *
 * Handles connection lifecycle events for WebSocket clients.
 */
static int websocket_server_callback(struct lws *wsi,
                                     enum lws_callback_reasons reason,
                                     void *user, void *in, size_t len) {
#ifdef LWS_WITH_TLS
  if (reason == LWS_CALLBACK_OPENSSL_LOAD_EXTRA_SERVER_VERIFY_CERTS) {
    websocket_server_t *server = lws_get_vhost_user(in);
    const websocket_server_config_t *config = server ? server->tls_setup : NULL;
    if (!config)
      return 0;
    return tls_load_server_credentials(user, config->tls_cert_path,
                                       config->tls_key_path,
                                       config->tls_key_password) == ASCIICHAT_OK
               ? 0
               : -1;
  }
#endif
  websocket_connection_data_t *conn_data = (websocket_connection_data_t *)user;
  const char *proto_name =
      lws_get_protocol(wsi) ? lws_get_protocol(wsi)->name : "NULL";

  // LOG EVERY SINGLE CALLBACK WITH PROTOCOL NAME
  log_dev("🔵 CALLBACK: reason=%d, proto=%s, wsi=%p, len=%zu", reason,
          proto_name, (void *)wsi, len);

  switch (reason) {
  case LWS_CALLBACK_ESTABLISHED:
    return websocket_establish_connection(wsi, conn_data) == ASCIICHAT_OK ? 0
                                                                          : -1;

  case LWS_CALLBACK_CLOSED:
    websocket_close_connection(wsi, conn_data, in, len);
    break;

  case LWS_CALLBACK_SERVER_WRITEABLE:
    if (conn_data && conn_data->transport &&
        !acip_transport_is_connected(conn_data->transport))
      return -1;
    websocket_send_queued_messages(wsi, conn_data);
    break;

  case LWS_CALLBACK_RECEIVE:
    return websocket_receive_fragment(wsi, conn_data, in, len) == ASCIICHAT_OK
               ? 0
               : -1;

  case LWS_CALLBACK_HTTP:
    return websocket_handle_http(wsi, (const char *)in) ? 0 : -1;

  case LWS_CALLBACK_FILTER_HTTP_CONNECTION: {
    // WebSocket upgrade handshake - allow all connections
    log_debug("[FILTER_HTTP_CONNECTION] WebSocket upgrade request (allow "
              "protocol upgrade)");
    return 0; // Allow the connection
  }

  case LWS_CALLBACK_PROTOCOL_INIT: {
    // Protocol initialization with timing instrumentation
    uint64_t callback_start_ns = websocket_callback_timing_start();
    log_debug("[PROTOCOL_INIT] Protocol initialized, proto=%s", proto_name);
    uint64_t callback_end_ns = websocket_callback_timing_start();
    websocket_callback_timing_record(&g_ws_callback_timing.protocol_init,
                                     callback_start_ns, callback_end_ns);
    break;
  }

  case LWS_CALLBACK_PROTOCOL_DESTROY: {
    // Protocol destruction with timing instrumentation
    uint64_t callback_start_ns = websocket_callback_timing_start();
    log_debug("[PROTOCOL_DESTROY] Protocol destroyed, proto=%s", proto_name);
    uint64_t callback_end_ns = websocket_callback_timing_start();
    websocket_callback_timing_record(&g_ws_callback_timing.protocol_destroy,
                                     callback_start_ns, callback_end_ns);
    break;
  }

  case LWS_CALLBACK_EVENT_WAIT_CANCELLED: {
    asciichat_errno_scope_t scope = errno_scope_begin();
    asciichat_error_t result = websocket_request_writable_callbacks(wsi);
    if (result != ASCIICHAT_OK) {
      asciichat_error_context_t error;
      if (errno_peek_since(scope, &error)) {
        log_error("WebSocket writable callback request failed: %s",
                  error.context_message);
      } else {
        log_error("WebSocket writable callback request failed: %s",
                  asciichat_error_format(NULL, result));
      }
    }
    errno_scope_end(scope, ASCIICHAT_ERRNO_HANDLED);
    return result == ASCIICHAT_OK ? 0 : -1;
  }

  default:
    break;
  }

  return 0;
}

/**
 * @brief Protocol definition for ACIP over WebSocket
 */
static struct lws_protocols websocket_protocols[3] = {
    {
        "http", // Default HTTP protocol (for WebSocket upgrade)
        websocket_server_callback, // Use same callback for all protocols
        sizeof(websocket_connection_data_t), // Per-session data size
        524288, // RX buffer size (512KB for video frames)
        0,      // ID (auto-assigned)
        NULL,   // User pointer (set to server instance)
        524288  // TX packet size (512KB for video frames)
    },
    {
        "acip", // ACIP WebSocket subprotocol (after HTTP upgrade)
        websocket_server_callback,           // Callback function
        sizeof(websocket_connection_data_t), // Per-session data size
        524288, // RX buffer size (512KB for video frames)
        0,      // ID (auto-assigned)
        NULL,   // User pointer (set to server instance)
        524288  // TX packet size (512KB for video frames)
    },
    {NULL, NULL, 0, 0, 0, NULL, 0} // Terminator
};

/**
 * @brief WebSocket extensions - permessage-deflate compression (RFC 7692)
 *
 * Enables permessage-deflate compression for WebSocket messages.
 * Browsers negotiate this automatically during handshake.
 *
 * Performance benefits:
 * - Compresses raw RGB video frames (~921KB) to ~50-100KB (10:1+ ratio)
 * - Reduces multi-fragment receive stalls
 * - Improves throughput by reducing TCP round-trips
 */
/**
 * @brief Keep-alive policy for WebSocket connections
 *
 * Configures libwebsockets to send PING frames during idle periods to maintain
 * connections during long handshakes or quiet periods with no application data.
 *
 * - secs_since_valid_ping: Send a PING after 30 seconds of idle
 * - secs_since_valid_hangup: Close connection if no PONG after 60 seconds total
 * idle
 *
 * This prevents lws from closing the connection during the crypto handshake.
 * Without this, connections close at the default HTTP keepalive timeout (5
 * seconds), which is too short for crypto negotiation.
 */
static const lws_retry_bo_t keep_alive_policy = {
    .secs_since_valid_ping = 30,   // Send PING after 30s idle
    .secs_since_valid_hangup = 60, // Allow 30s for the peer to respond
};

asciichat_error_t
websocket_server_init(websocket_server_t *server,
                      const websocket_server_config_t *config) {
  if (!server || !config || !config->client_handler) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  memset(server, 0, sizeof(*server));
  server->handler = config->client_handler;
  server->user_data = config->user_data;
  server->port = config->port;
  atomic_store_bool(&server->running, true);

  // Store server pointer in protocol user data so callbacks can access it
  websocket_protocols[0].user = server; // http protocol
  websocket_protocols[1].user = server; // acip protocol

  // Enable libwebsockets logging through centralized logging system
  lws_log_init_server();

  // HTTP mount for /health endpoint (required for LWS_CALLBACK_HTTP to fire)
  static const struct lws_http_mount health_mount = {
      .mount_next = NULL,
      .mountpoint = "/",
      .mountpoint_len = 1,
      .origin = "http",
      .def = NULL,
      .protocol = "http",
      .origin_protocol = LWSMPRO_CALLBACK,
  };

  // Configure libwebsockets context
  struct lws_context_creation_info info = {0};
  info.port = config->port;
  info.user = server;
  info.iface = config->bind_address;
  info.protocols = websocket_protocols;
  info.mounts = &health_mount;
  info.gid = (gid_t)-1; // Cast to avoid undefined behavior with unsigned type
  info.uid = (uid_t)-1; // Cast to avoid undefined behavior with unsigned type
  info.options =
      LWS_SERVER_OPTION_DO_SSL_GLOBAL_INIT; // Initialize SSL/TLS support
                                            // (required for server binding)
  info.extensions =
      NULL; // Disable permessage-deflate - causing connection issues
  info.retry_and_idle_policy =
      &keep_alive_policy; // Configure keep-alive to prevent idle disconnects
                          // during handshake

  // Configure TLS/WSS support if certificates are provided (check for non-empty
  // strings)
  if (config->tls_cert_path && config->tls_cert_path[0] != '\0' &&
      config->tls_key_path && config->tls_key_path[0] != '\0') {
#ifdef LWS_WITH_TLS
    info.options |= LWS_SERVER_OPTION_CREATE_VHOST_SSL_CTX;
    server->tls_setup = config;
    server->tls_enabled = true;
    log_info("WebSocket server configured for WSS (TLS)");
#else
    log_warn("WebSocket server: TLS support not compiled in libwebsockets; WSS "
             "unavailable");
#endif
  } else if ((config->tls_cert_path && config->tls_cert_path[0] != '\0') ||
             (config->tls_key_path && config->tls_key_path[0] != '\0')) {
    NOTICE(DANGER, "WEBSOCKET TLS DISABLED",
           "WebSocket server: Both TLS certificate and key must be provided "
           "for WSS; using plain WS");
  }

  // Increase per-thread service buffer to prevent fragmentation of large
  // messages Default is 4KB, causing large frames to fragment into many chunks
  // Video frames are 921KB, so increase to 2MB to handle them without
  // fragmentation
  info.pt_serv_buf_size = 2 * 1024 * 1024; // 2MB per-thread service buffer

  // Disable ALL default timeouts and keep-alive mechanisms
  // Use only the explicit retry_and_idle_policy we set above (30/35 seconds)
  info.ka_time =
      0; // Disable TCP keep-alive probes (use WebSocket pings instead)
  info.ka_probes = 0;         // Disable TCP probes
  info.ka_interval = 0;       // Disable TCP probe intervals
  info.keepalive_timeout = 0; // Disable HTTP keep-alive timeout entirely

  // Explicitly set a very large idle timeout to prevent early disconnection
  // Without this, libwebsockets defaults to 5 seconds for HTTP connections
  // Set to effectively infinite (100 hours) since we use retry_and_idle_policy
  // instead
  info.timeout_secs = 360000; // 100 hours - effectively disabled

  // Create libwebsockets context
  // Clear any stale OpenSSL errors and ensure the default provider is loaded
  // (RNP's OpenSSL 3/4 backend loads and unloads the process-global "default"
  // provider on rnp_ffi_destroy(), which disables automatic fallback loading
  // for subsequent OpenSSL callers like libwebsockets).
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
  if (!OSSL_PROVIDER_available(NULL, "default")) {
    (void)OSSL_PROVIDER_load(NULL, "default");
  }
#endif
  ERR_clear_error();
  // Log diagnostic info before attempting creation
  log_debug("lws_create_context: port=%u, protocols=%p, options=0x%x",
            info.port, (void *)info.protocols, info.options);

  server->context = lws_create_context(&info);
  server->tls_setup = NULL;
  if (!server->context) {
    // Capture any OpenSSL errors that may have occurred during context creation
    unsigned long ssl_err = 0;
    char ssl_err_str[NETWORK_WEBSOCKET_SERVER_SSL_ERR_BUFFER_SIZE] =
        "no OpenSSL errors in queue";

    // Extract all errors from OpenSSL error queue
    while ((ssl_err = ERR_get_error()) != 0) {
      ERR_error_string_n(ssl_err, ssl_err_str, sizeof(ssl_err_str));
      log_error("OpenSSL error: %lu: %s", ssl_err, ssl_err_str);
    }

    return SET_ERRNO(
        ERROR_NETWORK_BIND,
        "Failed to create libwebsockets context (last OpenSSL error: %s)",
        ssl_err_str);
  }

  // Each connection owns a handler until disconnect; provide a worker for every
  // participant.
  server->handler_pool = thread_pool_create_with_workers(
      "websocket_handlers", MAX_SESSION_PARTICIPANTS);

  if (!server->handler_pool) {
    lws_context_destroy(server->context);
    server->context = NULL;
    return SET_ERRNO(ERROR_THREAD,
                     "Failed to create WebSocket handler thread pool");
  }

  /* Register WebSocket server with named registry */
  char ws_port_name[NETWORK_WEBSOCKET_SERVER_WS_PORT_NAME_BUFFER_SIZE];
  snprintf(ws_port_name, sizeof(ws_port_name), "ws:%d", server->port);
  NAMED_REGISTER(server, ws_port_name, "websocket_server", "0x%tx", NULL);

  /* Register server's sync primitives with hierarchical naming */
  NAMED_REGISTER_ATOMIC(&server->running, "is_running",
                        (uintptr_t)(const void *)(server));

  /* Register WebSocket context as child of server */
  NAMED_REGISTER_WEBSOCKET(server->context, "context",
                           (uintptr_t)(const void *)(server));

  log_info("WebSocket server initialized on port %d with static file serving",
           config->port);
  return ASCIICHAT_OK;
}

asciichat_error_t websocket_server_run(websocket_server_t *server) {
  if (!server || !server->context) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid server");
  }

  log_info("WebSocket server starting event loop on port %d", server->port);

  // Run libwebsockets event loop
  uint64_t last_service_ns = 0;
  int service_call_count = 0;
  while (atomic_load_bool(&server->running)) {
    // Service libwebsockets with 16ms timeout to match 60 FPS frame rate.
    // This provides frequent event processing (~60 callback invocations per
    // second) so that WebSocket frames queued by the render loop are sent
    // promptly, matching TCP performance. All client connections share this
    // single server context, so a single lws_service() call services fragments
    // and events for all clients simultaneously.
    uint64_t service_start_ns = time_get_ns();
    if (last_service_ns &&
        service_start_ns - last_service_ns > 30 * US_PER_MS_INT) {
      // > 30ms gap between service calls
      double gap_ms = (double)(service_start_ns - last_service_ns) / 1e6;
      log_debug_every(US_PER_SEC_INT,
                      "[LWS_SERVICE_GAP] %.1fms gap between lws_service calls",
                      gap_ms);
    }
    service_call_count++;
    log_debug_every(500 * US_PER_MS_INT, "[LWS_SERVICE] Call #%d, context=%s",
                    service_call_count,
                    NAMED_DESCRIBE(server->context, "websocket_server"));
    int result = lws_service(server->context, 1);
    if (result < 0) {
      log_error("libwebsockets service error: %d", result);
      break;
    }
  }

  log_info("WebSocket server event loop exited (context will be destroyed by "
           "main thread after handler threads complete)");
  return ASCIICHAT_OK;
}

void websocket_server_cancel_service(websocket_server_t *server) {
  if (server && server->context) {
    lws_cancel_service(server->context);
  }
}

void websocket_server_destroy(websocket_server_t *server) {
  if (!server) {
    return;
  }

  atomic_store_bool(&server->running, false);

  // Cancel any pending libwebsockets service calls to interrupt blocking
  // lws_service() This prevents the event loop from getting stuck in
  // lws_service()
  if (server->context) {
    log_debug("Cancelling libwebsockets service");
    lws_cancel_service(server->context);
  }

  // Unregister atomic fields
  NAMED_UNREGISTER(&server->running);

  if (server->context) {
    NAMED_UNREGISTER(server->context);
    lws_context_destroy(server->context);
    server->context = NULL;
  }
  if (server->handler_pool) {
    thread_pool_destroy(server->handler_pool);
    server->handler_pool = NULL;
  }

  log_debug("WebSocket server destroyed");
}

/** @} */
