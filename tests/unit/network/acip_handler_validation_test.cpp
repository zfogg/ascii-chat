#include <ascii-chat/network/acip/acds_server.h>
#include <ascii-chat/network/acip/client.h>
#include <ascii-chat/network/acip/handlers.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/video/h265/encoder.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>
#include <string.h>
#include <vector>

typedef struct {
  unsigned calls;
  uint32_t width, height, flags;
  size_t length;
  packet_type_t type;
  const void *payload;
  void *client;
  audio_batch_packet_t audio;
  float samples[4];
} observation_t;

static void client_audio(const audio_batch_packet_t *header,
                         const float *samples, size_t count, void *context) {
  observation_t *seen = (observation_t *)context;
  seen->calls++;
  seen->audio = *header;
  seen->length = count;
  REQUIRE((count) <= (4));
  memcpy(seen->samples, samples, count * sizeof(float));
}

static void server_audio(const audio_batch_packet_t *header,
                         const float *samples, size_t count, void *client,
                         void *context) {
  client_audio(header, samples, count, context);
  ((observation_t *)context)->client = client;
}

static void client_signal(void *context) {
  ((observation_t *)context)->calls++;
}

static void server_signal(void *client, void *context) {
  client_signal(context);
  ((observation_t *)context)->client = client;
}

static void stream_signal(uint32_t types, void *client, void *context) {
  server_signal(client, context);
  ((observation_t *)context)->flags = types;
}

TEST_CASE("acip_handlers/"
          "audio_batches_decode_wire_samples_and_metadata_for_both_peers",
          "[acip_handlers] [unit]") {
  acip_transport_t transport = {0};
  observation_t seen = {0};
  int client;
  acip_client_callbacks_t c = {.on_audio_batch = client_audio,
                               .app_ctx = &seen};
  acip_server_callbacks_t s = {.on_audio_batch = server_audio,
                               .app_ctx = &seen};
  struct {
    audio_batch_packet_t header;
    uint32_t samples[4];
  } packet = {.header = {.batch_count = HOST_TO_NET_U32(2),
                         .total_samples = HOST_TO_NET_U32(4),
                         .sample_rate = HOST_TO_NET_U32(48000),
                         .channels = HOST_TO_NET_U32(2)},
              .samples = {HOST_TO_NET_U32(0), HOST_TO_NET_U32(0x7fffffff),
                          HOST_TO_NET_U32(0x80000001),
                          HOST_TO_NET_U32(0x40000000)}};
  for (unsigned peer = 0; peer < 2; ++peer) {
    seen.calls = 0;
    asciichat_error_t result =
        peer ? acip_handle_server_packet(&transport, PACKET_TYPE_AUDIO_BATCH,
                                         &packet, sizeof(packet), &client, &s)
             : acip_handle_client_packet(&transport, PACKET_TYPE_AUDIO_BATCH,
                                         &packet, sizeof(packet), &c);
    REQUIRE((result) == (ASCIICHAT_OK));
    REQUIRE((seen.calls) == (1));
    REQUIRE((seen.audio.batch_count) == (2));
    REQUIRE((seen.audio.total_samples) == (4));
    REQUIRE((seen.audio.sample_rate) == (48000));
    REQUIRE((seen.audio.channels) == (2));
    REQUIRE((seen.length) == (4));
    REQUIRE((seen.samples[0]) == Catch::Approx(0));
    REQUIRE((seen.samples[1]) == Catch::Approx(1));
    REQUIRE((seen.samples[2]) == Catch::Approx(-1));
    REQUIRE((seen.samples[3]) == Catch::Approx(.5f));
    if (peer)
      REQUIRE((seen.client) == (&client));
  }
  const uint32_t rates[] = {8000,  16000, 24000, 32000,
                            44100, 48000, 96000, 192000};
  for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); ++i) {
    packet.header.sample_rate = HOST_TO_NET_U32(rates[i]);
    REQUIRE((acip_handle_client_packet(&transport, PACKET_TYPE_AUDIO_BATCH,
                                       &packet, sizeof(packet), &c)) ==
            (ASCIICHAT_OK));
    REQUIRE((seen.audio.sample_rate) == (rates[i]));
  }
  const uint32_t bad_rates[] = {0, 7999, 12345, 192001, UINT32_MAX};
  for (size_t i = 0; i < sizeof(bad_rates) / sizeof(bad_rates[0]); ++i) {
    packet.header.sample_rate = HOST_TO_NET_U32(bad_rates[i]);
    seen.calls = 0;
    REQUIRE((acip_handle_client_packet(&transport, PACKET_TYPE_AUDIO_BATCH,
                                       &packet, sizeof(packet), &c)) ==
            (ERROR_INVALID_PARAM));
    REQUIRE((seen.calls) == (0));
  }
  packet.header.sample_rate = HOST_TO_NET_U32(48000);
  const uint32_t bad_channels[] = {0, 9, UINT32_MAX};
  for (size_t i = 0; i < sizeof(bad_channels) / sizeof(bad_channels[0]); ++i) {
    packet.header.channels = HOST_TO_NET_U32(bad_channels[i]);
    REQUIRE((acip_handle_client_packet(&transport, PACKET_TYPE_AUDIO_BATCH,
                                       &packet, sizeof(packet), &c)) ==
            (ERROR_INVALID_PARAM));
  }
  packet.header.channels = HOST_TO_NET_U32(2);
  seen.calls = 0;
  for (size_t length = 0; length < sizeof(packet); ++length) {
    REQUIRE((acip_handle_client_packet(&transport, PACKET_TYPE_AUDIO_BATCH,
                                       &packet, length, &c)) ==
            (ERROR_INVALID_PARAM));
    REQUIRE((acip_handle_server_packet(&transport, PACKET_TYPE_AUDIO_BATCH,
                                       &packet, length, &client, &s)) ==
            (ERROR_INVALID_PARAM));
  }
  REQUIRE((seen.calls) == (0));
}

