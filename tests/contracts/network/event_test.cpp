#include "../worker_assert.h"
#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/network/event.h>
#include <ascii-chat/network/network.h>
#include <ascii-chat/network/packet/decoder.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/time.h>
#include <catch2/catch_test_macros.hpp>
#include <exception>
#include <string.h>

static size_t packets;
static asciichat_error_t count_packet(const void *data, size_t size,
                                      void *arg) {
  (void)arg;
  packet_header_t header;
  memcpy(&header, data, sizeof(header));
  REQUIRE((size) == (sizeof(header) + NET_TO_HOST_U32(header.length)));
  ++packets;
  return ASCIICHAT_OK;
}

static void decoder_tests(void) {
  packet_decoder_t decoder = {0};
  uint8_t wire[sizeof(packet_header_t) + 3];
  packet_header_t header = {.magic = HOST_TO_NET_U64(PACKET_MAGIC),
                            .type = HOST_TO_NET_U16(PACKET_TYPE_TEXT_MESSAGE),
                            .length = HOST_TO_NET_U32(3),
                            .crc32 =
                                HOST_TO_NET_U32(asciichat_crc32("abc", 3))};
  memcpy(wire, &header, sizeof(header));
  memcpy(wire + sizeof(header), "abc", 3);
  for (size_t split = 0; split <= sizeof(wire); ++split) {
    REQUIRE((packet_decoder_feed(&decoder, wire, split, count_packet, NULL)) ==
            (ASCIICHAT_OK));
    REQUIRE((packet_decoder_feed(&decoder, wire + split, sizeof(wire) - split,
                                 count_packet, NULL)) == (ASCIICHAT_OK));
    REQUIRE(!packet_decoder_pending(&decoder));
  }
  REQUIRE((packets) == (sizeof(wire) + 1));
  buffer_stats_t before, after;
  buffer_domain_stats(buffer_default_domain(), &before);
  for (unsigned i = 0; i < 100; ++i)
    REQUIRE((packet_decoder_feed(&decoder, wire, sizeof(wire), count_packet,
                                 NULL)) == (ASCIICHAT_OK));
  buffer_domain_stats(buffer_default_domain(), &after);
  REQUIRE(
      (before.allocations == after.allocations && before.hits == after.hits));
  uint8_t batch[sizeof(wire) * 2];
  memcpy(batch, wire, sizeof(wire));
  memcpy(batch + sizeof(wire), wire, sizeof(wire));
  REQUIRE((packet_decoder_feed(&decoder, batch, sizeof(batch), count_packet,
                               NULL)) == (ASCIICHAT_OK));
  wire[sizeof(wire) - 1] ^= 1;
  REQUIRE((packet_decoder_feed(&decoder, wire, sizeof(wire), count_packet,
                               NULL)) != (ASCIICHAT_OK));
  REQUIRE((packet_decoder_feed(&decoder, wire, sizeof(wire), count_packet,
                               NULL)) != (ASCIICHAT_OK));
  packet_decoder_reset(&decoder);
  header.length = HOST_TO_NET_U32(MAX_PACKET_SIZE + 1);
  REQUIRE((packet_decoder_feed(&decoder, &header, sizeof(header), count_packet,
                               NULL)) != (ASCIICHAT_OK));
  REQUIRE((decoder.packet) == (NULL));
  packet_decoder_reset(&decoder);
  header.length = 0;
  header.crc32 = 0;
  REQUIRE((packet_decoder_feed(&decoder, &header, sizeof(header), count_packet,
                               NULL)) == (ASCIICHAT_OK));
  REQUIRE(!packet_decoder_pending(&decoder));
  packet_decoder_reset(&decoder);
  CLEAR_ERRNO_ALL();
}

typedef struct {
  platform_event_loop_t *loop;
  platform_event_stream_t *stream;
  const void *data;
  size_t length;
  unsigned accepted, closed, completions, jobs;
  bool expire, cancel, push, zerocopy, acknowledged, drain;
  socket_io_stats_t stats;
  _Atomic(size_t) queued_bytes, peak_queued_bytes;
} fixture_t;

