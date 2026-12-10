/**
 * @file
 * @ingroup network
 */

/**
 * @weakgroup network
 * @{
 */

#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/network/acip/backpressure.h>
#include <ascii-chat/network/acip/prepare.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/network/packet/decoder.h>
#include <ascii-chat/network/packet/packet.h>
#include <ascii-chat/network/tcp/async.h>
#include <ascii-chat/ringbuffer.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/overflow.h>

#include <ascii-chat/util/time.h>
#include <libplatform/cond.h>

/**
 */
typedef struct async_packet {
  struct async_packet *next;
  void *data;
  size_t size;
  bool pooled;
} async_packet_t;

#define ASYNC_RECEIVE_POOL_CAPACITY (256u * 1024u)
#define ASYNC_RECEIVE_POOL_SIZE 64u

typedef struct {
  platform_event_stream_t *stream;
  mutex_t mutex;
  mutex_t receive_mutex;
  atomic_t closed;
  platform_event_loop_t *loop;
  platform_thread_t thread;
  bool thread_started;
  bool queued_receive;
  acip_transport_t *destroy_on_close;
  cond_t received;
  bool receive_lock_held;
  cond_t writable;
  packet_decoder_t decoder;
  ringbuffer_t *receive_queue;
  ringbuffer_t *receive_free;
  async_packet_t *head, *tail;
  async_packet_t *recycled;
  async_packet_t *held;
  size_t recycled_count;
  atomic_t received_bytes;
  atomic_t received_count;
  buffer_workspace_t ciphertext;
  atomic_t queued_wire_bytes;
  bool packet_received;
  atomic_t interrupted;
  /**
   * @brief The useful part of async packet is in `next`, `data`, `size`:
   * together they describe what is pending, who owns it, and how much data is
   * valid. Keep the object with its parent operation and use the parent cleanup
   * path.
   * @brief When code needs to work with async tcp, it keeps `stream`, `mutex`
   * here instead of scattering it across globals. Initialization establishes
   * the handles and sizes; teardown must release any allocation, lock, thread,
   * or callback context recorded in those fields.
   */
} async_tcp_t;

static void recycle_packet(async_tcp_t *tcp, async_packet_t *packet) {
  packet->data = NULL;
  packet->size = 0;
  packet->pooled = false;
  mutex_lock(&tcp->mutex);
  packet->next = tcp->recycled;
  tcp->recycled = packet;
  mutex_unlock(&tcp->mutex);
}

static void return_receive_buffer(async_tcp_t *tcp, void *data) {
  if (!ringbuffer_write(tcp->receive_free, &data))
    buffer_release(data);
}

static asciichat_error_t async_sendv(acip_transport_t *transport,
                                     const socket_buffer_t *buffers,
                                     size_t count) {
  async_tcp_t *tcp = transport->impl_data;
  /* The outbound worker is the sole writer, but the close callback can clear
   * tcp->stream and destroy its event stream concurrently. Keep the lifetime
   * guard through the write so the stream cannot disappear between the state
   * check and platform_event_stream_write(). */
  mutex_lock(&tcp->mutex);
  platform_event_stream_t *stream = tcp->stream;
  if (!stream || atomic_load_bool(&tcp->closed) ||
      atomic_load_bool(&tcp->interrupted)) {
    mutex_unlock(&tcp->mutex);
    return SET_ERRNO(ERROR_NETWORK, "Async transport closed");
  }
  acip_packet_plan_t plan;
  asciichat_error_t result =
      acip_packet_plan(transport->crypto_ctx, buffers, count, &plan);
  if (result != ASCIICHAT_OK) {
    mutex_unlock(&tcp->mutex);
    return result;
  }
  if (!plan.encrypt) {
    result = platform_event_stream_write(stream, buffers, count, NULL, NULL);
  } else {
    if (buffer_workspace_reserve(&tcp->ciphertext, plan.domain,
                                 plan.ciphertext_capacity) != ASCIICHAT_OK) {
      mutex_unlock(&tcp->mutex);
      return SET_ERRNO(ERROR_MEMORY, "Cannot allocate async ciphertext");
    }
    uint8_t *ciphertext = tcp->ciphertext.data;
    size_t length = 0;
    packet_header_t outer;
    result = acip_packet_encrypt(transport->crypto_ctx, &plan, plan.domain,
                                 ciphertext, plan.ciphertext_capacity, &outer,
                                 &length);
    if (result == ERROR_MEMORY) {
      mutex_unlock(&tcp->mutex);
      return result;
    }
    if (result == ASCIICHAT_OK) {
      socket_buffer_t wire[] = {{&outer, sizeof(outer)}, {ciphertext, length}};
      // The event stream copies the vectors before returning.
      result = platform_event_stream_write(stream, wire, 2, NULL, NULL);
    }
  }
  if (result != ASCIICHAT_OK) {
    // Encryption sequence may already have advanced. Never continue this
    // stream.
    atomic_store_bool(&tcp->closed, true);
    platform_event_stream_request_close(tcp->stream, result);
    if (result != ERROR_CRYPTO)
      result = SET_ERRNO(ERROR_NETWORK, "Async packet transmission failed");
  }
  mutex_unlock(&tcp->mutex);
  return result;
}

