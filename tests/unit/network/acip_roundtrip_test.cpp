#include <ascii-chat/buffer.h>
#include <ascii-chat/crypto/session.h>
#include <ascii-chat/network/acip/client.h>
#include <ascii-chat/network/acip/send.h>
#include <ascii-chat/network/acip/server.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/util/endian.h>
#include <catch2/catch_test_macros.hpp>
#include <string.h>

TEST_CASE("ACIP 64-bit network conversion preserves all wire bytes",
          "[acip][unit]") {
  const uint64_t value = UINT64_C(0x89ABCDEF012345FF);
  const uint8_t expected[] = {0x89, 0xAB, 0xCD, 0xEF, 0x01, 0x23, 0x45, 0xFF};
  const uint64_t packed = HOST_TO_NET_U64(value);
  REQUIRE(memcmp(&packed, expected, sizeof(packed)) == 0);
  REQUIRE(endian_pack_u64(value) == packed);
  uint64_t received;
  memcpy(&received, expected, sizeof(received));
  REQUIRE(NET_TO_HOST_U64(received) == value);
  REQUIRE(endian_unpack_u64(received) == value);
}

typedef struct {
  uint8_t wire[4096];
  size_t length;
  unsigned sends, callbacks;
  uint32_t streams;
  bool connected;
  asciichat_error_t failure;
  void *client;
} wire_t;

static asciichat_error_t send_wire(acip_transport_t *transport,
                                   const void *data, size_t length) {
  wire_t *wire = (wire_t *)transport->user_data;
  if (wire->failure)
    return wire->failure;
  REQUIRE((length) <= (sizeof(wire->wire)));
  memcpy(wire->wire, data, length);
  wire->length = length;
  wire->sends++;
  return ASCIICHAT_OK;
}

static asciichat_error_t recv_wire(acip_transport_t *transport, void **data,
                                   size_t *length, void **allocated) {
  wire_t *wire = (wire_t *)transport->user_data;
  if (wire->failure)
    return wire->failure;
  if (!wire->connected && !wire->length)
    return ERROR_NETWORK;
  *allocated = buffer_alloc(NULL, wire->length ? wire->length : 1);
  REQUIRE((*allocated) != nullptr);
  memcpy(*allocated, wire->wire, wire->length);
  *data = *allocated;
  *length = wire->length;
  return ASCIICHAT_OK;
}

static bool connected(acip_transport_t *transport) {
  return ((wire_t *)transport->user_data)->connected;
}
static bool pending(acip_transport_t *transport) {
  return ((wire_t *)transport->user_data)->length != 0;
}
static socket_t no_socket(acip_transport_t *transport) {
  (void)transport;
  return INVALID_SOCKET_VALUE;
}
static const acip_transport_methods_t methods = {.send = send_wire,
                                                 .recv = recv_wire,
                                                 .is_connected = connected,
                                                 .has_pending_data = pending,
                                                 .get_socket = no_socket};

static void client_ping(void *context) { ((wire_t *)context)->callbacks++; }
static void stream_start(uint32_t flags, void *client, void *context) {
  wire_t *wire = (wire_t *)context;
  wire->callbacks++;
  wire->streams = flags;
  wire->client = client;
}
static void server_ping(void *client, void *context) {
  stream_start(0, client, context);
}

