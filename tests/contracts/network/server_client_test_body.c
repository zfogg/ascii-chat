#include "../../catch2_c_assertions.h"
#include "server/connections.h"
#include "server/main.h"
#include "server/protocol.h"
#include "server/render.h"
#include <ascii-chat/audio/opus.h>
#include <ascii-chat/discovery/nouns.h>
#include <ascii-chat/media/codecs.h>
#include <ascii-chat/network/acip/server.h>
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/version.h>
#include <ascii-chat/video/h265/encoder.h>
#include <ascii-chat/video/rgba/video_frame.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

atomic_t g_should_exit;
rate_limiter_t *g_rate_limiter;
mixer_t *volatile g_audio_mixer;
h265_server_context_t *volatile g_h265_server;
bool g_server_encryption_enabled;

void process_decrypted_packet(client_info_t *, packet_type_t, void *, size_t);

static server_context_t server;
static unsigned starts, stops, sends;
static asciichat_error_t send_result;
static packet_type_t last_type;
static uint8_t last_payload[4096];
static size_t last_length;
static acip_transport_type_t transport_type;

// Worker scheduling is outside these registry and packet contracts. State,
// media buffers, codec work, crypto, packet parsing and serialization are real.
int create_client_render_threads(server_context_t *context,
                                 client_info_t *client) {
  REQUIRE((context) == (&server));
  REQUIRE(atomic_load_bool(&client->active));
  ++starts;
  return 0;
}
asciichat_error_t stop_client_render_threads(client_info_t *client) {
  REQUIRE(!(atomic_load_bool(&client->active)));
  ++stops;
  return ASCIICHAT_OK;
}
static asciichat_error_t capture_send(acip_transport_t *transport,
                                      const void *data, size_t length) {
  (void)transport;
  REQUIRE((length) >= (sizeof(packet_header_t)));
  packet_header_t header;
  memcpy(&header, data, sizeof(header));
  last_type = NET_TO_HOST_U16(header.type);
  last_length = length - sizeof(header);
  REQUIRE((last_length) <= (sizeof(last_payload)));
  memcpy(last_payload, (const uint8_t *)data + sizeof(header), last_length);
  ++sends;
  return send_result;
}
static acip_transport_type_t get_type(acip_transport_t *transport) {
  (void)transport;
  return transport_type;
}
static const acip_transport_methods_t methods = {.send = capture_send,
                                                 .get_type = get_type};
static acip_transport_t transport = {.methods = &methods};

static const char *const *test_client_ids;
static size_t test_client_id_count, test_client_id_index;
static int contract_generate_client_id(char *buffer, size_t size) {
  if (!test_client_ids)
    return generate_client_id(buffer, size);
  const char *id = test_client_ids[test_client_id_index < test_client_id_count
                                       ? test_client_id_index++
                                       : test_client_id_count - 1];
  int written = snprintf(buffer, size, "%s", id);
  return written < 0 || (size_t)written >= size ? -1 : 0;
}

static unsigned allocation_failure;
static video_frame_buffer_t *contract_video_buffer(const char *name) {
  return allocation_failure == 1 ? NULL : video_frame_buffer_create(name);
}
static audio_ring_buffer_t *contract_audio_buffer(unsigned channels,
                                                  bool capture) {
  return allocation_failure == 2
             ? NULL
             : audio_ring_buffer_create_format(channels, capture);
}
static asciichat_error_t contract_client_mutex(mutex_t *mutex,
                                               const char *name) {
  if ((allocation_failure == 3 && strcmp(name, "client_state") == 0) ||
      (allocation_failure == 4 && strcmp(name, "client_send") == 0))
    return ERROR_THREAD;
  return mutex_init(mutex, name);
}
#define generate_client_id contract_generate_client_id
#define video_frame_buffer_create contract_video_buffer
#define audio_ring_buffer_create_format contract_audio_buffer
#define mutex_init contract_client_mutex
#include "../../../src/server/client.c"
#undef generate_client_id
#undef video_frame_buffer_create
#undef audio_ring_buffer_create_format
#undef mutex_init