TEST_CASE(
    "acip_handlers/"
    "ping_pong_console_and_stream_controls_preserve_context_and_wire_flags",
    "[acip_handlers] [unit]") {
  acip_transport_t transport = {0};
  observation_t seen = {0};
  int client;
  acip_client_callbacks_t c = {.on_ping = client_signal,
                               .on_pong = client_signal,
                               .on_clear_console = client_signal,
                               .app_ctx = &seen};
  acip_server_callbacks_t s = {.on_ping = server_signal,
                               .on_pong = server_signal,
                               .on_client_leave = server_signal,
                               .on_stream_start = stream_signal,
                               .on_stream_stop = stream_signal,
                               .app_ctx = &seen};
  const packet_type_t client_types[] = {PACKET_TYPE_PING, PACKET_TYPE_PONG,
                                        PACKET_TYPE_CLEAR_CONSOLE};
  const packet_type_t server_types[] = {PACKET_TYPE_PING, PACKET_TYPE_PONG,
                                        PACKET_TYPE_CLIENT_LEAVE};
  for (size_t i = 0; i < 3; ++i) {
    seen.calls = 0;
    REQUIRE((acip_handle_client_packet(&transport, client_types[i], NULL, 0,
                                       &c)) == (ASCIICHAT_OK));
    REQUIRE((seen.calls) == (1));
    REQUIRE((acip_handle_server_packet(&transport, server_types[i], NULL, 0,
                                       &client, &s)) == (ASCIICHAT_OK));
    REQUIRE((seen.calls) == (2));
    REQUIRE((seen.client) == (&client));
  }
  const packet_type_t stream_types[] = {PACKET_TYPE_STREAM_START,
                                        PACKET_TYPE_STREAM_STOP};
  uint8_t unaligned[] = {0xff, 0x12, 0x34, 0xab, 0xcd};
  for (size_t i = 0; i < 2; ++i) {
    seen.calls = 0;
    for (size_t length = 0; length < 4; ++length)
      REQUIRE((acip_handle_server_packet(&transport, stream_types[i],
                                         unaligned + 1, length, &client, &s)) ==
              (ERROR_INVALID_PARAM));
    REQUIRE((seen.calls) == (0));
    REQUIRE((acip_handle_server_packet(&transport, stream_types[i],
                                       unaligned + 1, 4, &client, &s)) ==
            (ASCIICHAT_OK));
    REQUIRE((seen.calls) == (1));
    REQUIRE((seen.flags) == (0x1234abcd));
    REQUIRE((seen.client) == (&client));
  }
}