TEST_CASE("acip_roundtrip/"
          "authenticated_envelopes_validate_inner_boundaries_before_dispatch",
          "[acip_roundtrip] [unit]") {
  crypto_context_t sender, receiver;
  REQUIRE((crypto_init(&sender)) == (CRYPTO_OK));
  REQUIRE((crypto_init(&receiver)) == (CRYPTO_OK));
  uint8_t sender_key[32], receiver_key[32];
  REQUIRE((crypto_get_public_key(&sender, sender_key)) == (CRYPTO_OK));
  REQUIRE((crypto_get_public_key(&receiver, receiver_key)) == (CRYPTO_OK));
  REQUIRE((crypto_set_peer_public_key(&sender, receiver_key)) == (CRYPTO_OK));
  REQUIRE((crypto_set_peer_public_key(&receiver, sender_key)) == (CRYPTO_OK));
  sender.handshake_complete = receiver.handshake_complete = true;
  wire_t wire = {.connected = true};
  acip_transport_t transport = {
      .methods = &methods, .user_data = &wire, .crypto_ctx = &receiver};
  acip_client_callbacks_t client = {.on_ping = client_ping, .app_ctx = &wire};
  acip_server_callbacks_t server = {.on_ping = server_ping, .app_ctx = &wire};
  for (unsigned peer = 0; peer < 2; ++peer) {
    for (unsigned scenario = 0; scenario < 4; ++scenario) {
      uint8_t plaintext[sizeof(packet_header_t) + 4] = {0};
      packet_header_t header = {
          .magic = HOST_TO_NET_U64(PACKET_MAGIC),
          .type = HOST_TO_NET_U16(PACKET_TYPE_PING),
          .length = HOST_TO_NET_U32(scenario == 2 ? UINT32_MAX : 4),
          .crc32 =
              HOST_TO_NET_U32(asciichat_crc32(plaintext + sizeof(header), 4))};
      memcpy(plaintext, &header, sizeof(header));
      uint8_t ciphertext[2048];
      size_t ciphertext_length;
      size_t length = scenario == 1 ? sizeof(header) - 1 : sizeof(plaintext);
      crypto_session_t *session = NULL;
      REQUIRE((crypto_session_lock(&sender, &session)) == (ASCIICHAT_OK));
      REQUIRE((crypto_record_seal_into(&session->records, ACIP_TRAFFIC_CONTROL,
                                       CRYPTO_RECORD_RELIABLE, plaintext,
                                       length, ciphertext, sizeof(ciphertext),
                                       &ciphertext_length)) == (ASCIICHAT_OK));
      crypto_session_unlock(session);
      if (scenario == 3)
        ciphertext[ciphertext_length - 1] ^= 1;
      REQUIRE((packet_send_via_transport(&transport, PACKET_TYPE_ENCRYPTED,
                                         ciphertext, ciphertext_length, 0)) ==
              (ASCIICHAT_OK));
      wire.callbacks = 0;
      asciichat_error_t result =
          peer ? acip_server_receive_and_dispatch(&transport, &wire, &server)
               : acip_client_receive_and_dispatch(&transport, &client);
      asciichat_error_t expected = !scenario       ? ASCIICHAT_OK
                                   : scenario == 3 ? ERROR_CRYPTO
                                                   : ERROR_NETWORK_PROTOCOL;
      REQUIRE((result) == (expected));
      REQUIRE((wire.callbacks) == (scenario ? 0 : 1));
    }
  }
  crypto_destroy(&sender);
  crypto_destroy(&receiver);
}

static void check_packet(wire_t *wire, packet_type_t type, const void *payload,
                         size_t length) {
  packet_header_t header;
  REQUIRE((wire->length) == (sizeof(header) + length));
  memcpy(&header, wire->wire, sizeof(header));
  REQUIRE((NET_TO_HOST_U64(header.magic)) == (PACKET_MAGIC));
  REQUIRE((NET_TO_HOST_U16(header.type)) == (type));
  REQUIRE((NET_TO_HOST_U32(header.length)) == (length));
  REQUIRE((NET_TO_HOST_U32(header.crc32)) ==
          (asciichat_crc32(payload, length)));
  if (length)
    REQUIRE(std::memcmp((wire->wire + sizeof(header)), (payload), (length)) ==
            0);
}

