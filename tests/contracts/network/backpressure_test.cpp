#include "../worker_assert.h"
#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/network/acip/backpressure.h>
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/network/packet/packet.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/time.h>
#include <catch2/catch_test_macros.hpp>
#include <errno.h>
#include <string.h>

typedef struct {
  atomic_t bytes, sent, closed;
  atomic_t block_send, send_entered, release_send;
  atomic_t traffic_class;
  asciichat_error_t failure;
  bool omit_context;
  bool wrap_context;
} backend_t;
static size_t queued(acip_transport_t *transport) {
  return (size_t)atomic_load_u64(&((backend_t *)transport->impl_data)->bytes);
}
static asciichat_error_t backend_send(acip_transport_t *transport,
                                      const void *data, size_t size) {
  ASCIICHAT_WORKER_ASSERT(data && size >= sizeof(packet_header_t));
  backend_t *backend = static_cast<backend_t *>(transport->impl_data);
  atomic_fetch_add_u64(&backend->sent, 1);
  if (atomic_load_bool(&backend->block_send)) {
    atomic_store_bool(&backend->send_entered, true);
    while (!atomic_load_bool(&backend->release_send))
      platform_sleep_ms(1);
  }
  if (backend->failure != ASCIICHAT_OK) {
    if (backend->omit_context) {
      SET_ERRNO(ERROR_INVALID_STATE, "Unrelated backend diagnostic");
      return backend->failure;
    }
    errno_set_with_system_error_and_message(backend->failure, __FILE__,
                                            __LINE__, __func__, EPIPE,
                                            "Backend rejected outgoing packet");
    return backend->wrap_context
               ? SET_ERRNO(backend->failure, "Backend failure wrapper")
               : backend->failure;
  }
  return ASCIICHAT_OK;
}
static asciichat_error_t close_backend(acip_transport_t *transport) {
  backend_t *backend = static_cast<backend_t *>(transport->impl_data);
  atomic_store_bool(&backend->closed, true);
  atomic_store_bool(&backend->release_send, true);
  return ASCIICHAT_OK;
}
static const acip_transport_methods_t methods = {
    .send = backend_send, .close = close_backend, .queued_bytes = queued};

static asciichat_error_t
backend_send_classified(acip_transport_t *transport,
                        const socket_buffer_t *buffers, size_t count,
                        const acip_send_options_t *options) {
  ASCIICHAT_WORKER_ASSERT(count == 1 && options &&
                          options->delivery == ACIP_DELIVERY_RELIABLE);
  backend_t *backend = static_cast<backend_t *>(transport->impl_data);
  atomic_store_u64(&backend->traffic_class, options->traffic_class);
  return backend_send(transport, buffers[0].data, buffers[0].len);
}

typedef struct {
  atomic_t entered, interrupted, closing, overlaps, closes;
} shutdown_backend_t;

static void interrupt_shutdown_backend(acip_transport_t *transport) {
  atomic_store_bool(&((shutdown_backend_t *)transport->impl_data)->interrupted,
                    true);
}

static asciichat_error_t blocked_shutdown_send(acip_transport_t *transport,
                                               const void *data, size_t size) {
  (void)data;
  (void)size;
  shutdown_backend_t *backend =
      static_cast<shutdown_backend_t *>(transport->impl_data);
  atomic_store_bool(&backend->entered, true);
  while (!atomic_load_bool(&backend->interrupted))
    platform_sleep_ms(1);
  return ERROR_NETWORK;
}