static void ascii_frame(const ascii_frame_packet_t *header, const void *data,
                        size_t length, void *context) {
  observation_t *seen = (observation_t *)context;
  seen->calls++;
  seen->width = header->width;
  seen->height = header->height;
  seen->flags = header->flags;
  seen->payload = data;
  seen->length = length;
}

static void image_frame(const image_frame_packet_t *header, const void *data,
                        size_t length, void *client, void *context) {
  observation_t *seen = (observation_t *)context;
  seen->calls++;
  seen->width = header->width;
  seen->height = header->height;
  seen->payload = data;
  seen->length = length;
  seen->client = client;
}

static void encoded_frame(uint32_t width, uint32_t height, uint8_t flags,
                          const void *data, size_t length, void *client,
                          void *context) {
  observation_t *seen = (observation_t *)context;
  seen->calls++;
  seen->width = width;
  seen->height = height;
  seen->flags = flags;
  seen->payload = data;
  seen->length = length;
  seen->client = client;
}

static void client_crypto(packet_type_t type, const void *data, size_t length,
                          void *context) {
  observation_t *seen = (observation_t *)context;
  seen->calls++;
  seen->type = type;
  seen->payload = data;
  seen->length = length;
}

static void server_crypto(packet_type_t type, const void *data, size_t length,
                          void *client, void *context) {
  client_crypto(type, data, length, context);
  ((observation_t *)context)->client = client;
}

TEST_CASE(
    "acip_handlers/"
    "ascii_header_is_converted_and_invalid_dimensions_never_reach_callback",
    "[acip_handlers] [unit]") {
  acip_transport_t transport = {0};
  observation_t seen = {0};
  acip_client_callbacks_t callbacks = {.on_ascii_frame = ascii_frame,
                                       .app_ctx = &seen};
  struct {
    ascii_frame_packet_t header;
    char body[7];
  } packet = {.header = {.width = HOST_TO_NET_U32(3),
                         .height = HOST_TO_NET_U32(2),
                         .flags = HOST_TO_NET_U32(5)},
              .body = {'o', 'n', 'e', '\n', 't', 'w', 'o'}};
  const size_t length = sizeof(packet.header) + sizeof(packet.body);
  REQUIRE((acip_handle_client_packet(&transport, PACKET_TYPE_ASCII_FRAME,
                                     &packet, length, &callbacks)) ==
          (ASCIICHAT_OK));
  REQUIRE((seen.calls) == (1));
  REQUIRE((seen.width) == (3));
  REQUIRE((seen.height) == (2));
  REQUIRE((seen.flags) == (5));
  REQUIRE((seen.length) == (7));
  REQUIRE((memcmp(seen.payload, "one\ntwo", 7)) == (0));
  const uint32_t invalid[][2] = {{0, 2}, {3, 0}, {16385, 2}, {3, 16385}};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
    packet.header.width = HOST_TO_NET_U32(invalid[i][0]);
    packet.header.height = HOST_TO_NET_U32(invalid[i][1]);
    REQUIRE((acip_handle_client_packet(&transport, PACKET_TYPE_ASCII_FRAME,
                                       &packet, length, &callbacks)) ==
            (ERROR_INVALID_PARAM));
    REQUIRE((seen.calls) == (1));
  }
  REQUIRE((acip_handle_client_packet(&transport, PACKET_TYPE_ASCII_FRAME,
                                     &packet, sizeof(packet.header) - 1,
                                     &callbacks)) == (ERROR_INVALID_PARAM));
  callbacks.on_ascii_frame = NULL;
  REQUIRE((acip_handle_client_packet(&transport, PACKET_TYPE_ASCII_FRAME, NULL,
                                     0, &callbacks)) == (ASCIICHAT_OK));
}