static asciichat_error_t async_send(acip_transport_t *transport,
                                    const void *data, size_t length) {
  socket_buffer_t buffer = {data, length};
  return async_sendv(transport, &buffer, 1);
}

static asciichat_error_t async_recv(acip_transport_t *transport, void **data,
                                    size_t *length, void **allocation) {
  async_tcp_t *tcp = transport->impl_data;
  if (!tcp->queued_receive || !data || !length || !allocation)
    return SET_ERRNO(ERROR_INVALID_STATE,
                     "Async server receives through packet callbacks");
  *data = *allocation = NULL;
  *length = 0;
  /* A pooled buffer retains one transport-owned reference while the caller
   * holds the shared reference returned below. Recycle it only after the
   * caller has released that reference, without taking the buffer-domain lock.
   */
  async_packet_t **held_link = &tcp->held;
  while (*held_link) {
    async_packet_t *held = *held_link;
    if (!buffer_is_unique(held->data)) {
      held_link = &held->next;
      continue;
    }
    *held_link = held->next;
    return_receive_buffer(tcp, held->data);
    recycle_packet(tcp, held);
  }
  uint64_t start = time_get_ns();
  uint64_t timeout = transport->receive_timeout_ns
                         ? transport->receive_timeout_ns
                         : NS_PER_SEC_INT;
  if (!tcp->receive_lock_held) {
    mutex_lock(&tcp->receive_mutex);
    tcp->receive_lock_held = true;
  }
  while (atomic_load_u64(&tcp->received_count) == 0 &&
         !atomic_load_bool(&tcp->closed)) {
    if (atomic_load_bool(&tcp->interrupted)) {
      platform_event_stream_request_close(tcp->stream, ERROR_NETWORK);
      mutex_unlock(&tcp->receive_mutex);
      tcp->receive_lock_held = false;
      return SET_ERRNO(ERROR_NETWORK, "Async receive interrupted");
    }
    uint64_t elapsed = time_get_ns() - start;
    if (elapsed >= timeout) {
      mutex_unlock(&tcp->receive_mutex);
      tcp->receive_lock_held = false;
      // Short receive deadlines drive polling; the enclosing operation owns its
      // final timeout.
      bool previous = errno_notifications_suppress(true);
      asciichat_error_t result =
          SET_ERRNO(ERROR_NETWORK_TIMEOUT, "Async receive deadline expired");
      errno_notifications_suppress(previous);
      return result;
    }
    uint64_t wait = timeout - elapsed;
    if (wait > 50 * NS_PER_MS_INT)
      wait = 50 * NS_PER_MS_INT;
    cond_timedwait(&tcp->received, &tcp->receive_mutex, wait);
  }
  async_packet_t *packet = NULL;
  if (!ringbuffer_read(tcp->receive_queue, &packet) || !packet) {
    mutex_unlock(&tcp->receive_mutex);
    tcp->receive_lock_held = false;
    return SET_ERRNO(ERROR_NETWORK, "Async peer disconnected");
  }
  atomic_fetch_sub_u64(&tcp->received_bytes, packet->size);
  atomic_fetch_sub_u64(&tcp->received_count, 1);
  packet_header_t header;
  memcpy(&header, packet->data, sizeof(header));
  packet_envelope_t envelope = {.type = NET_TO_HOST_U16(header.type),
                                .data =
                                    (uint8_t *)packet->data + sizeof(header),
                                .len = packet->size - sizeof(header),
                                .allocated_buffer = packet->data,
                                .allocated_size = packet->size};
  asciichat_error_t result = ASCIICHAT_OK;
  if (envelope.type == PACKET_TYPE_ENCRYPTED) {
    // Decryption releases the envelope's ciphertext reference on success.
    // Keep the receive pool's reference until that ciphertext can be reused.
    bool retained = packet->pooled && buffer_share(packet->data);
    result = packet->pooled && !retained
                 ? ERROR_INVALID_STATE
                 : packet_decrypt_envelope(&envelope, transport->crypto_ctx);
    if (retained) {
      if (envelope.allocated_buffer == packet->data) {
        buffer_unref(packet->data);
      } else {
        return_receive_buffer(tcp, packet->data);
        packet->data = envelope.allocated_buffer;
        packet->pooled = false;
      }
    }
    if (result == ASCIICHAT_OK) {
      memcpy(&header, envelope.allocated_buffer, sizeof(header));
      if (NET_TO_HOST_U64(header.magic) != PACKET_MAGIC ||
          (envelope.len && asciichat_crc32(envelope.data, envelope.len) !=
                               NET_TO_HOST_U32(header.crc32)))
        result =
            SET_ERRNO(ERROR_NETWORK_PROTOCOL, "Invalid decrypted async packet");
    }
  } else if (transport->crypto_ctx && transport->crypto_ctx->encrypt_data &&
             (transport->crypto_ctx->handshake_complete ||
              !packet_is_initial_handshake_type(envelope.type))) {
    result = SET_ERRNO(ERROR_CRYPTO, "Unexpected plaintext packet");
  }
  if (result != ASCIICHAT_OK || envelope.consumed) {
    if (packet->pooled)
      return_receive_buffer(tcp, packet->data);
    else
      buffer_release(envelope.allocated_buffer);
    recycle_packet(tcp, packet);
    if (result == ASCIICHAT_OK)
      return ERROR_NETWORK_INCOMPLETE;
    mutex_unlock(&tcp->receive_mutex);
    tcp->receive_lock_held = false;
    mutex_lock(&tcp->mutex);
    platform_event_stream_request_close(tcp->stream, result);
    mutex_unlock(&tcp->mutex);
    return result;
  }
  if (packet->pooled) {
    if (!buffer_share(envelope.allocated_buffer)) {
      return_receive_buffer(tcp, packet->data);
      recycle_packet(tcp, packet);
      mutex_unlock(&tcp->receive_mutex);
      tcp->receive_lock_held = false;
      return SET_ERRNO(ERROR_MEMORY, "Cannot retain async receive buffer");
    }
    packet->next = tcp->held;
    tcp->held = packet;
  } else {
    recycle_packet(tcp, packet);
  }
  *data = *allocation = envelope.allocated_buffer;
  *length = envelope.len + sizeof(header);
  return ASCIICHAT_OK;
}