TEST_CASE(
    "acip_roundtrip/"
    "control_senders_produce_network_order_packets_and_receiver_dispatches",
    "[acip_roundtrip] [unit]") {
  wire_t wire = {.connected = true};
  acip_transport_t transport = {.methods = &methods, .user_data = &wire};
  int client;
  acip_server_callbacks_t callbacks = {.on_stream_start = stream_start,
                                       .on_stream_stop = stream_start,
                                       .app_ctx = &wire};
  const uint8_t values[] = {0, 1, 3, 0xff};
  for (size_t i = 0; i < sizeof(values); ++i) {
    uint32_t payload = HOST_TO_NET_U32(values[i]);
    REQUIRE((acip_send_stream_start(&transport, values[i])) == (ASCIICHAT_OK));
    check_packet(&wire, PACKET_TYPE_STREAM_START, &payload, sizeof(payload));
    wire.callbacks = 0;
    REQUIRE((acip_server_receive_and_dispatch(&transport, &client,
                                              &callbacks)) == (ASCIICHAT_OK));
    REQUIRE((wire.callbacks) == (1));
    REQUIRE((wire.streams) == (values[i]));
    REQUIRE((wire.client) == (&client));
    REQUIRE((acip_send_stream_stop(&transport, values[i])) == (ASCIICHAT_OK));
    check_packet(&wire, PACKET_TYPE_STREAM_STOP, &payload, sizeof(payload));
    REQUIRE((acip_server_receive_and_dispatch(&transport, &client,
                                              &callbacks)) == (ASCIICHAT_OK));
    REQUIRE((wire.callbacks) == (2));
  }
  REQUIRE((acip_send_clear_console(&transport)) == (ASCIICHAT_OK));
  check_packet(&wire, PACKET_TYPE_CLEAR_CONSOLE, NULL, 0);
  const uint8_t capabilities[] = {0, 1, 0xfe, 0xff};
  REQUIRE((acip_send_capabilities(&transport, capabilities,
                                  sizeof(capabilities))) == (ASCIICHAT_OK));
  check_packet(&wire, PACKET_TYPE_CLIENT_CAPABILITIES, capabilities,
               sizeof(capabilities));
  protocol_version_packet_t version = {0};
  REQUIRE((acip_send_protocol_version(&transport, &version)) == (ASCIICHAT_OK));
  check_packet(&wire, PACKET_TYPE_PROTOCOL_VERSION, &version, sizeof(version));
  server_state_packet_t state = {0};
  REQUIRE((acip_send_server_state(&transport, &state)) == (ASCIICHAT_OK));
  check_packet(&wire, PACKET_TYPE_SERVER_STATE, &state, sizeof(state));
}

TEST_CASE("acip_roundtrip/"
          "client_receive_returns_owned_payload_and_dispatches_after_release",
          "[acip_roundtrip] [unit]") {
  wire_t wire = {.connected = true};
  acip_transport_t transport = {.methods = &methods, .user_data = &wire};
  uint8_t payload[] = {0, 1, 0xff};
  REQUIRE((packet_send_via_transport(&transport, PACKET_TYPE_PING, payload,
                                     sizeof(payload), 0)) == (ASCIICHAT_OK));
  packet_envelope_t envelope;
  REQUIRE((acip_client_receive_packet(&transport, &envelope)) ==
          (ASCIICHAT_OK));
  REQUIRE((envelope.type) == (PACKET_TYPE_PING));
  REQUIRE((envelope.len) == (sizeof(payload)));
  REQUIRE((envelope.allocated_buffer) != nullptr);
  REQUIRE(std::memcmp((envelope.data), (payload), (sizeof(payload))) == 0);
  buffer_release(envelope.allocated_buffer);
  acip_client_callbacks_t callbacks = {.on_ping = client_ping,
                                       .app_ctx = &wire};
  REQUIRE((acip_client_receive_and_dispatch(&transport, &callbacks)) ==
          (ASCIICHAT_OK));
  REQUIRE((wire.callbacks) == (1));
}

TEST_CASE("acip_roundtrip/client_drains_queued_packet_after_disconnect",
          "[acip_roundtrip] [unit]") {
  wire_t wire = {.connected = true};
  acip_transport_t transport = {.methods = &methods, .user_data = &wire};
  REQUIRE((packet_send_via_transport(&transport, PACKET_TYPE_PING, NULL, 0,
                                     0)) == (ASCIICHAT_OK));
  wire.connected = false;
  packet_envelope_t envelope;
  REQUIRE((acip_client_receive_packet(&transport, &envelope)) ==
          (ASCIICHAT_OK));
  REQUIRE((envelope.type) == (PACKET_TYPE_PING));
  buffer_release(envelope.allocated_buffer);
}