TEST_CASE("acip_handlers/"
          "image_headers_preserve_client_context_and_reject_bad_formats",
          "[acip_handlers] [unit]") {
  acip_transport_t transport = {0};
  observation_t seen = {0};
  int client = 17;
  acip_server_callbacks_t callbacks = {.on_image_frame = image_frame,
                                       .app_ctx = &seen};
  struct {
    image_frame_packet_t header;
    uint8_t pixels[6];
  } packet = {.header = {.width = HOST_TO_NET_U32(2),
                         .height = HOST_TO_NET_U32(1),
                         .pixel_format = HOST_TO_NET_U32(3)},
              .pixels = {255, 0, 0, 0, 255, 0}};
  const size_t length = sizeof(packet.header) + sizeof(packet.pixels);
  REQUIRE((acip_handle_server_packet(&transport, PACKET_TYPE_IMAGE_FRAME,
                                     &packet, length, &client, &callbacks)) ==
          (ASCIICHAT_OK));
  REQUIRE((seen.calls) == (1));
  REQUIRE((seen.width) == (2));
  REQUIRE((seen.height) == (1));
  REQUIRE((seen.client) == (&client));
  REQUIRE((seen.length) == (6));
  REQUIRE((memcmp(seen.payload, packet.pixels, 6)) == (0));
  const uint32_t invalid[][3] = {{0, 1, 3},    {2, 0, 3}, {8193, 1, 3},
                                 {2, 8193, 3}, {2, 1, 0}, {2, 1, 5}};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
    packet.header.width = HOST_TO_NET_U32(invalid[i][0]);
    packet.header.height = HOST_TO_NET_U32(invalid[i][1]);
    packet.header.pixel_format = HOST_TO_NET_U32(invalid[i][2]);
    REQUIRE((acip_handle_server_packet(&transport, PACKET_TYPE_IMAGE_FRAME,
                                       &packet, length, &client, &callbacks)) ==
            (ERROR_INVALID_PARAM));
    REQUIRE((seen.calls) == (1));
  }
  REQUIRE((acip_handle_server_packet(&transport, PACKET_TYPE_IMAGE_FRAME,
                                     &packet, sizeof(packet.header) - 1,
                                     &client, &callbacks)) ==
          (ERROR_INVALID_PARAM));
}

TEST_CASE(
    "acip_handlers/h264_and_h265_validate_access_unit_headers_before_dispatch",
    "[acip_handlers] [unit]") {
  acip_transport_t transport = {0};
  observation_t seen = {0};
  int client = 22;
  acip_server_callbacks_t callbacks = {.on_image_frame_h264 = encoded_frame,
                                       .on_image_frame_h265 = encoded_frame,
                                       .app_ctx = &seen};
  const packet_type_t types[] = {PACKET_TYPE_IMAGE_FRAME_H264,
                                 PACKET_TYPE_IMAGE_FRAME_H265};
  for (size_t i = 0; i < 2; ++i) {
    uint8_t packet[] = {3, 0, 2, 0, 1, 0xaa, 0xbb};
    seen.calls = 0;
    REQUIRE((acip_handle_server_packet(&transport, types[i], packet,
                                       sizeof(packet), &client, &callbacks)) ==
            (ASCIICHAT_OK));
    REQUIRE((seen.calls) == (1));
    REQUIRE((seen.width) == (2));
    REQUIRE((seen.height) == (1));
    REQUIRE((seen.flags) == (3));
    REQUIRE((seen.length) == (2));
    REQUIRE((seen.payload) == (packet + 5));
    REQUIRE((seen.client) == (&client));
    for (size_t size = 0; size <= 5; ++size)
      REQUIRE((acip_handle_server_packet(&transport, types[i], packet, size,
                                         &client, &callbacks)) ==
              (ERROR_INVALID_PARAM));
    packet[0] = VIDEO_UPLOAD_GENERATION_FLAG;
    REQUIRE(acip_handle_server_packet(&transport, types[i], packet,
                                      sizeof(packet), &client,
                                      &callbacks) == ERROR_NETWORK_PROTOCOL);
    CHECK(seen.calls == 1);
    const uint8_t invalid[][5] = {{8, 0, 2, 0, 1},
                                  {0, 0, 0, 0, 1},
                                  {0, 0, 2, 0, 0},
                                  {0, 0x20, 1, 0, 1},
                                  {0, 0, 1, 0x20, 1}};
    for (size_t j = 0; j < sizeof(invalid) / sizeof(invalid[0]); ++j) {
      memcpy(packet, invalid[j], 5);
      REQUIRE((acip_handle_server_packet(&transport, types[i], packet,
                                         sizeof(packet), &client,
                                         &callbacks)) == (ERROR_INVALID_PARAM));
      REQUIRE((seen.calls) == (1));
    }
  }
}