static asciichat_error_t async_close(acip_transport_t *transport) {
  async_tcp_t *tcp = transport->impl_data;
  mutex_lock(&tcp->mutex);
  atomic_store_bool(&tcp->closed, true);
  platform_event_stream_request_close(tcp->stream, ASCIICHAT_OK);
  mutex_unlock(&tcp->mutex);
  return ASCIICHAT_OK;
}

void acip_async_tcp_transport_detach(acip_transport_t *transport) {
  async_tcp_t *tcp = transport->impl_data;
  mutex_lock(&tcp->mutex);
  atomic_store_bool(&tcp->closed, true);
  platform_event_stream_observe_queue(tcp->stream, NULL, NULL);
  tcp->stream = NULL;
  mutex_unlock(&tcp->mutex);
}

static bool async_connected(acip_transport_t *transport) {
  async_tcp_t *tcp = transport->impl_data;
  bool connected =
      !atomic_load_bool(&tcp->closed) && !atomic_load_bool(&tcp->interrupted);
  return connected;
}
static acip_transport_type_t async_type(acip_transport_t *transport) {
  (void)transport;
  return ACIP_TRANSPORT_TCP;
}
static socket_t async_socket(acip_transport_t *transport) {
  (void)transport;
  return INVALID_SOCKET_VALUE;
}
static bool async_pending(acip_transport_t *transport) {
  async_tcp_t *tcp = transport->impl_data;
  bool pending = atomic_load_u64(&tcp->received_count) != 0 ||
                 atomic_load_bool(&tcp->closed) ||
                 atomic_load_bool(&tcp->interrupted);
  return pending;
}
static void async_destroy(acip_transport_t *transport) {
  async_tcp_t *tcp = transport->impl_data;
  mutex_lock(&tcp->mutex);
  platform_event_stream_observe_queue(tcp->stream, NULL, NULL);
  mutex_unlock(&tcp->mutex);
  if (tcp->queued_receive && !tcp->loop) {
    mutex_lock(&tcp->mutex);
    if (tcp->stream)
      platform_event_stream_request_close(tcp->stream, ASCIICHAT_OK);
    mutex_unlock(&tcp->mutex);
  }
  if (tcp->loop) {
    platform_event_loop_stop(tcp->loop);
    if (tcp->thread_started)
      thread_join(&tcp->thread, NULL);
    else
      platform_event_loop_run(tcp->loop);
    platform_event_loop_destroy(tcp->loop);
  }
  if (tcp->queued_receive) {
    packet_decoder_reset(&tcp->decoder);
    async_packet_t *packet = NULL;
    while (tcp->receive_queue && ringbuffer_read(tcp->receive_queue, &packet)) {
      buffer_release(packet->data);
      SAFE_FREE(packet);
    }
    while (tcp->held) {
      packet = tcp->held;
      tcp->held = packet->next;
      buffer_release(packet->data);
      SAFE_FREE(packet);
    }
    if (tcp->receive_free) {
      void *reusable = NULL;
      while (ringbuffer_read(tcp->receive_free, &reusable))
        buffer_release(reusable);
      ringbuffer_destroy(tcp->receive_free);
      tcp->receive_free = NULL;
    }
    while (tcp->recycled) {
      async_packet_t *packet = tcp->recycled;
      tcp->recycled = packet->next;
      buffer_release(packet->data);
      SAFE_FREE(packet);
    }
    cond_destroy(&tcp->received);
  }
  // The transport constructor allocates the queue before enabling queued
  // receives. Borrowed server streams and partially initialized transports
  // still own that allocation.
  ringbuffer_destroy(tcp->receive_queue);
  tcp->receive_queue = NULL;
  cond_destroy(&tcp->writable);
  buffer_workspace_destroy(&tcp->ciphertext);
  mutex_destroy(&tcp->receive_mutex);
  mutex_destroy(&tcp->mutex);
}
static void async_interrupt(acip_transport_t *transport) {
  async_tcp_t *tcp = transport->impl_data;
  atomic_store_bool(&tcp->interrupted, true);
}