void network_server_client_test_setup(void) {
  log_init(NULL, LOG_DEV, false, false);
  log_set_terminal_output(false);
  REQUIRE((options_state_init()) == (ASCIICHAT_OK));
  REQUIRE((options_set_int("max_clients", 3)) == (ASCIICHAT_OK));
  REQUIRE((rwlock_init(&g_client_manager_rwlock, "client-registry-contract")) ==
          (ASCIICHAT_OK));
  g_client_manager_rwlock_initialized = true;
  test_client_ids = NULL;
  test_client_id_count = test_client_id_index = 0;
  transport_type = ACIP_TRANSPORT_WEBRTC;
  send_result = ASCIICHAT_OK;
}
void network_server_client_test_teardown(void) {
  for (int i = 0; i < MAX_CLIENTS; ++i) {
    if (!g_client_manager.clients[i].client_id[0])
      continue;
    char id[MAX_CLIENT_ID_LEN];
    SAFE_STRNCPY(id, g_client_manager.clients[i].client_id, sizeof(id));
    atomic_store_bool(&g_client_manager.clients[i].shutting_down, false);
    REQUIRE((remove_client(&server, id)) == (0));
  }
  REQUIRE((g_client_manager.client_count) == (0));
  REQUIRE((g_client_manager.clients_by_id) == NULL);
  rwlock_destroy(&g_client_manager_rwlock);
  g_client_manager_rwlock_initialized = false;
  options_state_destroy();
  CLEAR_ERRNO_ALL();
  log_destroy();
}
static client_info_t *admit(void) {
  client_info_t *client =
      add_transport_client(&server, &transport, "127.0.0.1");
  REQUIRE((client) != NULL);
  return client;
}
static void dispatch(client_info_t *client, packet_type_t type,
                     const void *data, size_t length) {
  REQUIRE((server_dispatch_packet(client, type, data, length)) ==
          (ASCIICHAT_OK));
}
void server_client_test_admission_limit_lookup_and_removal_reuse_the_slot_without_reusing_identity(
    void) {
  client_info_t *first = admit();
  char id[MAX_CLIENT_ID_LEN];
  SAFE_STRNCPY(id, first->client_id, sizeof(id));
  REQUIRE((find_client_by_id(id)) == (first));
  REQUIRE((first->transport_encrypted && first->security_ready));
  REQUIRE(!(first->has_terminal_caps));
  REQUIRE((first->incoming_video_buffer) != NULL);
  REQUIRE((first->incoming_audio_buffer) != NULL);
  admit();
  admit();
  REQUIRE((g_client_manager.client_count) == (3));
  REQUIRE((add_transport_client(&server, &transport, "127.0.0.1")) == NULL);
  REQUIRE((g_client_manager.client_count) == (3));
  REQUIRE((remove_client(&server, id)) == (0));
  REQUIRE((find_client_by_id(id)) == NULL);
  REQUIRE((stops) == (1));
  client_info_t *replacement = admit();
  REQUIRE((replacement) == (first));
  REQUIRE(strcmp((replacement->client_id), (id)) != 0);
  REQUIRE((g_client_manager.client_count) == (3));
  REQUIRE((find_client_by_id(NULL)) == NULL);
  REQUIRE((find_client_by_id("")) == NULL);
}
void server_client_test_id_collisions_are_retried_before_registry_insertion(
    void) {
  static const char *const ids[] = {"cruiser", "cruiser", "arc"};
  test_client_ids = ids;
  test_client_id_count = 3;
  client_info_t *first = admit();
  client_info_t *second = admit();
  REQUIRE(strcmp(first->client_id, "cruiser") == 0);
  REQUIRE(strcmp(second->client_id, "arc") == 0);
  REQUIRE(find_client_by_id("cruiser") == first);
  REQUIRE(find_client_by_id("arc") == second);
  static const char *const repeated[] = {"arc"};
  test_client_ids = repeated;
  test_client_id_count = 1;
  test_client_id_index = 0;
  REQUIRE(add_transport_client(&server, &transport, "127.0.0.1") == NULL);
  REQUIRE(g_client_manager.client_count == 2);
  REQUIRE(find_client_by_id("arc") == second);
  REQUIRE(remove_client(&server, "cruiser") == 0);
  REQUIRE(find_client_by_id("arc") == second);
}
void server_client_test_worker_readiness_sends_state_before_start_and_counts_active_publishers(
    void) {
  client_info_t *client = admit();
  char id[MAX_CLIENT_ID_LEN];
  SAFE_STRNCPY(id, client->client_id, sizeof(id));
  REQUIRE((start_transport_client_threads(&server, id)) == (0));
  REQUIRE((starts) == (1));
  REQUIRE(atomic_load_bool(&client->event_ready));
  REQUIRE((last_type) == (PACKET_TYPE_SERVER_STATE));
  server_state_packet_t state;
  memcpy(&state, last_payload, sizeof(state));
  REQUIRE((NET_TO_HOST_U32(state.connected_client_count)) == (1));
  uint32_t stream = HOST_TO_NET_U32(STREAM_TYPE_VIDEO);
  dispatch(client, PACKET_TYPE_STREAM_START, &stream, sizeof(stream));
  REQUIRE(atomic_load_bool(&client->is_sending_video));
  REQUIRE((server_send_state(&transport)) == (ASCIICHAT_OK));
  memcpy(&state, last_payload, sizeof(state));
  REQUIRE((NET_TO_HOST_U32(state.active_client_count)) == (1));
  dispatch(client, PACKET_TYPE_STREAM_STOP, &stream, sizeof(stream));
  REQUIRE(!(atomic_load_bool(&client->is_sending_video)));
  REQUIRE((start_transport_client_threads(&server, "missing")) == (-1));
  REQUIRE((start_transport_client_threads(NULL, id)) == (-1));
}
void server_client_test_raw_callback_owns_pixels_and_tracks_latest_frame_and_sequence(
    void) {
  client_info_t *client = admit();
  struct {
    image_frame_packet_t header;
    uint8_t pixels[12];
  } packet = {.header = {.width = HOST_TO_NET_U32(2),
                         .height = HOST_TO_NET_U32(2),
                         .pixel_format = HOST_TO_NET_U32(PIXEL_FORMAT_RGB)},
              .pixels = {255, 0, 0, 0, 255, 0, 0, 0, 255, 80, 80, 80}};
  uint8_t expected[12];
  memcpy(expected, packet.pixels, sizeof(expected));
  dispatch(client, PACKET_TYPE_IMAGE_FRAME, &packet, sizeof(packet));
  const video_frame_t *frame =
      video_frame_get_latest(client->incoming_video_buffer);
  REQUIRE((frame) != NULL);
  REQUIRE((frame->width) == (2));
  REQUIRE((frame->height) == (2));
  REQUIRE((frame->sequence_number) == (1));
  REQUIRE(memcmp(((uint8_t *)frame->data + 8), (expected),
                 (sizeof(expected))) == 0);
  memset(packet.pixels, 0, sizeof(packet.pixels));
  REQUIRE(memcmp(((uint8_t *)frame->data + 8), (expected),
                 (sizeof(expected))) == 0);
  dispatch(client, PACKET_TYPE_IMAGE_FRAME, &packet, sizeof(packet));
  frame = video_frame_get_latest(client->incoming_video_buffer);
  REQUIRE((frame->sequence_number) == (2));
  REQUIRE((client->frames_received) == (2));
}
void server_client_test_audio_callbacks_ignore_unannounced_samples_then_deliver_to_capture_ring(
    void) {
  client_info_t *client = admit();
  float samples[8] = {0.125f, -0.25f, 0.5f, -0.75f};
  struct {
    audio_batch_packet_t header;
    uint32_t samples[8];
  } packet = {0};
  packet.header.sample_rate = HOST_TO_NET_U32(AUDIO_SAMPLE_RATE);
  packet.header.channels = HOST_TO_NET_U32(1);
  packet.header.total_samples = HOST_TO_NET_U32(8);
  packet.header.batch_count = HOST_TO_NET_U32(1);
  for (size_t i = 0; i < 8; ++i)
    packet.samples[i] =
        HOST_TO_NET_U32((uint32_t)(int32_t)((double)samples[i] * 2147483647.0));
  dispatch(client, PACKET_TYPE_AUDIO_BATCH, &packet, sizeof(packet));
  REQUIRE((audio_ring_buffer_available_read(client->incoming_audio_buffer)) ==
          (0));
  uint32_t stream = HOST_TO_NET_U32(STREAM_TYPE_AUDIO);
  dispatch(client, PACKET_TYPE_STREAM_START, &stream, sizeof(stream));
  dispatch(client, PACKET_TYPE_AUDIO_BATCH, &packet, sizeof(packet));
  float actual[8 * AUDIO_CHANNELS];
  REQUIRE((audio_ring_buffer_read(client->incoming_audio_buffer, actual,
                                  ARRAY_SIZE(actual))) == (ARRAY_SIZE(actual)));
  for (size_t i = 0; i < ARRAY_SIZE(actual); ++i)
    REQUIRE(asciichat_test_approx(actual[i], samples[i / AUDIO_CHANNELS]));
}
void server_client_test_ping_is_serialized_and_shutdown_suppresses_the_reply(
    void) {
  client_info_t *client = admit();
  sends = 0;
  dispatch(client, PACKET_TYPE_PING, NULL, 0);
  REQUIRE((sends) == (1));
  REQUIRE((last_type) == (PACKET_TYPE_PONG));
  REQUIRE((last_length) == (0));
  send_result = ERROR_NETWORK;
  dispatch(client, PACKET_TYPE_PING, NULL, 0);
  REQUIRE((sends) == (2));
  atomic_store_bool(&client->shutting_down, true);
  dispatch(client, PACKET_TYPE_PING, NULL, 0);
  REQUIRE((sends) == (2));
  atomic_store_bool(&client->shutting_down, false);
}