TEST_CASE(
    "acip_handlers/crypto_dispatch_keeps_packet_type_bytes_and_both_contexts",
    "[acip_handlers] [unit]") {
  acip_transport_t transport = {0};
  observation_t seen = {0};
  int client = 31;
  const uint8_t bytes[] = {0, 0xff, 0x80, 0x11};
  acip_client_callbacks_t client_callbacks = {
      .on_crypto_parameters = client_crypto,
      .on_crypto_key_exchange_init = client_crypto,
      .on_crypto_auth_challenge = client_crypto,
      .on_crypto_server_auth_resp = client_crypto,
      .on_crypto_auth_failed = client_crypto,
      .on_crypto_handshake_complete = client_crypto,
      .app_ctx = &seen};
  const packet_type_t client_types[] = {
      PACKET_TYPE_CRYPTO_PARAMETERS,     PACKET_TYPE_CRYPTO_KEY_EXCHANGE_INIT,
      PACKET_TYPE_CRYPTO_AUTH_CHALLENGE, PACKET_TYPE_CRYPTO_SERVER_AUTH_RESP,
      PACKET_TYPE_CRYPTO_AUTH_FAILED,    PACKET_TYPE_CRYPTO_HANDSHAKE_COMPLETE};
  for (size_t i = 0; i < sizeof(client_types) / sizeof(client_types[0]); ++i) {
    seen.calls = 0;
    REQUIRE((acip_handle_client_packet(&transport, client_types[i], bytes,
                                       sizeof(bytes), &client_callbacks)) ==
            (ASCIICHAT_OK));
    REQUIRE((seen.calls) == (1));
    REQUIRE((seen.type) == (client_types[i]));
    REQUIRE((seen.payload) == (bytes));
    REQUIRE((seen.length) == (sizeof(bytes)));
  }
  acip_server_callbacks_t server_callbacks = {
      .on_crypto_key_exchange_resp = server_crypto,
      .on_crypto_auth_response = server_crypto,
      .on_crypto_no_encryption = server_crypto,
      .app_ctx = &seen};
  const packet_type_t server_types[] = {PACKET_TYPE_CRYPTO_KEY_EXCHANGE_RESP,
                                        PACKET_TYPE_CRYPTO_AUTH_RESPONSE,
                                        PACKET_TYPE_CRYPTO_NO_ENCRYPTION};
  for (size_t i = 0; i < sizeof(server_types) / sizeof(server_types[0]); ++i) {
    seen.calls = 0;
    REQUIRE((acip_handle_server_packet(&transport, server_types[i], bytes,
                                       sizeof(bytes), &client,
                                       &server_callbacks)) == (ASCIICHAT_OK));
    REQUIRE((seen.calls) == (1));
    REQUIRE((seen.type) == (server_types[i]));
    REQUIRE((seen.payload) == (bytes));
    REQUIRE((seen.length) == (sizeof(bytes)));
    REQUIRE((seen.client) == (&client));
  }
}