static size_t async_queued_bytes(acip_transport_t *transport) {
  return acip_async_tcp_transport_queued(transport);
}

static asciichat_error_t async_wait_writable(acip_transport_t *transport,
                                             uint64_t timeout_ns) {
  async_tcp_t *tcp = transport->impl_data;
  mutex_lock(&tcp->mutex);
  while (atomic_load_u64(&tcp->queued_wire_bytes) != 0 &&
         !atomic_load_bool(&tcp->closed) &&
         !atomic_load_bool(&tcp->interrupted)) {
    if (cond_timedwait(&tcp->writable, &tcp->mutex, timeout_ns) ==
        ERROR_NETWORK_TIMEOUT)
      break;
  }
  bool writable = atomic_load_u64(&tcp->queued_wire_bytes) == 0;
  bool closed =
      atomic_load_bool(&tcp->closed) || atomic_load_bool(&tcp->interrupted);
  mutex_unlock(&tcp->mutex);
  if (closed)
    return SET_ERRNO(
        ERROR_NETWORK,
        "Async transport closed while waiting for writable output");
  return writable ? ASCIICHAT_OK : ERROR_NETWORK_TIMEOUT;
}

static const acip_transport_methods_t async_methods = {
    .send = async_send,
    .reserved_bytes = SOCKET_STREAM_SEND_RESERVE,
    .queued_bytes = async_queued_bytes,
    .wait_writable = async_wait_writable,
    .sendv = async_sendv,
    .recv = async_recv,
    .close = async_close,
    .interrupt = async_interrupt,
    .get_type = async_type,
    .get_socket = async_socket,
    .is_connected = async_connected,
    .has_pending_data = async_pending,
    .destroy_impl = async_destroy};

bool acip_async_tcp_transport_is(const acip_transport_t *transport) {
  return transport && transport->methods == &async_methods;
}

size_t acip_async_tcp_transport_queued(acip_transport_t *transport) {
  async_tcp_t *tcp = transport->impl_data;
  return (size_t)atomic_load_u64(&tcp->queued_wire_bytes);
}

static void queue_changed(void *context, size_t bytes) {
  async_tcp_t *tcp = context;
  atomic_store_u64(&tcp->queued_wire_bytes, bytes);
  /* The event backend may invoke this callback synchronously from
   * platform_event_stream_write(), while async_sendv() holds the lifetime
   * guard. Condition-variable notifications do not require owning the
   * associated mutex; taking it here would recurse into tcp->mutex. */
  cond_broadcast(&tcp->writable);
}

