#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
/** Isolated preparation benchmark; no sockets, queue copies, or kernel time. */
#include <ascii-chat/network/acip/prepare.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/util/endian.h>
#include <string.h>

enum class Transport { Tcp, AsyncTcp, WebSocket };

static bool prepare(crypto_context_t *crypto, const socket_buffer_t *slices,
                    size_t count, size_t size, Transport transport,
                    bool legacy) {
  if (!crypto) {
    acip_packet_plan_t plan;
    return acip_packet_plan(nullptr, slices, count, &plan) == ASCIICHAT_OK &&
           !plan.encrypt;
  }

  packet_header_t outer;
  acip_packet_plan_t plan;
  size_t capacity = size + CRYPTO_NONCE_SIZE + CRYPTO_MAC_SIZE, length = 0;
  if (!legacy) {
    if (acip_packet_plan(crypto, slices, count, &plan) != ASCIICHAT_OK ||
        !plan.encrypt)
      return false;
    capacity = plan.ciphertext_capacity;
  }
  size_t header_size = transport == Transport::AsyncTcp ? 0 : sizeof(outer);
  uint8_t *storage = (uint8_t *)buffer_alloc(NULL, capacity + header_size);
  if (!storage)
    return false;
  uint8_t *ciphertext = storage + header_size;
  if (legacy) {
    uint8_t *gathered = NULL;
    const uint8_t *plain = (const uint8_t *)slices[0].data;
    if (transport == Transport::AsyncTcp || count > 1) {
      gathered = (uint8_t *)buffer_alloc(NULL, size);
      if (!gathered) {
        buffer_release(storage);
        return false;
      }
      size_t offset = 0;
      for (size_t i = 0; i < count; ++i) {
        if (slices[i].len)
          memcpy(gathered + offset, slices[i].data, slices[i].len);
        offset += slices[i].len;
      }
      plain = gathered;
    }
    bool encrypted = crypto_encrypt(crypto, plain, size, ciphertext, capacity,
                                    &length) == CRYPTO_OK;
    buffer_release(gathered);
    if (!encrypted) {
      buffer_release(storage);
      return false;
    }
    outer = (packet_header_t){
        .magic = HOST_TO_NET_U64(PACKET_MAGIC),
        .type = HOST_TO_NET_U16(PACKET_TYPE_ENCRYPTED),
        .length = HOST_TO_NET_U32((uint32_t)length),
        .crc32 = HOST_TO_NET_U32(asciichat_crc32(ciphertext, length)),
        .client_id = 0};
    if (transport == Transport::WebSocket) {
      uint8_t *wire = (uint8_t *)buffer_alloc(NULL, sizeof(outer) + length);
      if (!wire) {
        buffer_release(storage);
        return false;
      }
      memcpy(wire, &outer, sizeof(outer));
      memcpy(wire + sizeof(outer), ciphertext, length);
      buffer_release(wire);
    } else if (transport == Transport::Tcp) {
      memcpy(storage, &outer, sizeof(outer));
    }
  } else {
    if (acip_packet_encrypt(crypto, &plan, NULL, ciphertext, capacity, &outer,
                            &length) != ASCIICHAT_OK) {
      buffer_release(storage);
      return false;
    }
    if (header_size)
      memcpy(storage, &outer, sizeof(outer));
  }
  buffer_release(storage);
  return true;
}

TEST_CASE("acip_prepare/legacy_and_planned_paths",
          "[acip_prepare] [benchmark]") {
  log_init(NULL, LOG_WARN, false, false);
  errno_suppress(true);
  crypto_context_t crypto;
  REQUIRE(crypto_init(&crypto) == CRYPTO_OK);
  crypto.key_exchange_complete = true;
  crypto.handshake_complete = true;
  const size_t size = 65536;
  uint8_t *packet = (uint8_t *)buffer_alloc(NULL, size);
  REQUIRE(packet);
  memset(packet, 0x5a, size);
  packet_header_t header = {};
  header.magic = HOST_TO_NET_U64(PACKET_MAGIC);
  header.type = HOST_TO_NET_U16(PACKET_TYPE_IMAGE_FRAME);
  memcpy(packet, &header, sizeof(header));
  socket_buffer_t slices[] = {{packet, sizeof(header)},
                              {packet + sizeof(header), size - sizeof(header)}};
  socket_buffer_t contiguous = {packet, size};
  const auto [name, transport, vectors] =
      GENERATE(table<const char *, Transport, bool>({
          {"TCP contiguous", Transport::Tcp, false},
          {"TCP vectors", Transport::Tcp, true},
          {"async TCP contiguous", Transport::AsyncTcp, false},
          {"async TCP vectors", Transport::AsyncTcp, true},
          {"WebSocket", Transport::WebSocket, false},
      }));
  const socket_buffer_t *input = vectors ? slices : &contiguous;
  const size_t count = vectors ? 2 : 1;
  DYNAMIC_SECTION(name) {
    REQUIRE(prepare(nullptr, input, count, size, transport, false));
    REQUIRE(prepare(&crypto, input, count, size, transport, true));
    REQUIRE(prepare(&crypto, input, count, size, transport, false));
    BENCHMARK("Plan plaintext packet") {
      return prepare(nullptr, input, count, size, transport, false);
    };
    BENCHMARK("Prepare legacy encrypted packet") {
      return prepare(&crypto, input, count, size, transport, true);
    };
    BENCHMARK("Prepare planned encrypted packet") {
      return prepare(&crypto, input, count, size, transport, false);
    };
  }
  buffer_release(packet);
  crypto_destroy(&crypto);
  buffer_system_cleanup();
  REQUIRE(buffer_process_reserved() == 0);
  log_destroy();
}