static asciichat_error_t close_shutdown_backend(acip_transport_t *transport) {
  shutdown_backend_t *backend =
      static_cast<shutdown_backend_t *>(transport->impl_data);
  if (atomic_fetch_add_u64(&backend->closing, 1))
    atomic_store_bool(&backend->overlaps, true);
  interrupt_shutdown_backend(transport);
  // Give the interrupted send time to fail and attempt its own backend close.
  platform_sleep_ms(30);
  atomic_fetch_add_u64(&backend->closes, 1);
  atomic_fetch_sub_u64(&backend->closing, 1);
  return ASCIICHAT_OK;
}
static acip_transport_t *create(void) {
  acip_transport_t *transport =
      SAFE_CALLOC(1, sizeof(*transport), acip_transport_t *);
  transport->methods = &methods;
  transport->impl_data = SAFE_CALLOC(1, sizeof(backend_t), backend_t *);
  REQUIRE((acip_outbound_create(transport)) == (ASCIICHAT_OK));
  return transport;
}
static acip_admission_t submit(acip_transport_t *transport, uint16_t type,
                               uint32_t stream, size_t size, bool keyframe) {
  uint8_t *payload = static_cast<uint8_t *>(buffer_alloc(NULL, size));
  ASCIICHAT_WORKER_ASSERT(payload);
  memset(payload, 0, size);
  payload[0] = keyframe ? 1 : 0;
  packet_header_t header = {.magic = HOST_TO_NET_U64(PACKET_MAGIC),
                            .type = HOST_TO_NET_U16(type),
                            .length = HOST_TO_NET_U32((uint32_t)size),
                            .client_id = HOST_TO_NET_U32(stream)};
  socket_buffer_t buffers[] = {{&header, sizeof(header)}, {payload, size}};
  acip_admission_t admission;
  ASCIICHAT_WORKER_ASSERT(
      (acip_outbound_submitv(transport, buffers, 2, &admission)) ==
      (ASCIICHAT_OK));
  buffer_release(payload);
  return admission;
}
static void await_submitted(acip_transport_t *transport, uint64_t expected) {
  uint64_t start = time_get_ns();
  for (;;) {
    acip_outbound_stats_t stats;
    REQUIRE((acip_outbound_snapshot(transport, &stats)) == (ASCIICHAT_OK));
    if (stats.submitted >= expected)
      return;
    REQUIRE(time_get_ns() - start < 2 * NS_PER_SEC_INT);
    platform_sleep_ms(1);
  }
}

void backpressure_test_plaintext_class_reaches_backend_and_unsupported_delivery_is_rejected(
    void) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  static const acip_transport_methods_t classified_methods = {
      .sendv_ex = backend_send_classified,
      .close = close_backend,
      .queued_bytes = queued};
  backend_t backend = {0};
  acip_transport_t transport = {.methods = &classified_methods,
                                .impl_data = &backend};
  REQUIRE((acip_outbound_create(&transport)) == (ASCIICHAT_OK));
  const struct {
    uint16_t type;
    acip_traffic_class_t expected;
    bool keyframe;
  } cases[] = {{PACKET_TYPE_PING, ACIP_TRAFFIC_CONTROL, false},
               {PACKET_TYPE_AUDIO_MESSAGE, ACIP_TRAFFIC_AUDIO, false},
               {PACKET_TYPE_AUDIO_BATCH, ACIP_TRAFFIC_AUDIO, false},
               {PACKET_TYPE_AUDIO_OPUS_BATCH, ACIP_TRAFFIC_AUDIO, false},
               {PACKET_TYPE_ASCII_FRAME, ACIP_TRAFFIC_VISUAL, false},
               {PACKET_TYPE_IMAGE_FRAME, ACIP_TRAFFIC_VISUAL, false},
               {PACKET_TYPE_IMAGE_FRAME_H264, ACIP_TRAFFIC_VISUAL, true},
               {PACKET_TYPE_IMAGE_FRAME_H265, ACIP_TRAFFIC_VISUAL, true}};
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    REQUIRE((submit(&transport, cases[i].type, (uint32_t)i, 1,
                    cases[i].keyframe)) == (ACIP_ADMISSION_ACCEPTED));
    await_submitted(&transport, i + 1);
    REQUIRE((atomic_load_u64(&backend.traffic_class)) ==
            ((uint64_t)cases[i].expected));
  }

  packet_header_t header = {.type = HOST_TO_NET_U16(PACKET_TYPE_AUDIO_BATCH)};
  socket_buffer_t buffer = {&header, sizeof(header)};
  acip_send_options_t options = {.traffic_class = ACIP_TRAFFIC_AUDIO,
                                 .delivery = ACIP_DELIVERY_DATAGRAM};
  REQUIRE((acip_transport_sendv_ex(&transport, &buffer, 1, &options)) ==
          (ERROR_NOT_SUPPORTED));
  options.delivery = ACIP_DELIVERY_RELIABLE;
  options.deadline_ns = 1;
  REQUIRE((acip_transport_sendv_ex(&transport, &buffer, 1, &options)) ==
          (ERROR_NOT_SUPPORTED));
  REQUIRE((atomic_load_u64(&backend.sent)) ==
          (sizeof(cases) / sizeof(cases[0])));
  acip_outbound_destroy(&transport);
  buffer_system_cleanup();
  log_destroy();
}