acip_transport_t *
acip_async_tcp_transport_create(platform_event_stream_t *stream,
                                crypto_context_t *crypto) {
  acip_transport_t *transport =
      SAFE_CALLOC(1, sizeof(*transport), acip_transport_t *);
  async_tcp_t *tcp = SAFE_CALLOC(1, sizeof(*tcp), async_tcp_t *);
  if (mutex_init(&tcp->mutex, "tcp_packet_io_lifetime_guard") != ASCIICHAT_OK) {
    SAFE_FREE(tcp);
    SAFE_FREE(transport);
    return NULL;
  }
  if (mutex_init(&tcp->receive_mutex, "tcp_receive_queue") != ASCIICHAT_OK) {
    mutex_destroy(&tcp->mutex);
    SAFE_FREE(tcp);
    SAFE_FREE(transport);
    return NULL;
  }
  if (cond_init(&tcp->writable, "tcp_output_writable") != ASCIICHAT_OK) {
    mutex_destroy(&tcp->receive_mutex);
    mutex_destroy(&tcp->mutex);
    SAFE_FREE(tcp);
    SAFE_FREE(transport);
    return NULL;
  }
  tcp->receive_queue = ringbuffer_create(sizeof(async_packet_t *), 4096);
  if (!tcp->receive_queue) {
    ringbuffer_destroy(tcp->receive_queue);
    cond_destroy(&tcp->writable);
    mutex_destroy(&tcp->receive_mutex);
    mutex_destroy(&tcp->mutex);
    SAFE_FREE(tcp);
    SAFE_FREE(transport);
    return NULL;
  }
  tcp->stream = stream;
  transport->methods = &async_methods;
  transport->impl_data = tcp;
  transport->crypto_ctx = crypto;
  transport->stats_peer = stats_runtime_peer_open("TCP-async");
  if (acip_outbound_create(transport) != ASCIICHAT_OK) {
    acip_transport_destroy(transport);
    return NULL;
  }
  platform_event_stream_observe_queue(stream, queue_changed, tcp);
  return transport;
}

