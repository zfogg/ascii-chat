#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>
/** Isolated preparation benchmark; no sockets, queue copies, or kernel time. */
#include <ascii-chat/network/acip/prepare.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/time.h>
#include <string.h>

static void prepare(crypto_context_t *crypto, const socket_buffer_t *slices,
                    size_t count, size_t size, int transport, bool legacy) {
  // 0: synchronous TCP, 1: async TCP, 2: WebSocket (already contiguous).
  if (!crypto) {
    if (!legacy) {
      acip_packet_plan_t plan;
      REQUIRE((acip_packet_plan(NULL, slices, count, &plan) == ASCIICHAT_OK &&
               !plan.encrypt));
    }
    return;
  }
  packet_header_t outer;
  acip_packet_plan_t plan;
  size_t capacity = size + CRYPTO_NONCE_SIZE + CRYPTO_MAC_SIZE, length = 0;
  if (!legacy) {
    REQUIRE((acip_packet_plan(crypto, slices, count, &plan) == ASCIICHAT_OK &&
             plan.encrypt));
    capacity = plan.ciphertext_capacity;
  }
  uint8_t *storage = (uint8_t *)buffer_alloc(
      NULL, capacity + (transport == 1 ? 0 : sizeof(outer)));
  REQUIRE(storage);
  uint8_t *ciphertext = storage + (transport == 1 ? 0 : sizeof(outer));
  if (legacy) {
    uint8_t *gathered = NULL;
    const uint8_t *plain = (const uint8_t *)slices[0].data;
    if (transport == 1 || count > 1) {
      gathered = (uint8_t *)buffer_alloc(NULL, size);
      REQUIRE(gathered);
      size_t offset = 0;
      for (size_t i = 0; i < count; ++i) {
        if (slices[i].len)
          memcpy(gathered + offset, slices[i].data, slices[i].len);
        offset += slices[i].len;
      }
      plain = gathered;
    }
    REQUIRE(crypto_encrypt(crypto, plain, size, ciphertext, capacity,
                           &length) == CRYPTO_OK);
    buffer_release(gathered);
    outer = (packet_header_t){
        .magic = HOST_TO_NET_U64(PACKET_MAGIC),
        .type = HOST_TO_NET_U16(PACKET_TYPE_ENCRYPTED),
        .length = HOST_TO_NET_U32((uint32_t)length),
        .crc32 = HOST_TO_NET_U32(asciichat_crc32(ciphertext, length)),
        .client_id = 0};
    if (transport == 2) {
      uint8_t *wire = (uint8_t *)buffer_alloc(NULL, sizeof(outer) + length);
      REQUIRE(wire);
      memcpy(wire, &outer, sizeof(outer));
      memcpy(wire + sizeof(outer), ciphertext, length);
      buffer_release(wire);
    } else if (transport == 0) {
      memcpy(storage, &outer, sizeof(outer));
    }
  } else {
    REQUIRE(acip_packet_encrypt(crypto, &plan, NULL, ciphertext, capacity,
                                &outer, &length) == ASCIICHAT_OK);
    if (transport != 1)
      memcpy(storage, &outer, sizeof(outer));
  }
  buffer_release(storage);
}

TEST_CASE("acip_prepare/legacy_and_planned_paths",
          "[acip_prepare] [benchmark]") {
  log_init(NULL, LOG_WARN, false, false);
  errno_suppress(true);
  crypto_context_t crypto;
  REQUIRE(crypto_init(&crypto) == CRYPTO_OK);
  crypto.key_exchange_complete = true;
  crypto.handshake_complete = true;
  const size_t size = 65536, iterations = 2000;
  uint8_t *packet = (uint8_t *)buffer_alloc(NULL, size);
  REQUIRE(packet);
  memset(packet, 0x5a, size);
  packet_header_t header = {.magic = HOST_TO_NET_U64(PACKET_MAGIC),
                            .type = HOST_TO_NET_U16(PACKET_TYPE_IMAGE_FRAME)};
  memcpy(packet, &header, sizeof(header));
  socket_buffer_t slices[] = {{packet, sizeof(header)},
                              {packet + sizeof(header), size - sizeof(header)}};
  socket_buffer_t contiguous = {packet, size};
  BENCHMARK("prepare paths") {
    for (int repeat = 0; repeat < 3; ++repeat) {
      for (int transport = 0; transport < 3; ++transport) {
        for (int vector = 0; vector < (transport == 2 ? 1 : 2); ++vector) {
          for (int encrypted = 0; encrypted < 2; ++encrypted) {
            for (int order = 0; order < 2; ++order) {
              bool legacy = (order + repeat) % 2 == 0;
              uint64_t start = time_get_ns();
              for (size_t i = 0; i < iterations; ++i)
                prepare(encrypted ? &crypto : NULL,
                        vector ? slices : &contiguous, vector ? 2 : 1, size,
                        transport, legacy);
              uint64_t elapsed = time_get_ns() - start;
              log_warn("prepare-bench run=%d transport=%d vectors=%d "
                       "encrypted=%d legacy=%d MiB/s=%.2f",
                       repeat, transport, vector, encrypted, legacy,
                       (double)size * iterations * 1e9 / elapsed / 1048576.0);
            }
          }
        }
      }
    }
    return 0;
  };
  buffer_release(packet);
  crypto_destroy(&crypto);
  buffer_system_cleanup();
  REQUIRE(buffer_process_reserved() == 0);
  log_destroy();
}