void backpressure_test_destruction_serializes_backend_close_after_a_blocked_send_fails(
    void) {
  static const acip_transport_methods_t shutdown_methods = {
      .send = blocked_shutdown_send,
      .close = close_shutdown_backend,
      .interrupt = interrupt_shutdown_backend};
  shutdown_backend_t backend = {0};
  acip_transport_t transport = {.methods = &shutdown_methods,
                                .impl_data = &backend};
  REQUIRE((acip_outbound_create(&transport)) == (ASCIICHAT_OK));
  REQUIRE((submit(&transport, PACKET_TYPE_IMAGE_FRAME, 0, 100, false)) ==
          (ACIP_ADMISSION_ACCEPTED));
  uint64_t started = time_get_ns();
  while (!atomic_load_bool(&backend.entered)) {
    REQUIRE(time_get_ns() - started < 2 * NS_PER_SEC_INT);
    platform_sleep_ms(1);
  }
  acip_outbound_destroy(&transport);
  REQUIRE((transport.outbound) == NULL);
  REQUIRE((atomic_load_u64(&backend.closes)) == (2));
  REQUIRE(!(atomic_load_bool(&backend.overlaps)));
}
typedef struct {
  acip_transport_t *transport;
  uint32_t stream;
} producer_t;
static void *produce(void *arg) {
  producer_t *producer = static_cast<producer_t *>(arg);
  for (int i = 0; i < 250; ++i)
    ASCIICHAT_WORKER_ASSERT(
        (submit(producer->transport, PACKET_TYPE_IMAGE_FRAME, producer->stream,
                4096, false)) == (ACIP_ADMISSION_ACCEPTED));
  return NULL;
}

void backpressure_test_slow_peer_does_not_block_healthy_peer(void) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  acip_transport_t *slow = create(), *healthy = create();
  backend_t *backend = static_cast<backend_t *>(slow->impl_data);
  atomic_store_u64(&backend->bytes, 300000);
  for (int i = 0; i < 100; ++i)
    REQUIRE((submit(slow, PACKET_TYPE_IMAGE_FRAME, 0, 10000, false)) ==
            (ACIP_ADMISSION_ACCEPTED));
  REQUIRE((submit(healthy, PACKET_TYPE_IMAGE_FRAME, 0, 10000, false)) ==
          (ACIP_ADMISSION_ACCEPTED));
  await_submitted(healthy, 1);
  REQUIRE((submit(slow, PACKET_TYPE_PING, 0, 1, false)) ==
          (ACIP_ADMISSION_ACCEPTED));
  REQUIRE((submit(slow, PACKET_TYPE_AUDIO_BATCH, 0, 100, false)) ==
          (ACIP_ADMISSION_ACCEPTED));
  REQUIRE((atomic_load_u64(&backend->sent)) == (0));
  acip_outbound_stats_t stats;
  REQUIRE((acip_outbound_snapshot(slow, &stats)) == (ASCIICHAT_OK));
  REQUIRE((stats.dropped == 99 && stats.application_bytes > 0));
  platform_sleep_ms(120);
  REQUIRE((submit(slow, PACKET_TYPE_IMAGE_FRAME, 0, 10000, false)) ==
          (ACIP_ADMISSION_ACCEPTED));
  REQUIRE((acip_outbound_snapshot(slow, &stats) == ASCIICHAT_OK &&
           stats.dropped == 100));
  atomic_store_u64(&backend->bytes, ACIP_OUTBOUND_BUDGET - 2 * 1024 * 1024);
  for (uint32_t stream = 1; stream < 100; ++stream)
    submit(slow, PACKET_TYPE_IMAGE_FRAME, stream, 100000, false);
  REQUIRE((acip_outbound_snapshot(slow, &stats)) == (ASCIICHAT_OK));
  REQUIRE(
      (stats.congestion > 0 &&
       stats.application_bytes + stats.backend_bytes <= ACIP_OUTBOUND_BUDGET));
  acip_transport_destroy(
      slow); // Teardown releases queued owners without a writable callback.
  acip_transport_destroy(healthy);

  buffer_system_cleanup();
  log_destroy();
}