TEST_CASE(
    "acip_roundtrip/incomplete_headers_and_inconsistent_lengths_never_dispatch",
    "[acip_roundtrip] [unit]") {
  wire_t wire = {.connected = true};
  acip_transport_t transport = {.methods = &methods, .user_data = &wire};
  acip_server_callbacks_t server = {.on_stream_start = stream_start,
                                    .app_ctx = &wire};
  acip_client_callbacks_t client = {.on_ping = client_ping, .app_ctx = &wire};
  packet_envelope_t envelope;
  for (size_t length = 0; length < sizeof(packet_header_t); ++length) {
    wire.length = length;
    REQUIRE((acip_client_receive_packet(&transport, &envelope)) ==
            (ERROR_NETWORK_PROTOCOL));
    REQUIRE((envelope.allocated_buffer) == nullptr);
    REQUIRE((acip_server_receive_and_dispatch(&transport, NULL, &server)) ==
            (ERROR_NETWORK_PROTOCOL));
  }
  uint32_t payload = HOST_TO_NET_U32(3);
  REQUIRE((acip_send_stream_start(&transport, 3)) == (ASCIICHAT_OK));
  packet_header_t header;
  memcpy(&header, wire.wire, sizeof(header));
  const uint32_t wrong_lengths[] = {0, 3, 5, UINT32_MAX};
  for (size_t i = 0; i < sizeof(wrong_lengths) / sizeof(wrong_lengths[0]);
       ++i) {
    header.length = HOST_TO_NET_U32(wrong_lengths[i]);
    memcpy(wire.wire, &header, sizeof(header));
    REQUIRE((acip_client_receive_packet(&transport, &envelope)) ==
            (ERROR_NETWORK_PROTOCOL));
    REQUIRE((acip_server_receive_and_dispatch(&transport, NULL, &server)) ==
            (ERROR_NETWORK_PROTOCOL));
    REQUIRE((wire.callbacks) == (0));
  }
  REQUIRE((packet_send_via_transport(&transport, (packet_type_t)0xffff,
                                     &payload, sizeof(payload), 0)) ==
          (ASCIICHAT_OK));
  REQUIRE((acip_client_receive_and_dispatch(&transport, &client)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((acip_server_receive_and_dispatch(&transport, NULL, &server)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((wire.callbacks) == (0));
}

TEST_CASE("acip_roundtrip/missing_context_disconnection_and_backend_errors",
          "[acip_roundtrip] [unit]") {
  wire_t wire = {0};
  acip_transport_t transport = {.methods = &methods, .user_data = &wire};
  packet_envelope_t envelope;
  acip_client_callbacks_t client = {0};
  acip_server_callbacks_t server = {0};
  REQUIRE((acip_client_receive_packet(NULL, &envelope)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((acip_client_receive_packet(&transport, NULL)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((acip_client_receive_and_dispatch(&transport, NULL)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((acip_server_receive_and_dispatch(NULL, NULL, &server)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((acip_server_receive_and_dispatch(&transport, NULL, NULL)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((acip_client_receive_packet(&transport, &envelope)) ==
          (ERROR_NETWORK));
  REQUIRE((acip_server_receive_and_dispatch(&transport, NULL, &server)) ==
          (ERROR_NETWORK));
  wire.connected = true;
  const asciichat_error_t failures[] = {ERROR_NETWORK_TIMEOUT, ERROR_NETWORK,
                                        ERROR_CRYPTO};
  for (size_t i = 0; i < sizeof(failures) / sizeof(failures[0]); ++i) {
    wire.failure = failures[i];
    REQUIRE((acip_client_receive_and_dispatch(&transport, &client)) ==
            (failures[i]));
    REQUIRE((acip_server_receive_and_dispatch(&transport, NULL, &server)) ==
            (failures[i]));
    REQUIRE((acip_send_stream_start(&transport, 3)) == (failures[i]));
    REQUIRE((wire.sends) == (0));
    REQUIRE((wire.callbacks) == (0));
  }
  REQUIRE((acip_send_stream_start(NULL, 3)) == (ERROR_INVALID_PARAM));
  REQUIRE((acip_send_stream_stop(NULL, 3)) == (ERROR_INVALID_PARAM));
  REQUIRE((acip_send_clear_console(NULL)) == (ERROR_INVALID_PARAM));
  REQUIRE((acip_send_capabilities(&transport, NULL, 0)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((acip_send_protocol_version(&transport, NULL)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((acip_send_server_state(&transport, NULL)) == (ERROR_INVALID_PARAM));
}