static void queue_observed(void *arg, size_t bytes) {
  fixture_t *fixture = static_cast<fixture_t *>(arg);
  fixture->queued_bytes = bytes;
  if (bytes > fixture->peak_queued_bytes)
    fixture->peak_queued_bytes = bytes;
}

static void write_done(void *arg, asciichat_error_t result) {
  fixture_t *fixture = static_cast<fixture_t *>(arg);
  if (fixture->expire && fixture->push)
    ASCIICHAT_WORKER_ASSERT(result == ASCIICHAT_OK || result == ERROR_NETWORK);
  else
    ASCIICHAT_WORKER_ASSERT((result) ==
                            ((fixture->cancel ? ERROR_NETWORK : ASCIICHAT_OK)));
  ++fixture->completions;
  if (fixture->push && fixture->acknowledged && fixture->completions == 3)
    platform_event_stream_close(fixture->stream, ASCIICHAT_OK);
}
static void work(void *arg) {
  fixture_t *fixture = static_cast<fixture_t *>(arg);
  socket_buffer_t buffer = {fixture->data, fixture->length};
  ASCIICHAT_WORKER_ASSERT(
      (platform_event_stream_write(fixture->stream, &buffer, 1, write_done,
                                   fixture)) == (ASCIICHAT_OK));
  ++fixture->jobs;
}
static void work_done(platform_event_stream_t *stream, void *arg,
                      bool closing) {
  (void)arg;
  if (!closing)
    ASCIICHAT_WORKER_ASSERT((platform_event_stream_resume(stream)) ==
                            (ASCIICHAT_OK));
}
static void read_data(platform_event_stream_t *stream, const void *data,
                      size_t length, void *arg) {
  fixture_t *fixture = static_cast<fixture_t *>(arg);
  if (fixture->push) {
    fixture->acknowledged = true;
    if (fixture->completions == 3)
      platform_event_stream_close(stream, ASCIICHAT_OK);
    return;
  }
  fixture->data = data;
  fixture->length = length;
  ASCIICHAT_WORKER_ASSERT(
      (platform_event_stream_work(stream, work, work_done, fixture)) ==
      (ASCIICHAT_OK));
}
static void closed(void *arg, asciichat_error_t result) {
  fixture_t *fixture = static_cast<fixture_t *>(arg);
  ASCIICHAT_WORKER_ASSERT((result) ==
                          ((fixture->cancel   ? ERROR_NETWORK
                            : fixture->expire ? ERROR_NETWORK_TIMEOUT
                                              : ASCIICHAT_OK)));
  ++fixture->closed;
  ASCIICHAT_WORKER_ASSERT((fixture->queued_bytes) == (0));
  if (fixture->completions)
    ASCIICHAT_WORKER_ASSERT(fixture->peak_queued_bytes > 0);
  platform_event_loop_stop(fixture->loop);
}
static void accepted(platform_event_stream_t *stream, void *arg) {
  fixture_t *fixture = static_cast<fixture_t *>(arg);
  ++fixture->accepted;
  fixture->stream = stream;
  platform_event_stream_observe_queue(stream, queue_observed, fixture);
  if (!fixture->zerocopy)
    platform_event_stream_set_zerocopy(stream, false);
  ASCIICHAT_WORKER_ASSERT(
      (platform_event_stream_start(stream, read_data, closed, fixture)) ==
      (ASCIICHAT_OK));
  ASCIICHAT_WORKER_ASSERT(
      (platform_event_stream_deadline(stream, fixture->expire ? 50 : 10000)) ==
      (ASCIICHAT_OK));
  socket_buffer_t oversize = {"x", 17 * 1024 * 1024};
  ASCIICHAT_WORKER_ASSERT(
      (platform_event_stream_write(stream, &oversize, 1, NULL, NULL)) ==
      (ERROR_NETWORK_SIZE));
  CLEAR_ERRNO_ALL();
  if (fixture->push) {
    size_t length = fixture->expire ? 8 * 1024 * 1024 : 256 * 1024;
    char *bytes = static_cast<char *>(buffer_alloc(NULL, length));
    ASCIICHAT_WORKER_ASSERT((bytes) != (NULL));
    memset(bytes, 0x5a, length);
    socket_buffer_t buffer = {bytes, length};
    socket_buffer_t prefix = {"prefix", 6}, suffix = {"suffix", 6};
    if (!fixture->expire)
      ASCIICHAT_WORKER_ASSERT(
          (platform_event_stream_write(stream, &prefix, 1, write_done,
                                       fixture)) == (ASCIICHAT_OK));
    ASCIICHAT_WORKER_ASSERT(
        (platform_event_stream_write(stream, &buffer, 1, write_done,
                                     fixture)) == (ASCIICHAT_OK));
    // Submission copies the caller's data before returning.
    memset(bytes, 0xa5, length);
    buffer_release(bytes);
    if (!fixture->expire)
      ASCIICHAT_WORKER_ASSERT(
          (platform_event_stream_write(stream, &suffix, 1, write_done,
                                       fixture)) == (ASCIICHAT_OK));
    if (fixture->drain) {
      platform_event_stream_request_close(stream, ASCIICHAT_OK);
      ASCIICHAT_WORKER_ASSERT(
          (platform_event_stream_write(stream, &suffix, 1, NULL, NULL)) !=
          (ASCIICHAT_OK));
      CLEAR_ERRNO_ALL();
    }
  } else if (fixture->cancel) {
    char bytes[65536] = {0};
    socket_buffer_t buffer = {bytes, sizeof(bytes)};
    for (unsigned i = 0; i < 256; ++i)
      ASCIICHAT_WORKER_ASSERT(
          (platform_event_stream_write(stream, &buffer, 1, write_done,
                                       fixture)) == (ASCIICHAT_OK));
    ASCIICHAT_WORKER_ASSERT(
        (platform_event_stream_write(stream, &buffer, 1, write_done,
                                     fixture)) == (ERROR_NETWORK_SIZE));
    ASCIICHAT_WORKER_ASSERT((platform_event_stream_queued_bytes(stream)) ==
                            (16 * 1024 * 1024));
    CLEAR_ERRNO_ALL();
    platform_event_stream_close(stream, ERROR_NETWORK);
  }
}
static void *run_loop(void *arg) {
  fixture_t *fixture = static_cast<fixture_t *>(arg);
  socket_io_stats_reset();
  ASCIICHAT_WORKER_ASSERT((platform_event_loop_run(fixture->loop)) ==
                          (ASCIICHAT_OK));
  fixture->stats = socket_io_stats_get();
  return NULL;
}