void backpressure_test_codec_recovery_requires_keyframe(void) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  backend_t *backend;
  acip_outbound_stats_t stats;
  for (int codec = 0; codec < 2; ++codec) {
    uint16_t type =
        codec ? PACKET_TYPE_IMAGE_FRAME_H264 : PACKET_TYPE_IMAGE_FRAME_H265;
    acip_transport_t *transport = create();
    backend = static_cast<backend_t *>(transport->impl_data);
    atomic_store_u64(&backend->bytes, 300000);
    REQUIRE((submit(transport, type, 0, 1000, false)) ==
            (ACIP_ADMISSION_NEEDS_KEYFRAME));
    REQUIRE((submit(transport, type, 0, 1000, true)) ==
            (ACIP_ADMISSION_ACCEPTED));
    REQUIRE((submit(transport, type, 0, 1000, false)) ==
            (ACIP_ADMISSION_ACCEPTED));
    platform_sleep_ms(120);
    REQUIRE((submit(transport, type, 0, 1000, false)) ==
            (ACIP_ADMISSION_NEEDS_KEYFRAME));
    REQUIRE(acip_outbound_needs_keyframe(transport, type, 0));
    REQUIRE((submit(transport, type, 0, 1000, true)) ==
            (ACIP_ADMISSION_ACCEPTED));
    atomic_store_u64(&backend->bytes, 0);
    await_submitted(transport, 1);
    REQUIRE((acip_outbound_snapshot(transport, &stats)) == (ASCIICHAT_OK));
    REQUIRE((stats.recovery_frames == 1 && stats.dropped == 4));
    acip_transport_destroy(transport);
  }
  buffer_system_cleanup();
  log_destroy();
}

void backpressure_test_concurrent_streams_obey_budget_and_keep_control(void) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  acip_outbound_stats_t stats;
  acip_transport_t *concurrent = create();
  atomic_store_u64(&((backend_t *)concurrent->impl_data)->bytes, 300000);
  platform_thread_t threads[4];
  producer_t producers[4];
  for (uint32_t i = 0; i < 4; ++i) {
    producers[i] = (producer_t){concurrent, i};
    REQUIRE((platform_thread_create(&threads[i], "outbound_producer", produce,
                                    &producers[i])) == (ASCIICHAT_OK));
  }
  for (size_t i = 0; i < 4; ++i)
    REQUIRE((thread_join(&threads[i], NULL)) == (ASCIICHAT_OK));
  REQUIRE((submit(concurrent, PACKET_TYPE_PING, 0, 1, false)) ==
          (ACIP_ADMISSION_ACCEPTED));
  REQUIRE((acip_outbound_snapshot(concurrent, &stats)) == (ASCIICHAT_OK));
  REQUIRE((stats.accepted == 1001 && stats.dropped >= 996));
  REQUIRE(stats.application_bytes + stats.backend_bytes <=
          ACIP_OUTBOUND_BUDGET);
  atomic_store_u64(&((backend_t *)concurrent->impl_data)->bytes,
                   ACIP_OUTBOUND_BUDGET - 1024 * 1024);
  REQUIRE((submit(concurrent, PACKET_TYPE_IMAGE_FRAME, 42, 3 * 1024 * 1024,
                  false)) == (ACIP_ADMISSION_CONGESTED));
  acip_transport_destroy(concurrent);

  buffer_stats_t buffers;
  buffer_domain_stats(buffer_default_domain(), &buffers);
  REQUIRE((buffers.outstanding) == (0));
  buffer_system_cleanup();
  log_destroy();
}

typedef struct {
  acip_transport_t *transport;
  asciichat_error_t result;
  asciichat_error_context_t cause;
  asciichat_error_context_t detail;
  bool has_cause;
} failing_producer_t;

static void *submit_control(void *arg) {
  failing_producer_t *producer = static_cast<failing_producer_t *>(arg);
  packet_header_t header = {.type = HOST_TO_NET_U16(PACKET_TYPE_STREAM_START)};
  socket_buffer_t buffer = {&header, sizeof(header)};
  acip_admission_t admission;
  // A caller's older failure must not replace the worker's failure snapshot.
  SET_ERRNO(ERROR_INVALID_PARAM, "Old producer diagnostic");
  asciichat_errno_scope_t scope = errno_checkpoint();
  producer->result =
      acip_outbound_submitv(producer->transport, &buffer, 1, &admission);
  producer->has_cause = errno_peek_since(scope, &producer->cause);
  asciichat_error_context_t frames[3];
  size_t count = errno_snapshot(scope.thread_id, frames, 3).copied;
  for (size_t i = 0; i < count; ++i)
    if (frames[i].error_id > scope.after_id && frames[i].has_system_error)
      producer->detail = frames[i];
  CLEAR_ERRNO_ALL();
  return NULL;
}