TEST_CASE(
    "acip_handlers/unknown_packets_and_missing_dispatch_context_are_rejected",
    "[acip_handlers] [unit]") {
  acip_transport_t transport = {0};
  acip_client_callbacks_t client = {0};
  acip_server_callbacks_t server = {0};
  REQUIRE((acip_handle_client_packet(NULL, PACKET_TYPE_PING, NULL, 0,
                                     &client)) == (ERROR_INVALID_PARAM));
  REQUIRE((acip_handle_client_packet(&transport, PACKET_TYPE_PING, NULL, 0,
                                     NULL)) == (ERROR_INVALID_PARAM));
  REQUIRE((acip_handle_server_packet(NULL, PACKET_TYPE_PING, NULL, 0, NULL,
                                     &server)) == (ERROR_INVALID_PARAM));
  REQUIRE((acip_handle_server_packet(&transport, PACKET_TYPE_PING, NULL, 0,
                                     NULL, NULL)) == (ERROR_INVALID_PARAM));
  REQUIRE((acip_handle_client_packet(&transport, (packet_type_t)0xffff, NULL, 0,
                                     &client)) == (ERROR_INVALID_PARAM));
  REQUIRE((acip_handle_server_packet(&transport, (packet_type_t)0xffff, NULL, 0,
                                     NULL, &server)) == (ERROR_INVALID_PARAM));
  REQUIRE((acip_handle_client_packet(&transport,
                                     PACKET_TYPE_ACIP_PARTICIPANT_JOINED, NULL,
                                     0, &client)) == (ASCIICHAT_OK));
  REQUIRE(
      (acip_handle_client_packet(&transport, PACKET_TYPE_ACIP_PARTICIPANT_LEFT,
                                 NULL, 0, &client)) == (ASCIICHAT_OK));
}

TEST_CASE("acip_handlers/rekey_packets_are_owned_by_the_transport",
          "[acip_handlers] [unit]") {
  acip_transport_t transport = {0};
  acip_client_callbacks_t client = {0};
  acip_server_callbacks_t server = {0};
  for (auto type :
       {PACKET_TYPE_CRYPTO_REKEY_REQUEST, PACKET_TYPE_CRYPTO_REKEY_RESPONSE,
        PACKET_TYPE_CRYPTO_REKEY_COMPLETE}) {
    REQUIRE(acip_handle_client_packet(&transport, type, NULL, 0, &client) ==
            ERROR_INVALID_PARAM);
    REQUIRE(acip_handle_server_packet(&transport, type, NULL, 0, NULL,
                                      &server) == ERROR_INVALID_PARAM);
  }
}

TEST_CASE("acip_handlers/session_create_participant_and_key_boundaries",
          "[acip_handlers] [unit]") {
  acip_session_create_t req = {.max_participants = MAX_SESSION_PARTICIPANTS,
                               .server_port = 27224,
                               .total_keys = MAX_SESSION_KEYS,
                               .key_index = MAX_SESSION_KEYS - 1};
  REQUIRE((acip_server_validate_session_create(&req)) == (ASCIICHAT_OK));
  req.max_participants = MAX_SESSION_PARTICIPANTS + 1;
  REQUIRE((acip_server_validate_session_create(&req)) == (ERROR_INVALID_PARAM));
  req.max_participants = MAX_SESSION_PARTICIPANTS;
  req.total_keys = MAX_SESSION_KEYS + 1;
  REQUIRE((acip_server_validate_session_create(&req)) == (ERROR_INVALID_PARAM));
  req.total_keys = MAX_SESSION_KEYS;
  req.key_index = MAX_SESSION_KEYS;
  REQUIRE((acip_server_validate_session_create(&req)) == (ERROR_INVALID_PARAM));
}