static asciichat_error_t client_packet(const void *data, size_t length,
                                       void *arg) {
  async_tcp_t *tcp = arg;
  uint64_t queued_bytes = atomic_load_u64(&tcp->received_bytes);
  if (atomic_load_u64(&tcp->received_count) >= 4096 ||
      queued_bytes > 20 * 1024 * 1024 ||
      length > 20 * 1024 * 1024 - queued_bytes) {
    return SET_ERRNO(ERROR_NETWORK_SIZE, "Async client receive queue full");
  }
  mutex_lock(&tcp->mutex);
  async_packet_t *packet = tcp->recycled;
  if (packet)
    tcp->recycled = packet->next;
  mutex_unlock(&tcp->mutex);
  if (!packet)
    packet = SAFE_CALLOC(1, sizeof(*packet), async_packet_t *);
  if (length <= ASYNC_RECEIVE_POOL_CAPACITY && tcp->receive_free &&
      ringbuffer_read(tcp->receive_free, &packet->data))
    packet->pooled = true;
  else
    packet->data = buffer_alloc(NULL, length);
  packet->size = length;
  if (!packet->data) {
    recycle_packet(tcp, packet);
    return SET_ERRNO(ERROR_MEMORY, "Cannot allocate async receive packet");
  }
  memcpy(packet->data, data, length);
  if (!ringbuffer_write(tcp->receive_queue, &packet)) {
    buffer_release(packet->data);
    recycle_packet(tcp, packet);
    return SET_ERRNO(ERROR_NETWORK_SIZE, "Async client receive queue full");
  }
  bool was_empty = atomic_load_u64(&tcp->received_count) == 0;
  atomic_fetch_add_u64(&tcp->received_bytes, length);
  atomic_fetch_add_u64(&tcp->received_count, 1);
  tcp->packet_received = true;
  if (was_empty)
    cond_signal(&tcp->received);
  return ASCIICHAT_OK;
}
static void client_read(platform_event_stream_t *stream, const void *data,
                        size_t length, void *arg) {
  async_tcp_t *tcp = arg;
  bool partial = packet_decoder_pending(&tcp->decoder);
  tcp->packet_received = false;
  asciichat_error_t result =
      packet_decoder_feed(&tcp->decoder, data, length, client_packet, tcp);
  if (result != ASCIICHAT_OK)
    platform_event_stream_close(stream, result);
  else if (!packet_decoder_pending(&tcp->decoder))
    platform_event_stream_deadline(stream, 0);
  else if (!partial || tcp->packet_received)
    platform_event_stream_deadline(stream, 30000);
}
static void client_closed(void *arg, asciichat_error_t reason) {
  (void)reason;
  async_tcp_t *tcp = arg;
  mutex_lock(&tcp->mutex);
  atomic_store_bool(&tcp->closed, true);
  tcp->stream = NULL;
  platform_event_loop_t *loop = tcp->loop;
  acip_transport_t *destroy_on_close = tcp->destroy_on_close;
  mutex_unlock(&tcp->mutex);
  cond_broadcast(&tcp->received);
  if (loop)
    platform_event_loop_stop(loop);
  if (destroy_on_close)
    acip_transport_destroy(destroy_on_close);
}
static void client_tick(void *arg) {
  async_tcp_t *tcp = arg;
  if (atomic_load_bool(&tcp->interrupted))
    platform_event_stream_close(tcp->stream, ERROR_NETWORK);
}
static void *client_loop(void *arg) {
  async_tcp_t *tcp = arg;
  platform_event_loop_run(tcp->loop);
  return NULL;
}
acip_transport_t *acip_async_tcp_client_create(socket_t *socket,
                                               crypto_context_t *crypto) {
  acip_transport_t *transport = acip_async_tcp_transport_create(NULL, crypto);
  if (!transport)
    return NULL;
  async_tcp_t *tcp = transport->impl_data;
  if (cond_init(&tcp->received, "async_tcp_receive") != ASCIICHAT_OK) {
    acip_transport_destroy(transport);
    return NULL;
  }
  tcp->queued_receive = true;
  tcp->receive_free =
      ringbuffer_create(sizeof(void *), ASYNC_RECEIVE_POOL_SIZE);
  if (!tcp->receive_free)
    goto client_pool_failure;
  for (size_t i = 0; i < ASYNC_RECEIVE_POOL_SIZE; i++) {
    void *pool_buffer = buffer_alloc(NULL, ASYNC_RECEIVE_POOL_CAPACITY);
    if (!pool_buffer)
      goto client_pool_failure;
    if (!ringbuffer_write(tcp->receive_free, &pool_buffer)) {
      buffer_release(pool_buffer);
      goto client_pool_failure;
    }
  }
  if (platform_event_loop_create(&tcp->loop) != ASCIICHAT_OK) {
    acip_transport_destroy(transport);
    return NULL;
  }
  asciichat_error_t result =
      platform_event_stream_adopt(tcp->loop, socket, &tcp->stream);
  if (result == ASCIICHAT_OK) {
    platform_event_stream_observe_queue(tcp->stream, queue_changed, tcp);
    result = platform_event_stream_start(tcp->stream, client_read,
                                         client_closed, tcp);
  }
  if (result == ASCIICHAT_OK)
    result = platform_event_loop_tick(tcp->loop, 50, client_tick, tcp);
  if (result == ASCIICHAT_OK)
    result = platform_thread_create(&tcp->thread, "tcp_io", client_loop, tcp);
  if (result != ASCIICHAT_OK) {
    acip_transport_destroy(transport);
    return NULL;
  }
  tcp->thread_started = true;
  if (acip_outbound_create(transport) != ASCIICHAT_OK) {
    acip_transport_destroy(transport);
    return NULL;
  }
  return transport;

client_pool_failure:
  acip_transport_destroy(transport);
  return NULL;
}

acip_transport_t *
acip_async_tcp_accepted_create(platform_event_stream_t *stream) {
  acip_transport_t *transport = acip_async_tcp_transport_create(stream, NULL);
  if (!transport)
    return NULL;
  async_tcp_t *tcp = transport->impl_data;
  if (cond_init(&tcp->received, "accepted_receive") != ASCIICHAT_OK) {
    platform_event_stream_observe_queue(tcp->stream, NULL, NULL);
    tcp->stream = NULL;
    atomic_store_bool(&tcp->closed, true);
    acip_transport_destroy(transport);
    return NULL;
  }
  tcp->queued_receive = true;
  asciichat_error_t result =
      platform_event_stream_start(stream, client_read, client_closed, tcp);
  if (result != ASCIICHAT_OK) {
    // The stream retains its callbacks on startup failure; release their state
    // after close completes.
    tcp->destroy_on_close = transport;
    platform_event_stream_close(stream, result);
    return NULL;
  }
  return transport;
}

/** @} */