void backpressure_test_control_bypasses_audio_waiting_for_backend(void) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  acip_transport_t *transport = create();
  backend_t *backend = static_cast<backend_t *>(transport->impl_data);
  atomic_store_u64(&backend->bytes, 1);
  REQUIRE(submit(transport, PACKET_TYPE_AUDIO_OPUS_BATCH, 1, 32, false) ==
          ACIP_ADMISSION_ACCEPTED);
  failing_producer_t producer = {.transport = transport};
  platform_thread_t thread;
  REQUIRE(platform_thread_create(&thread, "priority_control", submit_control,
                                 &producer) == ASCIICHAT_OK);
  uint64_t deadline = time_get_ns() + 2 * NS_PER_SEC_INT;
  while (!atomic_load_u64(&backend->sent) && time_get_ns() < deadline)
    platform_sleep_ms(1);
  bool sent_before_drain = atomic_load_u64(&backend->sent) != 0;
  // Always unblock and join the producer before making assertions.
  atomic_store_u64(&backend->bytes, 0);
  REQUIRE(thread_join(&thread, NULL) == ASCIICHAT_OK);
  REQUIRE(sent_before_drain);
  REQUIRE(producer.result == ASCIICHAT_OK);
  acip_transport_destroy(transport);
  buffer_system_cleanup();
  log_destroy();
}

static void check_stopped_control(bool interrupt) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  acip_transport_t *transport = create();
  backend_t *backend = static_cast<backend_t *>(transport->impl_data);
  atomic_store_bool(&backend->block_send, true);
  REQUIRE(submit(transport, PACKET_TYPE_IMAGE_FRAME, 0, 32, false) ==
          ACIP_ADMISSION_ACCEPTED);
  uint64_t start = time_get_ns();
  while (!atomic_load_bool(&backend->send_entered)) {
    REQUIRE(time_get_ns() - start < NS_PER_SEC_INT);
    platform_sleep_ms(1);
  }
  failing_producer_t producer = {.transport = transport};
  platform_thread_t thread;
  REQUIRE((platform_thread_create(&thread, "closing_control", submit_control,
                                  &producer)) == (ASCIICHAT_OK));
  start = time_get_ns();
  for (;;) {
    acip_outbound_stats_t stats;
    REQUIRE((acip_outbound_snapshot(transport, &stats)) == (ASCIICHAT_OK));
    if (stats.accepted == 2)
      break;
    REQUIRE((time_get_ns() - start) < (NS_PER_SEC_INT));
    platform_sleep_ms(1);
  }
  if (interrupt)
    acip_transport_interrupt(transport);
  else
    REQUIRE((acip_transport_close(transport)) == (ASCIICHAT_OK));
  REQUIRE((thread_join(&thread, NULL)) == (ASCIICHAT_OK));
  REQUIRE((producer.result) == (ERROR_NETWORK));
  REQUIRE((atomic_load_u64(&backend->sent)) == (1));
  REQUIRE((atomic_load_bool(&backend->closed)) == (!interrupt));
  atomic_store_bool(&backend->release_send, true);
  acip_outbound_stats_t stats;
  start = time_get_ns();
  do {
    REQUIRE((acip_outbound_snapshot(transport, &stats)) == (ASCIICHAT_OK));
    if (!stats.application_bytes)
      break;
    REQUIRE(time_get_ns() - start < 2 * NS_PER_SEC_INT);
    platform_sleep_ms(1);
  } while (true);
  REQUIRE((stats.application_bytes) == (0));
  failing_producer_t later = {.transport = transport};
  submit_control(&later);
  REQUIRE((later.result) == (ERROR_NETWORK));
  acip_transport_destroy(transport);
  buffer_system_cleanup();
  log_destroy();
}

void backpressure_test_close_wakes_controls_waiting_behind_undrainable_backend_bytes(
    void) {
  check_stopped_control(false);
}

void backpressure_test_interrupt_wakes_controls_even_without_a_backend_interrupt_method(
    void) {
  check_stopped_control(true);
}