void server_client_test_encoded_uploads_reuse_the_decoder_and_switch_between_hevc_and_h264(
    void) {
  client_info_t *client = admit();
  client->codec_capabilities_video =
      VIDEO_CODEC_CAP_H265 | VIDEO_CODEC_CAP_H264;
  uint8_t rgb[64 * 32 * 3];
  memset(rgb, 128, sizeof(rgb));
  const video_codec_t codecs[] = {VIDEO_CODEC_H265, VIDEO_CODEC_H264,
                                  VIDEO_CODEC_H265};
  unsigned received = 0;
  for (size_t c = 0; c < sizeof(codecs) / sizeof(codecs[0]); ++c) {
    h265_encoder_t *encoder = video_encoder_create(codecs[c], 64, 32);
    REQUIRE((encoder) != NULL);
    for (unsigned i = 0; i < 2; ++i) {
      uint8_t encoded[65536];
      size_t length = sizeof(encoded);
      REQUIRE((h265_encode(encoder, 64, 32, rgb, encoded, &length)) ==
              (ASCIICHAT_OK));
      REQUIRE((length) > (5));
      dispatch(client,
               codecs[c] == VIDEO_CODEC_H265 ? PACKET_TYPE_IMAGE_FRAME_H265
                                             : PACKET_TYPE_IMAGE_FRAME_H264,
               encoded, length);
      const video_frame_t *frame =
          video_frame_get_latest(client->incoming_video_buffer);
      REQUIRE((frame) != NULL);
      REQUIRE((frame->width) == (64));
      REQUIRE((frame->height) == (32));
      REQUIRE((frame->size) == (sizeof(rgb) + 8));
      REQUIRE((frame->sequence_number) == (++received));
      const uint8_t *decoded = (const uint8_t *)frame->data + 8;
      for (size_t p = 0; p < sizeof(rgb); ++p)
        REQUIRE((decoded[p] >= 123 && decoded[p] <= 133));
      REQUIRE(!(atomic_load_bool(&client->protocol_disconnect_requested)));
    }
    h265_encoder_destroy(encoder);
  }
  REQUIRE((client->video_decoder) != NULL);
  cleanup_client_media_buffers(client);
  REQUIRE((client->video_decoder) == NULL);
  cleanup_client_media_buffers(client);
}