static void event_test(bool expire, bool cancel, bool push, bool zerocopy,
                       bool drain) {
  fixture_t fixture = {.expire = expire,
                       .cancel = cancel,
                       .push = push,
                       .zerocopy = zerocopy,
                       .drain = drain};
  ASCIICHAT_WORKER_ASSERT((platform_event_loop_create(&fixture.loop)) ==
                          (ASCIICHAT_OK));
  socket_t listener =
      socket_create("event-test-listener", AF_INET, SOCK_STREAM, 0);
  ASCIICHAT_WORKER_ASSERT((listener) != (INVALID_SOCKET_VALUE));
  struct sockaddr_in address = {.sin_family = AF_INET,
                                .sin_addr.s_addr =
                                    HOST_TO_NET_U32(INADDR_LOOPBACK)};
  ASCIICHAT_WORKER_ASSERT((socket_bind(listener, (struct sockaddr *)&address,
                                       sizeof(address))) == (0));
  ASCIICHAT_WORKER_ASSERT((socket_listen(listener, 16)) == (0));
  socklen_t size = sizeof(address);
  ASCIICHAT_WORKER_ASSERT(
      (socket_getsockname(listener, (struct sockaddr *)&address, &size)) ==
      (0));
  platform_event_listener_t *event_listener;
  ASCIICHAT_WORKER_ASSERT(
      (platform_event_listen(fixture.loop, &listener, accepted, &fixture,
                             &event_listener)) == (ASCIICHAT_OK));
  ASCIICHAT_WORKER_ASSERT((listener) == (INVALID_SOCKET_VALUE));
  platform_thread_t thread;
  ASCIICHAT_WORKER_ASSERT(
      (platform_thread_create(&thread, "event_test", run_loop, &fixture)) ==
      (ASCIICHAT_OK));
  socket_t client = socket_create("event-test-client", AF_INET, SOCK_STREAM, 0);
  if (push && expire) {
    int receive_buffer = 4096;
    ASCIICHAT_WORKER_ASSERT(
        (socket_setsockopt(client, SOL_SOCKET, SO_RCVBUF, &receive_buffer,
                           sizeof(receive_buffer))) == (0));
  }
  ASCIICHAT_WORKER_ASSERT((socket_connect(client, (struct sockaddr *)&address,
                                          sizeof(address))) == (0));
  if (push && !expire) {
    char received[256 * 1024 + 12];
    ASCIICHAT_WORKER_ASSERT(
        (recv_with_timeout(client, received, sizeof(received),
                           10 * NS_PER_SEC_INT)) ==
        ((ssize_t)sizeof(received)));
    ASCIICHAT_WORKER_ASSERT((memcmp(received, "prefix", 6)) == (0));
    for (size_t i = 6; i < sizeof(received) - 6; ++i)
      ASCIICHAT_WORKER_ASSERT((received[i]) == (0x5a));
    ASCIICHAT_WORKER_ASSERT(
        (memcmp(received + sizeof(received) - 6, "suffix", 6)) == (0));
    if (!drain)
      ASCIICHAT_WORKER_ASSERT(
          (send_with_timeout(client, "!", 1, NS_PER_SEC_INT)) == (1));
    char byte;
    ASCIICHAT_WORKER_ASSERT(
        recv_with_timeout(client, &byte, 1, 5 * NS_PER_SEC_INT) <= 0);
    CLEAR_ERRNO_ALL();
  } else if (!expire && !cancel) {
    char expected[256 * 1024], received[sizeof(expected)];
    memset(expected, 0x5a, sizeof(expected));
    ASCIICHAT_WORKER_ASSERT(
        (send_with_timeout(client, expected, sizeof(expected),
                           10 * NS_PER_SEC_INT)) ==
        ((ssize_t)sizeof(expected)));
    ASCIICHAT_WORKER_ASSERT(
        (recv_with_timeout(client, received, sizeof(received),
                           10 * NS_PER_SEC_INT)) ==
        ((ssize_t)sizeof(received)));
    ASCIICHAT_WORKER_ASSERT((memcmp(expected, received, sizeof(expected))) ==
                            (0));
    socket_shutdown(client, SHUT_WR);
  } else if (!push) {
    char byte;
    ASCIICHAT_WORKER_ASSERT(
        recv_with_timeout(client, &byte, 1, 5 * NS_PER_SEC_INT) <= 0);
    CLEAR_ERRNO_ALL();
  }
  ASCIICHAT_WORKER_ASSERT((thread_join(&thread, NULL)) == (ASCIICHAT_OK));
  ASCIICHAT_WORKER_ASSERT(fixture.accepted == 1 && fixture.closed == 1);
  ASCIICHAT_WORKER_ASSERT((fixture.completions) == ((push     ? (expire ? 1 : 3)
                                                     : cancel ? 256
                                                              : fixture.jobs)));
  if (push && !expire) {
    ASCIICHAT_WORKER_ASSERT((fixture.stats.zerocopy_calls) ==
                            (fixture.stats.zerocopy_completions));
    log_warn("Event output: zerocopy=%d submissions=%llu completions=%llu "
             "copied=%llu",
             zerocopy, (unsigned long long)fixture.stats.zerocopy_calls,
             (unsigned long long)fixture.stats.zerocopy_completions,
             (unsigned long long)fixture.stats.zerocopy_copied);
  }
  ASCIICHAT_WORKER_ASSERT((platform_event_loop_destroy(fixture.loop)) ==
                          (ASCIICHAT_OK));
  socket_close(client);
}