static void check_backend_failure(asciichat_error_t code, bool omit_context,
                                  bool wrap_context) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  acip_transport_t *transport = create();
  backend_t *backend = static_cast<backend_t *>(transport->impl_data);
  backend->failure = code;
  backend->omit_context = omit_context;
  backend->wrap_context = wrap_context;
  atomic_store_bool(&backend->block_send, true);
  REQUIRE(submit(transport, PACKET_TYPE_IMAGE_FRAME, 0, 32, false) ==
          ACIP_ADMISSION_ACCEPTED);
  uint64_t start = time_get_ns();
  while (!atomic_load_bool(&backend->send_entered)) {
    REQUIRE(time_get_ns() - start < NS_PER_SEC_INT);
    platform_sleep_ms(1);
  }
  failing_producer_t producers[2] = {{.transport = transport},
                                     {.transport = transport}};
  platform_thread_t threads[2];
  for (size_t i = 0; i < 2; ++i)
    REQUIRE((platform_thread_create(&threads[i], "failing_control",
                                    submit_control, &producers[i])) ==
            (ASCIICHAT_OK));
  start = time_get_ns();
  for (;;) {
    acip_outbound_stats_t stats;
    REQUIRE((acip_outbound_snapshot(transport, &stats)) == (ASCIICHAT_OK));
    if (stats.accepted == 3)
      break;
    REQUIRE(time_get_ns() - start < 2 * NS_PER_SEC_INT);
    platform_sleep_ms(1);
  }
  atomic_store_bool(&backend->release_send, true);
  for (size_t i = 0; i < 2; ++i) {
    REQUIRE((thread_join(&threads[i], NULL)) == (ASCIICHAT_OK));
    REQUIRE((producers[i].result) == (code));
    REQUIRE(producers[i].has_cause);
    REQUIRE((producers[i].cause.code) == (code));
    REQUIRE(strcmp((producers[i].cause.context_message),
                   (omit_context   ? "Outbound backend submission failed"
                    : wrap_context ? "Backend failure wrapper"
                                   : "Backend rejected outgoing packet")) == 0);
    if (!omit_context) {
      REQUIRE(producers[i].detail.has_system_error);
      REQUIRE((producers[i].detail.system_errno) == (EPIPE));
      REQUIRE(strcmp((producers[i].detail.function), ("backend_send")) == 0);
      REQUIRE(strcmp((producers[i].detail.context_message),
                     ("Backend rejected outgoing packet")) == 0);
      if (wrap_context)
        REQUIRE((producers[i].cause.cause_id) ==
                (producers[i].detail.error_id));
    }
  }
  REQUIRE((atomic_load_u64(&backend->sent)) ==
          (1)); // No retry of a possibly partial packet.
  failing_producer_t later = {.transport = transport};
  submit_control(&later);
  REQUIRE((later.result) == (code));
  REQUIRE(later.has_cause);
  REQUIRE(strcmp((later.cause.context_message),
                 (producers[0].cause.context_message)) == 0);
  if (wrap_context) {
    REQUIRE((later.cause.cause_id) == (later.detail.error_id));
    REQUIRE((later.detail.cause_id) == (producers[0].detail.cause_id));
  } else {
    REQUIRE((later.cause.cause_id) == (producers[0].cause.cause_id));
  }
  if (!omit_context)
    REQUIRE((later.detail.system_errno) == (EPIPE));
  acip_transport_destroy(transport);
  buffer_system_cleanup();
  log_destroy();
}

void backpressure_test_unsupported_backend_preserves_failure_for_all_producers(
    void) {
  check_backend_failure(ERROR_NOT_SUPPORTED, false, false);
}

void backpressure_test_fatal_backend_preserves_failure_for_all_producers(void) {
  check_backend_failure(ERROR_CRYPTO, false, false);
}

void backpressure_test_backend_status_cannot_inherit_unrelated_context(void) {
  check_backend_failure(ERROR_NETWORK_TIMEOUT, true, false);
}

void backpressure_test_wrapped_backend_preserves_nested_system_error(void) {
  check_backend_failure(ERROR_NETWORK, false, true);
}