void server_client_test_unadvertised_encoded_upload_disconnects_without_creating_a_decoder(
    void) {
  client_info_t *client = admit();
  client->codec_capabilities_video = VIDEO_CODEC_CAP_RGBA;
  uint8_t rgb[64 * 32 * 3] = {0}, packet[65536];
  h265_encoder_t *encoder = h265_encoder_create(64, 32);
  REQUIRE((encoder) != NULL);
  size_t length = sizeof(packet);
  REQUIRE((h265_encode(encoder, 64, 32, rgb, packet, &length)) ==
          (ASCIICHAT_OK));
  dispatch(client, PACKET_TYPE_IMAGE_FRAME_H265, packet, length);
  REQUIRE(atomic_load_bool(&client->protocol_disconnect_requested));
  REQUIRE(!(atomic_load_bool(&client->active)));
  REQUIRE((client->video_decoder) == NULL);
  REQUIRE((video_frame_get_latest(client->incoming_video_buffer)) == NULL);
  h265_encoder_destroy(encoder);
}

static void resume_client(client_info_t *client) {
  atomic_store_bool(&client->active, true);
  atomic_store_bool(&client->protocol_disconnect_requested, false);
  atomic_store_bool(&client->shutting_down, false);
  atomic_store_bool(&client->is_sending_audio, true);
  atomic_store_bool(&client->is_sending_video, false);
  CLEAR_ERRNO_ALL();
}
static void expect_rejected(client_info_t *client) {
  REQUIRE(atomic_load_bool(&client->protocol_disconnect_requested));
  REQUIRE(!(atomic_load_bool(&client->active)));
}
void server_client_test_compatibility_ping_serializes_failures_and_shutdown_without_dropping_transport(
    void) {
  client_info_t *client = admit();
  handle_ping_packet(client, NULL, 0);
  REQUIRE((last_type) == (PACKET_TYPE_PONG));
  unsigned before = sends;
  send_result = ERROR_NETWORK;
  handle_ping_packet(client, NULL, 0);
  REQUIRE((GET_ERRNO()) == (ERROR_NETWORK));
  CLEAR_ERRNO_ALL();
  atomic_store_bool(&client->shutting_down, true);
  handle_ping_packet(client, NULL, 0);
  REQUIRE((sends) == (before + 1));
  atomic_store_bool(&client->shutting_down, false);
  client->transport = NULL;
  handle_ping_packet(client, NULL, 0);
  REQUIRE((sends) == (before + 1));
  client->transport = &transport;
  handle_pong_packet(client, NULL, 0);
}
void server_client_test_remote_logs_validate_direction_and_preserve_client_media(
    void) {
  client_info_t *client = admit();
  struct {
    remote_log_packet_t header;
    char text[5];
  } packet = {.header = {.log_level = LOG_INFO,
                         .direction = REMOTE_LOG_DIRECTION_CLIENT_TO_SERVER,
                         .message_length = HOST_TO_NET_U32(5)},
              .text = {'h', 'e', 'l', 'l', 'o'}};
  handle_remote_log_packet_from_client(client, &packet, sizeof(packet));
  REQUIRE(atomic_load_bool(&client->active));
  SAFE_STRNCPY(client->display_name, "remote-test",
               sizeof(client->display_name));
  packet.header.flags = HOST_TO_NET_U16(REMOTE_LOG_FLAG_TRUNCATED);
  handle_remote_log_packet_from_client(client, &packet, sizeof(packet));
  REQUIRE(atomic_load_bool(&client->active));
  packet.header.direction = REMOTE_LOG_DIRECTION_SERVER_TO_CLIENT;
  handle_remote_log_packet_from_client(client, &packet, sizeof(packet));
  expect_rejected(client);
  resume_client(client);
  handle_remote_log_packet_from_client(client, &packet, 1);
  expect_rejected(client);
  handle_remote_log_packet_from_client(NULL, NULL, 0);
}
void server_client_test_legacy_raw_frames_validate_dimensions_length_and_own_successful_pixels(
    void) {
  client_info_t *client = admit();
  client->codec_capabilities_video = VIDEO_CODEC_CAP_RGBA;
  struct {
    uint32_t width, height;
    uint8_t pixels[12];
  } packet = {.width = HOST_TO_NET_U32(2),
              .height = HOST_TO_NET_U32(2),
              .pixels = {10, 20, 30}};
  const uint32_t bad[][2] = {{0, 2}, {2, 0}, {UINT32_MAX, 2}, {2, UINT32_MAX}};
  for (unsigned i = 0; i < ARRAY_SIZE(bad); ++i) {
    resume_client(client);
    packet.width = HOST_TO_NET_U32(bad[i][0]);
    packet.height = HOST_TO_NET_U32(bad[i][1]);
    handle_image_frame_packet(client, &packet, sizeof(packet));
    expect_rejected(client);
    REQUIRE((video_frame_get_latest(client->incoming_video_buffer)) == NULL);
  }
  packet.width = packet.height = HOST_TO_NET_U32(2);
  resume_client(client);
  handle_image_frame_packet(client, &packet, sizeof(packet) - 1);
  expect_rejected(client);
  resume_client(client);
  handle_image_frame_packet(client, NULL, 0);
  expect_rejected(client);
  resume_client(client);
  handle_image_frame_packet(client, &packet, sizeof(packet));
  REQUIRE(atomic_load_bool(&client->active));
  const video_frame_t *frame =
      video_frame_get_latest(client->incoming_video_buffer);
  REQUIRE((frame) != NULL);
  REQUIRE((frame->width) == (2));
  REQUIRE((frame->height) == (2));
  REQUIRE(memcmp(((uint8_t *)frame->data + 8), (packet.pixels),
                 (sizeof(packet.pixels))) == 0);
  client->frames_received_logged = 24999;
  handle_image_frame_packet(client, &packet, sizeof(packet));
  REQUIRE((client->frames_received_logged) == (25000));
  client->codec_capabilities_video = 0;
  handle_image_frame_packet(client, &packet, sizeof(packet));
  expect_rejected(client);
}
void server_client_test_legacy_pcm_validates_stream_alignment_limits_and_recovers_with_a_valid_batch(
    void) {
  client_info_t *client = admit();
  float samples[AUDIO_SAMPLES_PER_PACKET + 1] = {0.25f, -0.5f};
  const size_t bad_sizes[] = {1, 0, sizeof(samples)};
  for (unsigned i = 0; i < ARRAY_SIZE(bad_sizes); ++i) {
    resume_client(client);
    handle_audio_packet(client, samples, bad_sizes[i]);
    expect_rejected(client);
    REQUIRE((audio_ring_buffer_available_read(client->incoming_audio_buffer)) ==
            (0));
  }
  resume_client(client);
  handle_audio_packet(client, NULL, sizeof(float));
  expect_rejected(client);
  resume_client(client);
  atomic_store_bool(&client->is_sending_audio, false);
  handle_audio_packet(client, samples, sizeof(float) * 2);
  expect_rejected(client);
  resume_client(client);
  handle_audio_packet(client, samples, sizeof(float) * 2);
  float actual[2 * AUDIO_CHANNELS];
  REQUIRE((audio_ring_buffer_read(client->incoming_audio_buffer, actual,
                                  ARRAY_SIZE(actual))) == (ARRAY_SIZE(actual)));
  for (size_t i = 0; i < ARRAY_SIZE(actual); ++i)
    REQUIRE(asciichat_test_approx(actual[i], samples[i / AUDIO_CHANNELS]));
}
void server_client_test_legacy_pcm_batch_rejects_bad_headers_and_counts_without_publishing_samples(
    void) {
  client_info_t *client = admit();
  struct {
    audio_batch_packet_t header;
    uint32_t samples[4];
  } p = {0};
  const uint32_t counts[][2] = {{0, 4}, {1, 0}, {1, 4}, {1, UINT32_MAX}};
  for (unsigned i = 0; i < ARRAY_SIZE(counts); ++i) {
    resume_client(client);
    p.header =
        (audio_batch_packet_t){.batch_count = HOST_TO_NET_U32(counts[i][0]),
                               .total_samples = HOST_TO_NET_U32(counts[i][1]),
                               .sample_rate = HOST_TO_NET_U32(48000),
                               .channels = HOST_TO_NET_U32(1)};
    handle_audio_batch_packet(client, &p, sizeof(p) - 1);
    expect_rejected(client);
    REQUIRE((audio_ring_buffer_available_read(client->incoming_audio_buffer)) ==
            (0));
  }
  resume_client(client);
  handle_audio_batch_packet(client, NULL, 0);
  expect_rejected(client);
  resume_client(client);
  p.header.total_samples = HOST_TO_NET_U32(4);
  p.header.batch_count = HOST_TO_NET_U32(1);
  p.samples[0] = HOST_TO_NET_U32(1073741823);
  handle_audio_batch_packet(client, &p, sizeof(p));
  float actual[4 * AUDIO_CHANNELS];
  REQUIRE((audio_ring_buffer_read(client->incoming_audio_buffer, actual,
                                  ARRAY_SIZE(actual))) == (ARRAY_SIZE(actual)));
  REQUIRE(asciichat_test_approx(actual[0], 0.5));
}
void server_client_test_single_opus_compatibility_rejects_bad_metadata_and_decodes_real_audio(
    void) {
  client_info_t *client = admit();
  uint8_t packet[4096] = {0};
  client->opus_decoder = opus_codec_create_decoder(AUDIO_SAMPLE_RATE);
  REQUIRE((client->opus_decoder) != NULL);
  const uint32_t metadata[][2] = {{0, 20},      {192001, 20},  {48000, 0},
                                  {48000, 121}, {192000, 120}, {1, 1}};
  for (unsigned i = 0; i < ARRAY_SIZE(metadata); ++i) {
    resume_client(client);
    uint32_t rate = HOST_TO_NET_U32(metadata[i][0]),
             duration = HOST_TO_NET_U32(metadata[i][1]);
    memcpy(packet, &rate, 4);
    memcpy(packet + 4, &duration, 4);
    handle_audio_opus_packet(client, packet, 17);
    expect_rejected(client);
  }
  resume_client(client);
  handle_audio_opus_packet(client, NULL, 0);
  expect_rejected(client);
  resume_client(client);
  handle_audio_opus_packet(client, packet, 16);
  expect_rejected(client);
  resume_client(client);
  atomic_store_bool(&client->is_sending_audio, false);
  handle_audio_opus_packet(client, packet, 17);
  expect_rejected(client);
  resume_client(client);
  float samples[OPUS_FRAME_SAMPLES * AUDIO_CHANNELS];
  for (unsigned i = 0; i < ARRAY_SIZE(samples); ++i)
    samples[i] = (i % 32 < 16 ? 0.25f : -0.25f);
  opus_codec_t *encoder =
      opus_codec_create_encoder(OPUS_APPLICATION_VOIP, 48000, 24000);
  REQUIRE((encoder) != NULL);
  int size = opus_codec_encode(encoder, samples, ARRAY_SIZE(samples),
                               packet + 16, sizeof(packet) - 16);
  REQUIRE((size) > (0));
  uint32_t rate = HOST_TO_NET_U32(48000), duration = HOST_TO_NET_U32(20);
  memcpy(packet, &rate, 4);
  memcpy(packet + 4, &duration, 4);
  handle_audio_opus_packet(client, packet, 16 + size);
  REQUIRE(atomic_load_bool(&client->active));
  REQUIRE((audio_ring_buffer_available_read(client->incoming_audio_buffer)) ==
          (OPUS_FRAME_SAMPLES * AUDIO_CHANNELS));
  opus_codec_destroy(encoder);
}