struct upload_record {
  packet_type_t type;
  std::vector<uint8_t> data;
};
struct upload_observation {
  std::vector<upload_record> packets;
};

static asciichat_error_t capture_upload(acip_transport_t *transport,
                                        const void *data, size_t length) {
  if (length < sizeof(packet_header_t))
    return ERROR_NETWORK_SIZE;
  packet_header_t header;
  memcpy(&header, data, sizeof(header));
  const auto *bytes = static_cast<const uint8_t *>(data);
  auto *seen = static_cast<upload_observation *>(transport->user_data);
  seen->packets.push_back(
      {static_cast<packet_type_t>(NET_TO_HOST_U16(header.type)),
       {bytes + sizeof(header), bytes + length}});
  return ASCIICHAT_OK;
}

static const acip_transport_methods_t upload_methods = {.send = capture_upload};

TEST_CASE("acip_upload/raw RGBA carries four bytes per pixel and enforces 2K",
          "[acip_upload] [unit]") {
  upload_observation records{};
  acip_transport_t transport{};
  transport.methods = &upload_methods;
  transport.user_data = &records;
  const uint8_t rgba[] = {1, 2, 3, 4, 5, 6, 7, 8};
  REQUIRE(acip_send_image_frame(&transport, rgba, 2, 1, PIXEL_FORMAT_RGBA) ==
          ASCIICHAT_OK);
  REQUIRE(records.packets.size() == 1);
  REQUIRE(records.packets[0].data.size() ==
          sizeof(image_frame_packet_t) + sizeof(rgba));
  CHECK(memcmp(records.packets[0].data.data() + sizeof(image_frame_packet_t),
               rgba, sizeof(rgba)) == 0);
  REQUIRE(acip_send_image_frame(&transport, rgba, 2049, 1, PIXEL_FORMAT_RGBA) ==
          ERROR_NETWORK_SIZE);
  REQUIRE(acip_send_image_frame(&transport, rgba, 1, 1081, PIXEL_FORMAT_RGBA) ==
          ERROR_NETWORK_SIZE);
}

TEST_CASE(
    "acip_upload/video upload targets change raw frame dimensions and bytes",
    "[acip_upload] [unit]") {
  uint8_t rgb[80 * 60 * 3];
  memset(rgb, 128, sizeof(rgb));
  upload_observation records{};
  acip_transport_t upload_transport{};
  upload_transport.methods = &upload_methods;
  upload_transport.user_data = &records;
  const acip_client_callbacks_t callbacks = {};
  auto receive = [&](uint32_t width, uint32_t height, uint32_t fit,
                     uint32_t generation) {
    video_upload_target_packet_t target = {
        HOST_TO_NET_U32(width), HOST_TO_NET_U32(height), HOST_TO_NET_U32(fit),
        HOST_TO_NET_U32(generation)};
    return acip_handle_client_packet(&upload_transport,
                                     PACKET_TYPE_VIDEO_UPLOAD_TARGET, &target,
                                     sizeof(target), &callbacks);
  };
  auto send_and_check = [&](int index, uint32_t width, uint32_t height,
                            uint32_t generation) {
    REQUIRE(acip_send_image_frame(&upload_transport, rgb, 80, 60,
                                  PIXEL_FORMAT_RGB) == ASCIICHAT_OK);
    const upload_record &record = records.packets.at(index);
    CHECK(record.type == PACKET_TYPE_IMAGE_FRAME);
    REQUIRE(record.data.size() >= sizeof(image_frame_packet_t));
    image_frame_packet_t header;
    memcpy(&header, record.data.data(), sizeof(header));
    CHECK(NET_TO_HOST_U32(header.width) == width);
    CHECK(NET_TO_HOST_U32(header.height) == height);
    CHECK(NET_TO_HOST_U32(header.timestamp) == generation);
    CHECK(record.data.size() == sizeof(header) + width * height * 3);
  };
  send_and_check(0, 80, 60, 0);
  REQUIRE(receive(32, 30, 0, 3) == ASCIICHAT_OK);
  send_and_check(1, 32, 24, 3);
  CHECK(receive(32, 0, 0, 4) == ERROR_NETWORK_PROTOCOL);
  CLEAR_ERRNO_ALL();
  REQUIRE(receive(40, 30, 1, 2) == ASCIICHAT_OK);
  send_and_check(2, 32, 24, 3);
  REQUIRE(receive(32, 30, 1, 4) == ASCIICHAT_OK);
  send_and_check(3, 40, 30, 4);
  REQUIRE(receive(400, 300, 1, 5) == ASCIICHAT_OK);
  send_and_check(4, 80, 60, 5);
  REQUIRE(receive(0, 0, 0, 6) == ASCIICHAT_OK);
  REQUIRE(acip_send_image_frame(&upload_transport, rgb, 80, 60,
                                PIXEL_FORMAT_RGB) == ASCIICHAT_OK);
  CHECK(records.packets.size() == 5);
}