void backpressure_test_asynchronous_media_failure_reaches_next_producer(void) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  acip_transport_t *transport = create();
  backend_t *backend = static_cast<backend_t *>(transport->impl_data);
  backend->failure = ERROR_NOT_SUPPORTED;
  REQUIRE((submit(transport, PACKET_TYPE_IMAGE_FRAME, 0, 1000, false)) ==
          (ACIP_ADMISSION_ACCEPTED));
  uint64_t start = time_get_ns();
  while (!atomic_load_bool(&backend->closed)) {
    REQUIRE(time_get_ns() - start < 2 * NS_PER_SEC_INT);
    platform_sleep_ms(1);
  }
  acip_outbound_stats_t failed_stats;
  REQUIRE((acip_outbound_snapshot(transport, &failed_stats)) == (ASCIICHAT_OK));
  REQUIRE((failed_stats.application_bytes) == (0));
  failing_producer_t later = {.transport = transport};
  submit_control(&later);
  REQUIRE((later.result) == (ERROR_NOT_SUPPORTED));
  REQUIRE(later.has_cause);
  REQUIRE(strcmp((later.cause.context_message),
                 ("Backend rejected outgoing packet")) == 0);
  REQUIRE((atomic_load_u64(&backend->sent)) == (1));
  acip_transport_destroy(transport);
  buffer_system_cleanup();
  log_destroy();
}

void backpressure_test_expired_control_reports_timeout_without_backend_send(
    void) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  acip_transport_t *transport = create();
  backend_t *backend = static_cast<backend_t *>(transport->impl_data);
  atomic_store_bool(&backend->block_send, true);
  REQUIRE(submit(transport, PACKET_TYPE_IMAGE_FRAME, 0, 32, false) ==
          ACIP_ADMISSION_ACCEPTED);
  uint64_t start = time_get_ns();
  while (!atomic_load_bool(&backend->send_entered)) {
    REQUIRE(time_get_ns() - start < NS_PER_SEC_INT);
    platform_sleep_ms(1);
  }
  failing_producer_t producer = {.transport = transport};
  platform_thread_t thread;
  REQUIRE(platform_thread_create(&thread, "expired_control", submit_control,
                                 &producer) == ASCIICHAT_OK);
  start = time_get_ns();
  for (;;) {
    acip_outbound_stats_t stats;
    REQUIRE(acip_outbound_snapshot(transport, &stats) == ASCIICHAT_OK);
    if (stats.accepted == 2)
      break;
    REQUIRE(time_get_ns() - start < NS_PER_SEC_INT);
    platform_sleep_ms(1);
  }
  platform_sleep_ms(11000);
  atomic_store_bool(&backend->release_send, true);
  REQUIRE(thread_join(&thread, NULL) == ASCIICHAT_OK);
  REQUIRE((producer.result) == (ERROR_NETWORK_TIMEOUT));
  REQUIRE(producer.has_cause);
  REQUIRE((producer.cause.code) == (ERROR_NETWORK_TIMEOUT));
  REQUIRE(strcmp((producer.cause.context_message),
                 ("Outbound reliable packet expired before submission")) == 0);
  REQUIRE((atomic_load_u64(&backend->sent)) == (1));
  acip_transport_destroy(transport);
  buffer_system_cleanup();
  log_destroy();
}

void backpressure_test_congestion_recovers_without_terminal_error(void) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  acip_transport_t *transport = create();
  backend_t *backend = static_cast<backend_t *>(transport->impl_data);
  atomic_store_u64(&backend->bytes, ACIP_OUTBOUND_BUDGET);
  CLEAR_ERRNO_ALL();
  asciichat_errno_scope_t scope = errno_checkpoint();
  REQUIRE((submit(transport, PACKET_TYPE_IMAGE_FRAME, 0, 1000, false)) ==
          (ACIP_ADMISSION_CONGESTED));
  REQUIRE(!(errno_peek_since(scope, NULL)));
  REQUIRE(!(atomic_load_bool(&backend->closed)));
  atomic_store_u64(&backend->bytes, 0);
  REQUIRE((submit(transport, PACKET_TYPE_IMAGE_FRAME, 0, 1000, false)) ==
          (ACIP_ADMISSION_ACCEPTED));
  await_submitted(transport, 1);
  REQUIRE(!(errno_peek_since(scope, NULL)));
  REQUIRE(!(atomic_load_bool(&backend->closed)));
  acip_transport_destroy(transport);
  buffer_system_cleanup();
  log_destroy();
}

