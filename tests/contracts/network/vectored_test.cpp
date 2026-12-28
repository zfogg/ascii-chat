#include "../worker_assert.h"
#include <catch2/catch_test_macros.hpp>
#define VECTORED_WORKER_REQUIRE ASCIICHAT_WORKER_ASSERT
#define VECTORED_REQUIRE(...) REQUIRE((__VA_ARGS__))
#include "../../standalone/network/vectored_fixture.h"

static void setup(void) {
  log_init(NULL, LOG_WARN, false, false);
  errno_suppress(true);
  REQUIRE((socket_init()) == (ASCIICHAT_OK));
}

static void teardown(void) {
  socket_cleanup();
  buffer_stats_t stats;
  buffer_domain_stats(buffer_default_domain(), &stats);
  REQUIRE((stats.outstanding) == (0));
  buffer_system_cleanup();
  REQUIRE((buffer_process_reserved()) == (0));
  log_destroy();
}

namespace {
struct vectored_fixture {
  vectored_fixture() { setup(); }
  ~vectored_fixture() { teardown(); }
};
} // namespace

TEST_CASE_METHOD(vectored_fixture, "vectored/crc_vectors",
                 "[vectored] [contract]") {
  crc_vectors();
}

TEST_CASE_METHOD(vectored_fixture, "vectored/deadline_and_validation",
                 "[vectored] [contract]") {
  deadline_and_validation();
}

TEST_CASE_METHOD(vectored_fixture, "vectored/message_fallback",
                 "[vectored] [contract]") {
  message_fallback();
}

TEST_CASE_METHOD(vectored_fixture, "vectored/media_wire_compatibility",
                 "[vectored] [contract]") {
  media_wire_compatibility();
}

TEST_CASE_METHOD(vectored_fixture, "vectored/malformed_and_disconnect",
                 "[vectored] [contract]") {
  malformed_and_disconnect();
}

TEST_CASE_METHOD(vectored_fixture, "vectored/concurrent_senders",
                 "[vectored] [contract]") {
  concurrent_senders();
}

TEST_CASE_METHOD(vectored_fixture, "vectored/full_duplex",
                 "[vectored] [contract]") {
  full_duplex();
}

TEST_CASE_METHOD(vectored_fixture, "vectored/zerocopy_cancellation",
                 "[vectored] [contract]") {
  zerocopy_cancellation();
}

TEST_CASE_METHOD(vectored_fixture, "vectored/plain_0",
                 "[vectored] [contract]") {
  roundtrip(0, false, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/encrypted_0",
                 "[vectored] [contract]") {
  roundtrip(0, true, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/plain_256",
                 "[vectored] [contract]") {
  roundtrip(256, false, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/encrypted_256",
                 "[vectored] [contract]") {
  roundtrip(256, true, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/plain_4096",
                 "[vectored] [contract]") {
  roundtrip(4096, false, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/encrypted_4096",
                 "[vectored] [contract]") {
  roundtrip(4096, true, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/plain_65536",
                 "[vectored] [contract]") {
  roundtrip(65536, false, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/encrypted_65536",
                 "[vectored] [contract]") {
  roundtrip(65536, true, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/plain_large_packet",
                 "[vectored] [contract]") {
  roundtrip(2u * 1024u * 1024u, false, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/encrypted_large_packet",
                 "[vectored] [contract]") {
  // Exercise a packet larger than the former 1 MiB crypto limit. The ACIP
  // packet limit remains smaller than the crypto primitive's 20 MiB cap.
  roundtrip(2u * 1024u * 1024u, true, 3, false, true);
}

TEST_CASE_METHOD(vectored_fixture, "vectored/maximum_packet",
                 "[vectored] [contract]") {
  roundtrip(MAX_RAW_VIDEO_PAYLOAD, false, 2, false, true);
}

TEST_CASE_METHOD(vectored_fixture,
                 "vectored/encrypted_tcp_fallback_releases_pooled_wire_buffers",
                 "[vectored] [contract]") {
  buffer_stats_t before, after;
  buffer_domain_stats(buffer_default_domain(), &before);
  roundtrip(65536, true, 3, false, false);
  buffer_domain_stats(buffer_default_domain(), &after);
  REQUIRE(after.outstanding == before.outstanding);
}
