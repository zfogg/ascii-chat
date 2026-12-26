/**
 * @weakgroup network
 * @{
 */

/**
 * @file
 * @ingroup network
 * @brief Internal WebSocket implementation types shared between transport.c and
 * server.c
 */

#ifndef ASCIICHAT_NETWORK_WEBSOCKET_INTERNAL_H
#define ASCIICHAT_NETWORK_WEBSOCKET_INTERNAL_H

#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/ringbuffer.h>
#include <libplatform/atomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Owned WebSocket frame queued for sending or reassembly
 * @brief Private state for one libwebsockets-backed ACIP transport
 * @brief Owned WebSocket frame queued for sending or reassembly.
 *
 * Used for both send and receive queues. Each frame may be a complete message
 * or a fragment of a larger fragmented message. The receiver checks first/final
 * flags to reassemble if needed. Used in both send_queue and recv_queue.
 */
typedef struct {
  uint8_t *data; ///< Frame data (allocated, caller must free)
  size_t len;    ///< Frame length in bytes
  uint8_t first; ///< 1 if first frame of message (or complete message)
  uint8_t final; ///< 1 if final frame of message (or complete message)
} websocket_msg_t;

/** Queue one packet, preserving its control budget through encryption and
 * ownership transfer. */
asciichat_error_t websocket_transport_send(acip_transport_t *transport,
                                           const void *data, size_t len);

// Alias for backward compatibility
typedef websocket_msg_t websocket_recv_msg_t;

/**
 * @brief Private state for one libwebsockets-backed ACIP transport.
 *
 * It owns or borrows the libwebsockets handles according to `owns_context`,
 * holds synchronized send/receive queues, tracks connection and service-thread
 * state, and retains partial-fragment and in-flight-send buffers until their
 * completion callbacks release them.
 */
typedef struct {
  struct lws *wsi; ///< libwebsockets instance (owned)
  struct lws_context
      *context;      ///< libwebsockets context (may be owned or borrowed)
  bool owns_context; ///< True if transport owns context (client), false if
                     ///< borrowed (server)
  ringbuffer_t *recv_queue; ///< Receive message queue
  ringbuffer_t *send_queue; ///< Send message queue (for server-side transports)
  mutex_t recv_mutex;       ///< Protect recv_queue operations only
  cond_t recv_cond;         ///< Signal when recv_queue messages arrive
  mutex_t send_mutex;       ///< Protect send_queue operations only
  bool is_connected;        ///< Connection state
  bool connection_failed;   ///< Connection attempt failed (for client-side
                            ///< detection)
  mutex_t state_mutex;      ///< Protect state changes
  cond_t state_cond; ///< Signal when is_connected changes (for connection wait)

  // Service thread for client-side transports
  platform_thread_t
      service_thread;   ///< Thread that services libwebsockets context
  bool service_running; ///< Owner must join the service thread before freeing
                        ///< storage

  // Partial message reassembly state (preserved across recv() calls)
  // Fixes issue where slow fragment delivery caused reassembly timeouts
  // and orphaned fragments in the queue
  uint8_t *partial_buffer;      ///< Partial message buffer being assembled
  size_t partial_size;          ///< Current size of partial buffer
  size_t partial_capacity;      ///< Capacity of partial buffer
  uint64_t reassembly_start_ns; ///< Start time of current reassembly (for
                                ///< timeout detection)
  int fragment_count;           ///< Fragment count for current reassembly
  bool reassembling;            ///< True if currently assembling a message

  size_t pending_send_bytes; ///< Includes the inflight owner until writable
                             ///< completion.
  size_t inflight_bytes;
  uint8_t
      *inflight_buffer; ///< Owned until the next writable callback or teardown.

  // Graceful shutdown flag for thread-safe destruction
  // When destroying the transport, this flag is set to true to signal all
  // threads to exit send/recv operations before mutexes are destroyed.
  atomic_t server_handler_owned;
  atomic_t server_detached;
  atomic_t is_destroying; ///< True when destruction has started

} websocket_transport_data_t;

void websocket_transport_write_pending(struct lws *wsi,
                                       websocket_transport_data_t *ws_data);

#endif // ASCIICHAT_NETWORK_WEBSOCKET_INTERNAL_H

#ifdef __cplusplus
}
#endif

/** @} */