TEST_CASE("acip_upload/encoded upload resize emits a keyframe at the new size",
          "[acip_upload] [unit]") {
  const auto codec = GENERATE(VIDEO_CODEC_H264, VIDEO_CODEC_H265);
  upload_observation records{};
  acip_transport_t upload_transport{};
  upload_transport.methods = &upload_methods;
  upload_transport.user_data = &records;
  const acip_client_callbacks_t callbacks = {};
  std::vector<uint8_t> rgb(640 * 480 * 3, 128);
  std::unique_ptr<h265_encoder_t, decltype(&h265_encoder_destroy)> encoder(
      video_encoder_create(codec, 640, 480), h265_encoder_destroy);
  REQUIRE(encoder != nullptr);
  buffer_workspace_t workspace = {};
  auto cleanup_workspace =
      std::unique_ptr<buffer_workspace_t, decltype(&buffer_workspace_destroy)>(
          &workspace, buffer_workspace_destroy);
  uint32_t generation = 0;
  for (uint16_t width : {320, 400, 400}) {
    ++generation;
    const uint16_t height = width * 3 / 4;
    const video_upload_target_packet_t target = {HOST_TO_NET_U32(width),
                                                 HOST_TO_NET_U32(height), 0,
                                                 HOST_TO_NET_U32(generation)};
    REQUIRE(acip_handle_client_packet(
                &upload_transport, PACKET_TYPE_VIDEO_UPLOAD_TARGET, &target,
                sizeof(target), &callbacks) == ASCIICHAT_OK);
    bool failed = true;
    uint64_t index = records.packets.size();
    REQUIRE(acip_send_image_frame_encoded(&upload_transport, encoder.get(),
                                          codec, rgb.data(), 640, 480,
                                          &workspace, &failed) == ASCIICHAT_OK);
    REQUIRE_FALSE(failed);
    REQUIRE(records.packets.size() == index + 1);
    const upload_record &record = records.packets.at(index);
    CHECK(record.type == (codec == VIDEO_CODEC_H264
                              ? PACKET_TYPE_IMAGE_FRAME_H264
                              : PACKET_TYPE_IMAGE_FRAME_H265));
    REQUIRE(record.data.size() > 5 + sizeof(uint32_t));
    CHECK((record.data[0] & VIDEO_UPLOAD_GENERATION_FLAG) != 0);
    uint32_t sent_generation;
    memcpy(&sent_generation,
           record.data.data() + record.data.size() - sizeof(sent_generation),
           sizeof(sent_generation));
    CHECK(NET_TO_HOST_U32(sent_generation) == generation);
    CHECK((record.data[0] & H265_ENCODER_FLAG_KEYFRAME) != 0);
    uint16_t sent_width, sent_height;
    memcpy(&sent_width, record.data.data() + 1, sizeof(sent_width));
    memcpy(&sent_height, record.data.data() + 3, sizeof(sent_height));
    CHECK(NET_TO_HOST_U16(sent_width) == width);
    CHECK(NET_TO_HOST_U16(sent_height) == height);
  }
}