extern "C" void accepted_start_failure_test(void);

void network_event_test_setup(void) {
  log_init(NULL, LOG_WARN, false, false);
  errno_suppress(true);
  ASCIICHAT_WORKER_ASSERT((socket_init()) == (ASCIICHAT_OK));
}

void network_event_test_teardown(void) {
  buffer_stats_t stats;
  buffer_domain_stats(buffer_default_domain(), &stats);
  ASCIICHAT_WORKER_ASSERT((stats.outstanding) == (0));
  buffer_system_cleanup();
  ASCIICHAT_WORKER_ASSERT((buffer_process_reserved()) == (0));
  socket_cleanup();
  log_destroy();
}
void event_test_accepted_start_failure(void) { accepted_start_failure_test(); }

void event_test_decoder_fragmentation_and_reuse(void) { decoder_tests(); }

void event_test_echo(void) { event_test(false, false, false, false, false); }

void event_test_deadline(void) { event_test(true, false, false, false, false); }

void event_test_cancel_echo(void) {
  event_test(false, true, false, false, false);
}

void event_test_push(void) { event_test(false, false, true, false, false); }

void event_test_zerocopy_push(void) {
  event_test(false, false, true, true, false);
}

void event_test_cancel_zerocopy(void) {
  event_test(false, true, false, true, false);
}