void server_client_test_decrypted_dispatch_routes_controls_and_rejects_unknown_packets(
    void) {
  client_info_t *client = admit();
  client_info_packet_t join = {
      .capabilities = HOST_TO_NET_U32(CLIENT_CAP_AUDIO | CLIENT_CAP_VIDEO)};
  SAFE_STRNCPY(join.display_name, "Decrypted", sizeof(join.display_name));
  process_decrypted_packet(client, PACKET_TYPE_CLIENT_JOIN, &join,
                           sizeof(join));
  REQUIRE(strcmp((client->display_name), ("Decrypted")) == 0);
  terminal_capabilities_packet_t caps = {.width = HOST_TO_NET_U16(80),
                                         .height = HOST_TO_NET_U16(24),
                                         .color_level =
                                             HOST_TO_NET_U32(TERM_COLOR_NONE)};
  process_decrypted_packet(client, PACKET_TYPE_CLIENT_CAPABILITIES, &caps,
                           sizeof(caps));
  REQUIRE(client->has_terminal_caps);
  uint32_t video = HOST_TO_NET_U32(STREAM_TYPE_VIDEO);
  process_decrypted_packet(client, PACKET_TYPE_STREAM_START, &video,
                           sizeof(video));
  REQUIRE(atomic_load_bool(&client->is_sending_video));
  process_decrypted_packet(client, PACKET_TYPE_STREAM_STOP, &video,
                           sizeof(video));
  REQUIRE(!(atomic_load_bool(&client->is_sending_video)));
  process_decrypted_packet(client, PACKET_TYPE_PING, NULL, 0);
  REQUIRE((last_type) == (PACKET_TYPE_PONG));
  process_decrypted_packet(client, PACKET_TYPE_PONG, NULL, 0);
  REQUIRE(atomic_load_bool(&client->active));
  process_decrypted_packet(client, (packet_type_t)65000, NULL, 0);
  expect_rejected(client);
}
void server_client_test_decrypted_dispatch_enforces_real_rate_limits_and_reports_backend_failure(
    void) {
  client_info_t *client = admit();
  g_rate_limiter = rate_limiter_create_memory();
  REQUIRE((g_rate_limiter) != NULL);
  process_decrypted_packet(client, PACKET_TYPE_PING, NULL, 0);
  REQUIRE((last_type) == (PACKET_TYPE_PONG));
  REQUIRE(atomic_load_bool(&client->active));
  for (uint32_t i = 0;
       i < DEFAULT_RATE_LIMITS[RATE_EVENT_CLIENT_JOIN].max_events; ++i)
    REQUIRE((rate_limiter_record(g_rate_limiter, client->client_ip,
                                 RATE_EVENT_CLIENT_JOIN)) == (ASCIICHAT_OK));
  client_info_packet_t join = {.capabilities =
                                   HOST_TO_NET_U32(CLIENT_CAP_AUDIO)};
  SAFE_STRNCPY(join.display_name, "limited", sizeof(join.display_name));
  process_decrypted_packet(client, PACKET_TYPE_CLIENT_JOIN, &join,
                           sizeof(join));
  REQUIRE(!(atomic_load_bool(&client->active)));
  REQUIRE((last_type) == (PACKET_TYPE_ERROR_MESSAGE));
  rate_limiter_destroy(g_rate_limiter);
  g_rate_limiter = rate_limiter_create_sqlite(NULL);
  REQUIRE((g_rate_limiter) != NULL);
  atomic_store_bool(&client->active, true);
  send_result = ERROR_NETWORK;
  process_decrypted_packet(client, PACKET_TYPE_PING, NULL, 0);
  REQUIRE(!(atomic_load_bool(&client->active)));
  REQUIRE((last_type) == (PACKET_TYPE_ERROR_MESSAGE));
  rate_limiter_destroy(g_rate_limiter);
  g_rate_limiter = NULL;
}
void server_client_test_callback_dispatch_delivers_join_capabilities_keepalive_and_leave(
    void) {
  client_info_t *client = admit();
  client_info_packet_t join = {
      .capabilities = HOST_TO_NET_U32(CLIENT_CAP_AUDIO | CLIENT_CAP_VIDEO)};
  SAFE_STRNCPY(join.display_name, "Callback", sizeof(join.display_name));
  dispatch(client, PACKET_TYPE_CLIENT_JOIN, &join, sizeof(join));
  REQUIRE(strcmp((client->display_name), ("Callback")) == 0);
  terminal_capabilities_packet_t caps = {.width = HOST_TO_NET_U16(100),
                                         .height = HOST_TO_NET_U16(30),
                                         .color_level =
                                             HOST_TO_NET_U32(TERM_COLOR_NONE)};
  dispatch(client, PACKET_TYPE_CLIENT_CAPABILITIES, &caps, sizeof(caps));
  REQUIRE((client->width) == (100));
  REQUIRE((client->height) == (30));
  dispatch(client, PACKET_TYPE_PONG, NULL, 0);
  dispatch(client, PACKET_TYPE_CLIENT_LEAVE, NULL, 0);
  REQUIRE(!(atomic_load_bool(&client->active)));
}