void backpressure_test_evicts_oldest_inactive_encoded_stream_state(void) {
  log_init(NULL, LOG_ERROR, false, false);
  errno_suppress(true);
  acip_transport_t *transport = create();
  for (uint32_t stream = 0; stream < 65; ++stream) {
    REQUIRE((submit(transport, PACKET_TYPE_IMAGE_FRAME_H264, stream, 1,
                    true)) == (ACIP_ADMISSION_ACCEPTED));
    await_submitted(transport, stream + 1);
  }
  REQUIRE((submit(transport, PACKET_TYPE_IMAGE_FRAME_H264, 0, 1, false)) ==
          (ACIP_ADMISSION_NEEDS_KEYFRAME));
  acip_transport_destroy(transport);
  buffer_system_cleanup();
  log_destroy();
}
TEST_CASE("transport_backpressure/control_bypasses_waiting_audio",
          "[transport_backpressure] [contract]") {
  backpressure_test_control_bypasses_audio_waiting_for_backend();
}

TEST_CASE(
    "transport_backpressure/"
    "plaintext_class_reaches_backend_and_unsupported_delivery_is_rejected",
    "[transport_backpressure] [contract]") {
  backpressure_test_plaintext_class_reaches_backend_and_unsupported_delivery_is_rejected();
}

TEST_CASE("transport_backpressure/"
          "destruction_serializes_backend_close_after_a_blocked_send_fails",
          "[transport_backpressure] [contract]") {
  backpressure_test_destruction_serializes_backend_close_after_a_blocked_send_fails();
}

TEST_CASE("transport_backpressure/slow_peer_does_not_block_healthy_peer",
          "[transport_backpressure] [contract]") {
  backpressure_test_slow_peer_does_not_block_healthy_peer();
}

TEST_CASE("transport_backpressure/codec_recovery_requires_keyframe",
          "[transport_backpressure] [contract]") {
  backpressure_test_codec_recovery_requires_keyframe();
}

TEST_CASE(
    "transport_backpressure/concurrent_streams_obey_budget_and_keep_control",
    "[transport_backpressure] [contract]") {
  backpressure_test_concurrent_streams_obey_budget_and_keep_control();
}

TEST_CASE("transport_backpressure/"
          "close_wakes_controls_waiting_behind_undrainable_backend_bytes",
          "[transport_backpressure] [contract]") {
  backpressure_test_close_wakes_controls_waiting_behind_undrainable_backend_bytes();
}

TEST_CASE("transport_backpressure/"
          "interrupt_wakes_controls_even_without_a_backend_interrupt_method",
          "[transport_backpressure] [contract]") {
  backpressure_test_interrupt_wakes_controls_even_without_a_backend_interrupt_method();
}

TEST_CASE("transport_backpressure/"
          "unsupported_backend_preserves_failure_for_all_producers",
          "[transport_backpressure] [contract]") {
  backpressure_test_unsupported_backend_preserves_failure_for_all_producers();
}

TEST_CASE(
    "transport_backpressure/fatal_backend_preserves_failure_for_all_producers",
    "[transport_backpressure] [contract]") {
  backpressure_test_fatal_backend_preserves_failure_for_all_producers();
}

TEST_CASE(
    "transport_backpressure/backend_status_cannot_inherit_unrelated_context",
    "[transport_backpressure] [contract]") {
  backpressure_test_backend_status_cannot_inherit_unrelated_context();
}

TEST_CASE(
    "transport_backpressure/wrapped_backend_preserves_nested_system_error",
    "[transport_backpressure] [contract]") {
  backpressure_test_wrapped_backend_preserves_nested_system_error();
}

TEST_CASE(
    "transport_backpressure/asynchronous_media_failure_reaches_next_producer",
    "[transport_backpressure] [contract]") {
  backpressure_test_asynchronous_media_failure_reaches_next_producer();
}

TEST_CASE("transport_backpressure/"
          "expired_control_reports_timeout_without_backend_send",
          "[transport_backpressure] [contract]") {
  backpressure_test_expired_control_reports_timeout_without_backend_send();
}

TEST_CASE("transport_backpressure/congestion_recovers_without_terminal_error",
          "[transport_backpressure] [contract]") {
  backpressure_test_congestion_recovers_without_terminal_error();
}

TEST_CASE("transport_backpressure/evicts_oldest_inactive_encoded_stream_state",
          "[transport_backpressure] [contract]") {
  backpressure_test_evicts_oldest_inactive_encoded_stream_state();
}