void event_test_expire_push(void) {
  event_test(true, false, true, false, false);
}

void event_test_expire_zerocopy(void) {
  event_test(true, false, true, true, false);
}

void event_test_drain_push(void) {
  event_test(false, false, true, false, true);
}

void event_test_drain_zerocopy(void) {
  event_test(false, false, true, true, true);
}

namespace {
struct ContractFixture {
  ContractFixture() { network_event_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        network_event_test_teardown();
      } catch (...) {
        // Catch2 has already recorded the cleanup assertion; preserve the
        // original test failure while unwinding.
      }
    } else {
      network_event_test_teardown();
    }
  }
};
} // namespace

TEST_CASE_METHOD(ContractFixture, "network_events/accepted_start_failure",
                 "[network_events] [contract]") {
  event_test_accepted_start_failure();
}

TEST_CASE_METHOD(ContractFixture,
                 "network_events/decoder_fragmentation_and_reuse",
                 "[network_events] [contract]") {
  event_test_decoder_fragmentation_and_reuse();
}

TEST_CASE_METHOD(ContractFixture, "network_events/echo",
                 "[network_events] [contract]") {
  event_test_echo();
}

TEST_CASE_METHOD(ContractFixture, "network_events/deadline",
                 "[network_events] [contract]") {
  event_test_deadline();
}

TEST_CASE_METHOD(ContractFixture, "network_events/cancel_echo",
                 "[network_events] [contract]") {
  event_test_cancel_echo();
}

TEST_CASE_METHOD(ContractFixture, "network_events/push",
                 "[network_events] [contract]") {
  event_test_push();
}

TEST_CASE_METHOD(ContractFixture, "network_events/zerocopy_push",
                 "[network_events] [contract]") {
  event_test_zerocopy_push();
}

TEST_CASE_METHOD(ContractFixture, "network_events/cancel_zerocopy",
                 "[network_events] [contract]") {
  event_test_cancel_zerocopy();
}

TEST_CASE_METHOD(ContractFixture, "network_events/expire_push",
                 "[network_events] [contract]") {
  event_test_expire_push();
}

TEST_CASE_METHOD(ContractFixture, "network_events/expire_zerocopy",
                 "[network_events] [contract]") {
  event_test_expire_zerocopy();
}

TEST_CASE_METHOD(ContractFixture, "network_events/drain_push",
                 "[network_events] [contract]") {
  event_test_drain_push();
}

TEST_CASE_METHOD(ContractFixture, "network_events/drain_zerocopy",
                 "[network_events] [contract]") {
  event_test_drain_zerocopy();
}