void server_client_test_admission_rolls_back_partial_buffers_and_sync_before_a_successful_retry(
    void) {
  for (unsigned failure = 1; failure <= 4; ++failure) {
    allocation_failure = failure;
    REQUIRE((add_transport_client(&server, &transport, "127.0.0.1")) == NULL);
    REQUIRE((g_client_manager.client_count) == (0));
    REQUIRE((g_client_manager.clients_by_id) == NULL);
    REQUIRE((g_client_manager.clients[0].client_id[0]) == (0));
    REQUIRE((g_client_manager.clients[0].incoming_video_buffer) == NULL);
    REQUIRE((g_client_manager.clients[0].incoming_audio_buffer) == NULL);
    CLEAR_ERRNO_ALL();
  }
  allocation_failure = 0;
  client_info_t *client = admit();
  REQUIRE((find_client_by_id(client->client_id)) == (client));
  REQUIRE((add_transport_client(NULL, &transport, "127.0.0.1")) == NULL);
  REQUIRE((add_transport_client(&server, NULL, "127.0.0.1")) == NULL);
  REQUIRE((add_transport_client(&server, &transport, NULL)) == NULL);
  REQUIRE((remove_client(NULL, client->client_id)) == (-1));
  REQUIRE((remove_client(&server, "missing")) == (-1));
  REQUIRE((g_client_manager.client_count) == (1));
}
void server_client_test_concurrent_removal_is_idempotent_and_failed_state_send_does_not_skip_worker_start(
    void) {
  client_info_t *client = admit();
  send_result = ERROR_NETWORK;
  REQUIRE((start_transport_client_threads(&server, client->client_id)) == (0));
  REQUIRE((starts) == (1));
  atomic_store_bool(&client->shutting_down, true);
  REQUIRE((remove_client(&server, client->client_id)) == (0));
  REQUIRE((g_client_manager.client_count) == (1));
  atomic_store_bool(&client->shutting_down, false);
}
void server_client_test_single_opus_callback_wraps_real_audio_and_ignores_incompatible_metadata(
    void) {
  client_info_t *client = admit();
  resume_client(client);
  client->opus_decoder = opus_codec_create_decoder(48000);
  REQUIRE((client->opus_decoder) != NULL);
  uint8_t packet[4096] = {0};
  acip_server_on_audio_opus(packet, 15, client, NULL);
  REQUIRE((audio_ring_buffer_available_read(client->incoming_audio_buffer)) ==
          (0));
  float samples[OPUS_FRAME_SAMPLES * AUDIO_CHANNELS];
  for (unsigned i = 0; i < ARRAY_SIZE(samples); ++i)
    samples[i] = i % 32 < 16 ? 0.25f : -0.25f;
  opus_codec_t *encoder =
      opus_codec_create_encoder(OPUS_APPLICATION_VOIP, 48000, 24000);
  REQUIRE((encoder) != NULL);
  int length = opus_codec_encode(encoder, samples, ARRAY_SIZE(samples),
                                 packet + 16, sizeof(packet) - 16);
  REQUIRE((length) > (0));
  write_u32_unaligned(packet, HOST_TO_NET_U32(44100));
  write_u32_unaligned(packet + 4, HOST_TO_NET_U32(20));
  acip_server_on_audio_opus(packet, length + 16, client, NULL);
  REQUIRE((audio_ring_buffer_available_read(client->incoming_audio_buffer)) ==
          (0));
  write_u32_unaligned(packet, HOST_TO_NET_U32(48000));
  acip_server_on_audio_opus(packet, length + 16, client, NULL);
  REQUIRE((audio_ring_buffer_available_read(client->incoming_audio_buffer)) ==
          (OPUS_FRAME_SAMPLES * AUDIO_CHANNELS));
  REQUIRE(atomic_load_bool(&client->active));
  opus_codec_destroy(encoder);
}
void server_client_test_compatibility_callbacks_validate_protocol_audio_and_remote_log_before_mutating_client(
    void) {
  client_info_t *client = admit();
  protocol_version_packet_t version = {
      .protocol_version = HOST_TO_NET_U16(PROTOCOL_VERSION_MAJOR)};
  acip_server_on_protocol_version(&version, client, NULL);
  REQUIRE(atomic_load_bool(&client->active));
  version.protocol_version = HOST_TO_NET_U16(PROTOCOL_VERSION_MAJOR + 1);
  acip_server_on_protocol_version(&version, client, NULL);
  REQUIRE(atomic_load_bool(&client->active));
  resume_client(client);
  float samples[2] = {0.25f, -0.25f};
  acip_server_on_audio(samples, sizeof(samples), client, NULL);
  float actual[2 * AUDIO_CHANNELS];
  REQUIRE((audio_ring_buffer_read(client->incoming_audio_buffer, actual,
                                  ARRAY_SIZE(actual))) == (ARRAY_SIZE(actual)));
  for (size_t i = 0; i < ARRAY_SIZE(actual); ++i)
    REQUIRE(asciichat_test_approx(actual[i], samples[i / AUDIO_CHANNELS]));
  remote_log_packet_t header = {.log_level = LOG_INFO,
                                .direction =
                                    REMOTE_LOG_DIRECTION_CLIENT_TO_SERVER,
                                .message_length = HOST_TO_NET_U32(5)};
  acip_server_on_remote_log(&header, "hello", client, NULL);
  REQUIRE(atomic_load_bool(&client->active));
  header.direction = REMOTE_LOG_DIRECTION_SERVER_TO_CLIENT;
  acip_server_on_remote_log(&header, "hello", client, NULL);
  expect_rejected(client);
}
void server_client_test_image_callback_rejects_invalid_dimensions_and_handles_an_absent_video_buffer(
    void) {
  client_info_t *client = admit();
  image_frame_packet_t header = {
      .width = 2, .height = 2, .pixel_format = PIXEL_FORMAT_RGB};
  uint8_t pixels[12] = {0};
  acip_server_on_image_frame(NULL, pixels, sizeof(pixels), client, NULL);
  acip_server_on_image_frame(&header, NULL, sizeof(pixels), client, NULL);
  acip_server_on_image_frame(&header, pixels, 2, client, NULL);
  REQUIRE((client->frames_received) == (0));
  REQUIRE(atomic_load_bool(&client->active));
  header.width = 0;
  acip_server_on_image_frame(&header, pixels, sizeof(pixels), client, NULL);
  expect_rejected(client);
  resume_client(client);
  header.width = UINT32_MAX;
  acip_server_on_image_frame(&header, pixels, sizeof(pixels), client, NULL);
  expect_rejected(client);
  resume_client(client);
  header.width = 2;
  video_frame_buffer_destroy(client->incoming_video_buffer);
  client->incoming_video_buffer = NULL;
  acip_server_on_image_frame(&header, pixels, sizeof(pixels), client, NULL);
  REQUIRE(atomic_load_bool(&client->active));
  REQUIRE((client->frames_received) == (0));
  REQUIRE((client->frames_received_logged) == (1));
}
