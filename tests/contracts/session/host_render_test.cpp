#include <catch2/catch_test_macros.hpp>
#include <options/runtime.h>
/* Capability packets must affect the frames delivered by the discovery host. */
#include "session/display.h"
#include "session/frame_validation.h"
#include "session/host.h"
#include "session/host_timing.h"
#include <array>
#include <ascii-chat/buffer.h>
#include <ascii-chat/network/acip/send.h>
#include <ascii-chat/network/connection.h>
#include <ascii-chat/network/negotiation.h>
#include <ascii-chat/util/time.h>
#include <cstdio>
#include <libplatform/filesystem.h>
#include <sstream>

#include "session/protocol.h"
#include <ascii-chat/common.h>
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/video/ascii/palette.h>
#include <ascii-chat/video/ascii/rle.h>
#include <ascii-chat/video/rgba/video_frame.h>

typedef struct {
  session_protocol_t protocol;
  char *frame;
  unsigned frames;
} sink_t;

static asciichat_error_t receive_frame(const ascii_frame_packet_t *header,
                                       const char *text, void *context) {
  auto *sink = static_cast<sink_t *>(context);
  REQUIRE((header->width == 40 && header->height == 12));
  SAFE_FREE(sink->frame);
  SAFE_STRDUP(sink->frame, text);
  sink->frames++;
  return ASCIICHAT_OK;
}

static asciichat_error_t send_frame(acip_transport_t *transport,
                                    const socket_buffer_t *buffers,
                                    size_t count) {
  size_t length = 0;
  for (size_t i = 0; i < count; ++i)
    length += buffers[i].len;
  uint8_t *packet = SAFE_MALLOC(length, uint8_t *);
  size_t offset = 0;
  for (size_t i = 0; i < count; ++i) {
    memcpy(packet + offset, buffers[i].data, buffers[i].len);
    offset += buffers[i].len;
  }
  REQUIRE(length >= sizeof(packet_header_t));
  packet_header_t header;
  memcpy(&header, packet, sizeof(header));
  REQUIRE((NET_TO_HOST_U32(header.length)) == (length - sizeof(header)));
  if (NET_TO_HOST_U16(header.type) != PACKET_TYPE_ASCII_FRAME) {
    SAFE_FREE(packet);
    return ASCIICHAT_OK;
  }
  auto *sink = static_cast<sink_t *>(transport->impl_data);
  asciichat_error_t result = session_protocol_dispatch(
      &sink->protocol, PACKET_TYPE_ASCII_FRAME, packet + sizeof(header),
      length - sizeof(header));
  asciichat_error_context_t error{};
  errno_has(&error);
  REQUIRE((result) == (ASCIICHAT_OK));
  SAFE_FREE(packet);
  return result;
}

static terminal_capabilities_packet_t capabilities(terminal_color_mode_t color,
                                                   palette_type_t palette,
                                                   const char *custom) {
  terminal_capabilities_packet_t packet = {
      .width = HOST_TO_NET_U16(40),
      .height = HOST_TO_NET_U16(12),
      .color_level = HOST_TO_NET_U32(color),
      .utf8_support = HOST_TO_NET_U32(1),
      .palette_type = HOST_TO_NET_U32(palette)};
  if (custom)
    std::snprintf(packet.palette_custom, sizeof(packet.palette_custom), "%s",
                  custom);
  return packet;
}

static void patch(session_host_t *host, uint32_t id, const char *json) {
  uint8_t payload[ACIP_SETTINGS_MAX_SIZE];
  size_t length;
  acip_settings_header_t header = {
      .schema = 1, .request = 1, .expected_revision = UINT32_MAX};
  REQUIRE((acip_settings_encode(&header, json, payload, sizeof(payload),
                                &length)) == (ASCIICHAT_OK));
  REQUIRE((session_host_receive_packet(host, id, PACKET_TYPE_ACIP_SETTINGS_SYNC,
                                       payload, length)) == (ASCIICHAT_OK));
}

TEST_CASE("host_render/default_remote_fps_is_serialized_as_auto",
          "[host_render] [contract]") {
  options_t values{};
  char *json = options_values_json(&values, true);
  REQUIRE(json);
  REQUIRE(strstr(json, "\"fps\":0") != NULL);
  SAFE_FREE(json);
}

static void update(session_host_t *host, uint32_t id,
                   const terminal_capabilities_packet_t *caps) {
  REQUIRE(
      (session_host_receive_packet(host, id, PACKET_TYPE_CLIENT_CAPABILITIES,
                                   caps, sizeof(*caps))) == (ASCIICHAT_OK));
  acip_render_settings_t settings{};
  REQUIRE((acip_render_settings_capabilities(&settings, caps)) ==
          (ASCIICHAT_OK));
  options_t *values = SAFE_MALLOC(sizeof(*values), options_t *);
  acip_render_settings_options(&settings, values);
  char *json = options_values_json(values, true);
  REQUIRE(json);
  patch(host, id, json);
  SAFE_FREE(json);
  SAFE_FREE(values);
}
static asciichat_error_t render_tick(session_host_t *host) {
  time_sleep_ns(20 * NS_PER_MS_INT);
  return session_host_render_video(host);
}

/* Ignore ANSI control sequences and grid whitespace when checking palette use.
 */
static void check_palette(const char *frame, const char *allowed) {
  size_t characters = 0;
  for (const unsigned char *p = (const unsigned char *)frame; *p; ++p) {
    if (*p == '\033' && p[1] == '[') {
      p += 2;
      while (*p && (*p < 0x40 || *p > 0x7e))
        ++p;
      REQUIRE(*p);
    } else if (*p != ' ' && *p != '\r' && *p != '\n') {
      REQUIRE(strchr(allowed, *p));
      ++characters;
    }
  }
  REQUIRE(characters > 0);
}

typedef struct {
  session_host_render_config_t config;
  sink_t sink;
} display_t;

static asciichat_error_t display_config(void *context,
                                        session_host_render_config_t *config) {
  *config = ((display_t *)context)->config;
  return ASCIICHAT_OK;
}

static void display_frame(void *context, const char *text, size_t size,
                          int width, int height) {
  REQUIRE((size) == (strlen(text)));
  ascii_frame_packet_t header = {.width = (uint32_t)width,
                                 .height = (uint32_t)height};
  REQUIRE((receive_frame(&header, text, &((display_t *)context)->sink)) ==
          (ASCIICHAT_OK));
}

static uint16_t unused_port(void) {
  socket_t probe = socket_create("render_port", AF_INET, SOCK_STREAM, 0);
  REQUIRE((probe) != (INVALID_SOCKET_VALUE));
  struct sockaddr_in address = {.sin_family = AF_INET,
                                .sin_addr.s_addr =
                                    HOST_TO_NET_U32(INADDR_LOOPBACK)};
  REQUIRE((socket_bind(probe, (struct sockaddr *)&address, sizeof(address))) ==
          (0));
  socklen_t length = sizeof(address);
  REQUIRE((socket_getsockname(probe, (struct sockaddr *)&address, &length)) ==
          (0));
  uint16_t port = NET_TO_HOST_U16(address.sin_port);
  socket_close(probe);
  return port;
}
static network_connection_t *connect_host(uint16_t port) {
  network_connection_t *owner = NULL;
  REQUIRE((network_connection_open("host_render_peer", "127.0.0.1", port, NULL,
                                   &owner, NULL)) == (ASCIICHAT_OK));
  REQUIRE((network_connection_prepare_security(owner, false, NULL)) ==
          (ASCIICHAT_OK));
  REQUIRE((network_client_negotiate(network_connection_transport(owner),
                                    network_connection_handshake(owner),
                                    network_connection_crypto_mode(owner),
                                    NETWORK_PROTOCOL_MEDIA)) == (ASCIICHAT_OK));
  network_connection_ready(owner);
  // A ready host must acknowledge admission before clients send capabilities
  // or stream control. Drain and validate that packet before ping/interrupt
  // tests.
  packet_type_t type{};
  void *payload = NULL, *allocation = NULL;
  size_t length = 0;
  REQUIRE((packet_receive_via_transport(network_connection_transport(owner),
                                        &type, &payload, &length,
                                        &allocation)) == (ASCIICHAT_OK));
  REQUIRE((type) == (PACKET_TYPE_SERVER_STATE));
  REQUIRE((length) == (sizeof(server_state_packet_t)));
  server_state_packet_t state;
  memcpy(&state, payload, sizeof(state));
  REQUIRE((NET_TO_HOST_U32(state.connected_client_count)) == (1));
  REQUIRE((NET_TO_HOST_U32(state.active_client_count)) == (1));
  CHECK((NET_TO_HOST_U32(state.video_decode_capabilities) &
         VIDEO_CODEC_CAP_RGBA) != 0);
  buffer_release(allocation);
  return owner;
}
static void receive_render(sink_t *sink) {
  packet_type_t type;
  void *payload = NULL, *allocation = NULL;
  size_t size = 0;
  REQUIRE((packet_receive_via_transport(sink->protocol.transport, &type,
                                        &payload, &size, &allocation)) ==
          (ASCIICHAT_OK));
  REQUIRE((session_protocol_dispatch(&sink->protocol, type, payload, size)) ==
          (ASCIICHAT_OK));
  buffer_release(allocation);
}
static void test_ascii_only_display(const image_t *image) {
  session_host_config_t config = {.max_clients = 1};
  session_host_t *host = session_host_create(&config);
  REQUIRE(host);
  uint32_t source = session_host_add_memory_participant(host);
  REQUIRE((source &&
           session_host_inject_frame(host, source, image) == ASCIICHAT_OK));
  display_t display = {
      .config = {.width = 40,
                 .height = 12,
                 .caps = {.color_level = TERM_COLOR_NONE,
                          .render_mode = RENDER_MODE_HALF_BLOCK},
                 .palette = get_builtin_palette(PALETTE_BLOCKS)->chars}};
  session_host_render_target_t target = {.get_config = display_config,
                                         .render_frame = display_frame,
                                         .context = &display};
  REQUIRE((session_host_set_render_target(host, &target)) == (ASCIICHAT_OK));
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  REQUIRE(display.sink.frame);
  for (const unsigned char *p = (const unsigned char *)display.sink.frame; *p;
       ++p)
    REQUIRE(*p < 128);
  SAFE_FREE(display.sink.frame);
  session_host_destroy(host);
}

static void test_tcp_delivery(const image_t *image) {
  REQUIRE((socket_init()) == (ASCIICHAT_OK));
  session_host_config_t config = {
      .port = unused_port(), .ipv4_address = "127.0.0.1", .max_clients = 2};
  session_host_t *host = session_host_create(&config);
  REQUIRE((host && session_host_start(host) == ASCIICHAT_OK));
  network_connection_t *owner = connect_host(config.port);
  uint32_t client = 0;
  REQUIRE((session_host_get_client_ids(host, &client, 1) == 1 && client));
  uint32_t source = session_host_add_memory_participant(host);
  REQUIRE((source &&
           session_host_inject_frame(host, source, image) == ASCIICHAT_OK));
  sink_t sink = {0};
  session_protocol_init(
      &sink.protocol, network_connection_transport(owner),
      (session_protocol_media_t){.on_frame = receive_frame, .context = &sink},
      (acip_client_callbacks_t){0});
  terminal_capabilities_packet_t caps =
      capabilities(TERM_COLOR_NONE, PALETTE_CUSTOM, "TT");
  update(host, client, &caps);
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  while (sink.frames < 1)
    receive_render(&sink);
  REQUIRE((sink.frames) == (1));
  check_palette(sink.frame, "T");
  session_host_render_target_t target = {.client_id = client};
  REQUIRE((session_host_set_render_target(host, &target)) == (ASCIICHAT_OK));
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  while (sink.frames < 2)
    receive_render(&sink);
  REQUIRE((sink.frames) == (2));
  check_palette(sink.frame, "T");
  network_connection_destroy(&owner);
  REQUIRE((session_host_destroy(host)) == (ASCIICHAT_OK));
  socket_cleanup();
  SAFE_FREE(sink.frame);
}

static asciichat_error_t accept_send(acip_transport_t *transport,
                                     const void *data, size_t length) {
  (void)transport;
  (void)data;
  (void)length;
  return ASCIICHAT_OK;
}
static asciichat_error_t reject_send(acip_transport_t *transport,
                                     const void *data, size_t length) {
  (void)transport;
  (void)data;
  (void)length;
  return ERROR_NETWORK;
}
static void count_destroy(acip_transport_t *transport) {
  ++*(int *)transport->user_data;
}
static void test_transport_ownership(void) {
  session_host_config_t config = {.max_clients = 1};
  session_host_t *host = session_host_create(&config);
  REQUIRE(host);
  int destroyed = 0;
  const acip_transport_methods_t good = {.send = accept_send,
                                         .destroy_impl = count_destroy};
  const acip_transport_methods_t bad = {.send = reject_send,
                                        .destroy_impl = count_destroy};
  acip_transport_t *original =
      SAFE_CALLOC(1, sizeof(*original), acip_transport_t *);
  original->methods = &good;
  original->user_data = &destroyed;
  uint32_t id =
      session_host_add_client(host, original, ACIP_TRANSPORT_OWNED, "owned", 0);
  REQUIRE(id);
  REQUIRE((session_host_set_client_transport(host, id, original,
                                             ACIP_TRANSPORT_BORROWED)) ==
          (ERROR_INVALID_STATE));
  acip_transport_t *candidate =
      SAFE_CALLOC(1, sizeof(*candidate), acip_transport_t *);
  candidate->methods = &bad;
  candidate->user_data = &destroyed;
  REQUIRE((session_host_set_client_transport(
              host, id, candidate, ACIP_TRANSPORT_OWNED)) == (ERROR_NETWORK));
  REQUIRE((session_host_get_client_transport(host, id) == original &&
           destroyed == 0));
  acip_transport_destroy(candidate);
  REQUIRE((destroyed) == (1));
  REQUIRE((session_host_set_client_transport(
              host, id, NULL, ACIP_TRANSPORT_BORROWED)) == (ASCIICHAT_OK));
  REQUIRE((!session_host_get_client_transport(host, id) && destroyed == 2));
  session_host_destroy(host);
  REQUIRE((destroyed) == (2));
}

typedef struct {
  acip_transport_t *transport;
  asciichat_error_t result;
  atomic_t entered;
} receive_wait_t;
static void *receive_wait(void *context) {
  auto *wait = static_cast<receive_wait_t *>(context);
  void *data = NULL, *allocation = NULL;
  size_t size = 0;
  atomic_store_bool(&wait->entered, true);
  wait->result =
      acip_transport_recv(wait->transport, &data, &size, &allocation);
  buffer_release(allocation);
  return NULL;
}
static void test_listener_interrupt(void) {
  REQUIRE((socket_init()) == (ASCIICHAT_OK));
  session_host_config_t config = {
      .port = unused_port(), .ipv4_address = "127.0.0.1", .max_clients = 1};
  session_host_t *host = session_host_create(&config);
  REQUIRE((host && session_host_start(host) == ASCIICHAT_OK));
  network_connection_t *peer = connect_host(config.port);
  acip_transport_t *transport = network_connection_transport(peer);
  transport->receive_timeout_ns = 5 * NS_PER_SEC_INT;
  receive_wait_t wait = {.transport = transport};
  platform_thread_t thread;
  REQUIRE((platform_thread_create(&thread, "accepted_receive", receive_wait,
                                  &wait)) == (ASCIICHAT_OK));
  while (!atomic_load_bool(&wait.entered))
    platform_sleep_ms(1);
  acip_transport_interrupt(transport);
  REQUIRE((thread_join_timeout(&thread, NULL, NS_PER_SEC_INT)) ==
          (ASCIICHAT_OK));
  REQUIRE(
      (wait.result != ASCIICHAT_OK && !acip_transport_is_connected(transport)));
  REQUIRE((session_host_stop(host)) == (ASCIICHAT_OK));
  REQUIRE((session_host_stop(host)) == (ASCIICHAT_OK));
  network_connection_destroy(&peer);
  REQUIRE((session_host_destroy(host)) == (ASCIICHAT_OK));
  socket_cleanup();
}

static void test_host_listener(void) {
  REQUIRE((socket_init()) == (ASCIICHAT_OK));
  session_host_config_t invalid = {.port = UINT16_MAX + 1};
  session_host_t *invalid_host = session_host_create(&invalid);
  REQUIRE((invalid_host &&
           session_host_start(invalid_host) == ERROR_INVALID_PARAM));
  session_host_destroy(invalid_host);
  uint16_t port = unused_port();
  session_host_config_t config = {
      .port = port, .ipv4_address = "127.0.0.1", .max_clients = 1};
  session_host_t *host = session_host_create(&config);
  REQUIRE((host && session_host_start(host) == ASCIICHAT_OK));
  network_connection_t *peer_owner = connect_host(port);
  acip_transport_t *peer = network_connection_transport(peer_owner);
  uint32_t id = 0;
  uint64_t deadline = time_get_ns() + 5 * NS_PER_SEC_INT;
  while (!session_host_get_client_ids(host, &id, 1) && time_get_ns() < deadline)
    platform_sleep_ms(1);
  REQUIRE(id);
  REQUIRE((packet_send_via_transport(peer, PACKET_TYPE_PING, NULL, 0, 0)) ==
          (ASCIICHAT_OK));
  packet_type_t type{};
  void *payload = NULL, *allocation = NULL;
  size_t length = 0;
  REQUIRE((packet_receive_via_transport(peer, &type, &payload, &length,
                                        &allocation)) == (ASCIICHAT_OK));
  REQUIRE((type == PACKET_TYPE_PONG && length == 0));
  buffer_release(allocation);
  // An over-capacity peer is rejected through transport cleanup on the library
  // loop.
  network_connection_t *excess_owner = NULL;
  REQUIRE((network_connection_open("host_excess_peer", "127.0.0.1", port, NULL,
                                   &excess_owner, NULL)) == (ASCIICHAT_OK));
  acip_transport_t *excess = network_connection_transport(excess_owner);
  REQUIRE((packet_receive_via_transport(excess, &type, &payload, &length,
                                        &allocation)) != (ASCIICHAT_OK));
  buffer_release(allocation);
  network_connection_destroy(&excess_owner);
  REQUIRE((packet_send_via_transport(peer, PACKET_TYPE_PING, NULL, 0, 0)) ==
          (ASCIICHAT_OK));
  REQUIRE((packet_receive_via_transport(peer, &type, &payload, &length,
                                        &allocation)) == (ASCIICHAT_OK));
  REQUIRE((type) == (PACKET_TYPE_PONG));
  buffer_release(allocation);
  session_host_stop(host);
  REQUIRE(!session_host_is_running(host));
  REQUIRE((packet_receive_via_transport(peer, &type, &payload, &length,
                                        &allocation)) != (ASCIICHAT_OK));
  buffer_release(allocation);
  network_connection_destroy(&peer_owner);
  session_host_destroy(host);
  socket_cleanup();
}

static void test_host_reentry(void) {
  REQUIRE((socket_init()) == (ASCIICHAT_OK));
  uint16_t port = unused_port();
  session_host_config_t config = {
      .port = port, .ipv4_address = "127.0.0.1", .max_clients = 1};
  session_host_t *host = session_host_create(&config);
  REQUIRE((host && session_host_start(host) == ASCIICHAT_OK));
  for (int reentry = 0; reentry < 3; ++reentry) {
    uint32_t source = session_host_add_memory_participant(host);
    REQUIRE(source);
    REQUIRE((session_host_start_render(host)) == (ASCIICHAT_OK));
    session_host_stop_render(host);
    REQUIRE((session_host_remove_client(host, source)) == (ASCIICHAT_OK));
    REQUIRE((session_host_get_client_count(host)) == (0));
  }
  session_host_destroy(host);
  socket_cleanup();
}

static void test_audio_cadence(void) {
  uint64_t deadline = 0;
  const uint64_t start = NS_PER_SEC_INT;
  REQUIRE(!session_host_audio_due(&deadline, start));
  unsigned ticks = 0;
  // A 21 ms scheduler must still consume 500 frames over ten seconds.
  for (uint64_t elapsed = 21; elapsed < 10000; elapsed += 21)
    while (session_host_audio_due(&deadline, start + elapsed * NS_PER_MS_INT))
      ticks++;
  while (session_host_audio_due(&deadline, start + 10 * NS_PER_SEC_INT))
    ticks++;
  REQUIRE((ticks) == (500));
  REQUIRE((deadline) == (start + 10 * NS_PER_SEC_INT + 20 * NS_PER_MS_INT));
  REQUIRE(session_host_audio_due(&deadline, start + 11 * NS_PER_SEC_INT));
  REQUIRE(!session_host_audio_due(&deadline, start + 11 * NS_PER_SEC_INT));
  REQUIRE((deadline) == (start + 11 * NS_PER_SEC_INT + 20 * NS_PER_MS_INT));
}

static void setup(void) {
  log_init(NULL, LOG_DEV, false, false);
  log_set_terminal_output(false);
  REQUIRE((options_state_init()) == (ASCIICHAT_OK));
  options_t *values = SAFE_MALLOC(sizeof(*values), options_t *);
  *values = options_t_new();
  values->no_encrypt = true;
  REQUIRE((options_state_set(values)) == (ASCIICHAT_OK));
  SAFE_FREE(values);
}

static void teardown(void) {
  options_state_destroy();
  log_destroy();
}

struct HostRenderFixture {
  HostRenderFixture() { setup(); }
  ~HostRenderFixture() { teardown(); }
};

TEST_CASE_METHOD(HostRenderFixture,
                 "host_render/recipient_settings_and_delivery",
                 "[host_render] [contract]") {
  session_host_config_t config = {.max_clients = 4};
  session_host_t *host = session_host_create(&config);
  REQUIRE(host);
  uint32_t source = session_host_add_memory_participant(host);
  REQUIRE(source);
  image_t *image = image_new(8, 4);
  REQUIRE(image);
  for (int i = 0; i < image->w * image->h; ++i)
    image->pixels[i] =
        (rgb_pixel_t){.r = (uint8_t)(40 + i * 6), .g = 25, .b = 100};
  REQUIRE((session_host_inject_frame(host, source, image)) == (ASCIICHAT_OK));

  sink_t sinks[3] = {0};
  acip_transport_t transports[3]{};
  uint32_t ids[3];
  const acip_transport_methods_t methods = {.sendv = send_frame};
  for (int i = 0; i < 3; ++i) {
    transports[i].methods = &methods;
    transports[i].impl_data = &sinks[i];
    session_protocol_init(&sinks[i].protocol, &transports[i],
                          (session_protocol_media_t){.on_frame = receive_frame,
                                                     .context = &sinks[i]},
                          (acip_client_callbacks_t){0});
    ids[i] =
        session_host_add_client(host, NULL, ACIP_TRANSPORT_BORROWED, "test", 0);
    REQUIRE(ids[i]);
    uint8_t query[ACIP_SETTINGS_HEADER_SIZE];
    size_t query_length;
    acip_settings_header_t header = {.schema = 1,
                                     .expected_revision = UINT32_MAX};
    REQUIRE((acip_settings_encode(&header, "", query, sizeof(query),
                                  &query_length)) == (ASCIICHAT_OK));
    REQUIRE((session_host_receive_packet(
                host, ids[i], PACKET_TYPE_ACIP_SETTINGS_SYNC, query,
                query_length)) == (ERROR_INVALID_STATE));
    CLEAR_ERRNO();
    REQUIRE((session_host_set_client_transport(host, ids[i], &transports[i],
                                               ACIP_TRANSPORT_BORROWED)) ==
            (ASCIICHAT_OK));
    REQUIRE((session_host_set_client_transport(host, ids[i], NULL,
                                               ACIP_TRANSPORT_BORROWED)) ==
            (ASCIICHAT_OK));
    REQUIRE((session_host_get_client_transport(host, ids[i])) == (NULL));
    REQUIRE((session_host_set_client_transport(host, ids[i], &transports[i],
                                               ACIP_TRANSPORT_BORROWED)) ==
            (ASCIICHAT_OK));
  }
  display_t display = {.config = {.caps = {.color_level = TERM_COLOR_NONE},
                                  .palette = "ZZ",
                                  .width = 40,
                                  .height = 12}};
  session_host_render_target_t target = {.get_config = display_config,
                                         .render_frame = display_frame,
                                         .context = &display};
  REQUIRE((session_host_set_render_target(host, &target)) == (ASCIICHAT_OK));

  terminal_capabilities_packet_t caps[3] = {
      capabilities(TERM_COLOR_TRUECOLOR, PALETTE_CUSTOM, "XY"),
      capabilities(TERM_COLOR_256, PALETTE_CUSTOM, "XY"),
      capabilities(TERM_COLOR_NONE, PALETTE_CUSTOM, "XY")};
  for (int i = 0; i < 3; ++i)
    update(host, ids[i], &caps[i]);
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  REQUIRE(strstr(sinks[0].frame, "\033[38;2;"));
  REQUIRE(strstr(sinks[1].frame, "\033[38;5;"));
  REQUIRE(!strstr(sinks[1].frame, "\033[38;2;"));
  REQUIRE(!strstr(sinks[2].frame, "\033[38;"));
  for (int i = 0; i < 3; ++i)
    check_palette(sinks[i].frame, "XY");

  // Palette-only updates at identical dimensions must not share another
  // client's grid.
  caps[0] = capabilities(TERM_COLOR_NONE, PALETTE_CUSTOM, "XX");
  caps[1] = capabilities(TERM_COLOR_NONE, PALETTE_CUSTOM, "YY");
  caps[2] = capabilities(TERM_COLOR_NONE, PALETTE_MINIMAL, NULL);
  for (int i = 0; i < 3; ++i)
    update(host, ids[i], &caps[i]);
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  check_palette(sinks[0].frame, "X");
  check_palette(sinks[1].frame, "Y");
  check_palette(sinks[2].frame, PALETTE_CHARS_MINIMAL);

  // Filters also distinguish cache entries and must leave the shared source
  // intact.
  caps[0] = caps[1] = caps[2] =
      capabilities(TERM_COLOR_TRUECOLOR, PALETTE_STANDARD, NULL);
  caps[1].color_filter = COLOR_FILTER_GREEN;
  for (int i = 0; i < 3; ++i)
    update(host, ids[i], &caps[i]);
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  REQUIRE((strcmp(sinks[0].frame, sinks[1].frame)) != (0));
  REQUIRE((strcmp(sinks[0].frame, sinks[2].frame)) == (0));

  caps[1] = capabilities(TERM_COLOR_16, PALETTE_STANDARD, NULL);
  caps[2] = capabilities(TERM_COLOR_256, PALETTE_STANDARD, NULL);
  caps[2].render_mode = HOST_TO_NET_U32(RENDER_MODE_BACKGROUND);
  update(host, ids[1], &caps[1]);
  update(host, ids[2], &caps[2]);
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  REQUIRE(strstr(sinks[1].frame, "\033["));
  REQUIRE(!strstr(sinks[1].frame, "\033[38;"));
  REQUIRE(strstr(sinks[2].frame, "\033[48;5;"));
  caps[2].render_mode = HOST_TO_NET_U32(RENDER_MODE_HALF_BLOCK);
  update(host, ids[2], &caps[2]);
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  REQUIRE(strstr(sinks[2].frame, "\xe2\x96\x80"));
  caps[2].color_level = HOST_TO_NET_U32(TERM_COLOR_NONE);
  update(host, ids[2], &caps[2]);
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  REQUIRE((strstr(sinks[2].frame, "░") || strstr(sinks[2].frame, "▒") ||
           strstr(sinks[2].frame, "▓") || strstr(sinks[2].frame, "█")));
  // Invalid runtime transactions leave all recipients' last committed values
  // intact.
  for (int i = 0; i < 3; ++i) {
    caps[i] = capabilities(TERM_COLOR_NONE, PALETTE_STANDARD, NULL);
    update(host, ids[i], &caps[i]);
  }
  patch(host, ids[1],
        "{\"color_mode\":999,\"palette_type\":6,\"palette_custom\":\"XX\"}");
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  REQUIRE((strcmp(sinks[0].frame, sinks[1].frame)) == (0));
  REQUIRE((strcmp(sinks[0].frame, sinks[2].frame)) == (0));
  patch(host, ids[1], "{\"palette_type\":6,\"palette_custom\":\"\"}");
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  REQUIRE((strcmp(sinks[0].frame, sinks[1].frame)) == (0));

  REQUIRE((display.sink.frames) == (8));
  check_palette(display.sink.frame, "Z");
  // A local backend also picks up changed rendering settings at the next tick.
  display.config.caps.color_level = TERM_COLOR_TRUECOLOR;
  display.config.palette = "LL";
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  REQUIRE((display.sink.frames) == (9));
  REQUIRE(strstr(display.sink.frame, "\033[38;2;"));
  check_palette(display.sink.frame, "L");
  SAFE_FREE(display.sink.frame);

  // Browser hosts use a local client as the target, with no terminal display.
  target = (session_host_render_target_t){.client_id = ids[1]};
  REQUIRE((session_host_set_render_target(host, &target)) == (ASCIICHAT_OK));
  caps[1] = capabilities(TERM_COLOR_NONE, PALETTE_CUSTOM, "WW");
  update(host, ids[1], &caps[1]);
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  check_palette(sinks[1].frame, "W");
  REQUIRE((display.sink.frames) == (9));
  for (int i = 0; i < 3; ++i) {
    REQUIRE((sinks[i].frames) ==
            (10)); // Local clients receive exactly one frame per tick.
    SAFE_FREE(sinks[i].frame);
  }
  REQUIRE((session_host_remove_client(host, ids[1])) == (ASCIICHAT_OK));
  REQUIRE((session_host_set_render_target(host, &target)) == (ERROR_NOT_FOUND));
  REQUIRE((session_host_set_render_target(host, NULL)) == (ASCIICHAT_OK));
  session_host_destroy(host);
  image_destroy(image);
}

TEST_CASE_METHOD(HostRenderFixture, "host_render/audio_cadence",
                 "[host_render] [contract]") {
  test_audio_cadence();
}

TEST_CASE_METHOD(HostRenderFixture, "host_render/reentry",
                 "[host_render] [contract]") {
  test_host_reentry();
}

TEST_CASE_METHOD(HostRenderFixture, "host_render/transport_ownership",
                 "[host_render] [contract]") {
  test_transport_ownership();
}

TEST_CASE_METHOD(HostRenderFixture, "host_render/listener",
                 "[host_render] [contract]") {
  test_host_listener();
}

TEST_CASE_METHOD(HostRenderFixture, "host_render/listener_interrupt",
                 "[host_render] [contract]") {
  test_listener_interrupt();
}

TEST_CASE_METHOD(HostRenderFixture, "host_render/tcp_delivery",
                 "[host_render] [contract]") {
  image_t *image = image_new(8, 4);
  REQUIRE((image) != nullptr);
  for (int i = 0; i < image->w * image->h; ++i)
    image->pixels[i] =
        (rgb_pixel_t){.r = (uint8_t)(40 + i * 6), .g = 25, .b = 100};
  test_tcp_delivery(image);
  image_destroy(image);
}

TEST_CASE_METHOD(HostRenderFixture, "host_render/ascii_only_display",
                 "[host_render] [contract]") {
  image_t *image = image_new(8, 4);
  REQUIRE((image) != nullptr);
  for (int i = 0; i < image->w * image->h; ++i)
    image->pixels[i] =
        (rgb_pixel_t){.r = (uint8_t)(40 + i * 6), .g = 25, .b = 100};
  test_ascii_only_display(image);
  image_destroy(image);
}

TEST_CASE_METHOD(HostRenderFixture, "host_render/mirror_output_validation",
                 "[host_render] [contract]") {
  REQUIRE((options_set_int("width", 40)) == (ASCIICHAT_OK));
  REQUIRE((options_set_int("height", 12)) == (ASCIICHAT_OK));
  options_edit_t edits[] = {
      {.name = "palette_type",
       .type = OPTIONS_VALUE_INT,
       .value.integer = PALETTE_CUSTOM},
      {.name = "palette_custom",
       .type = OPTIONS_VALUE_STRING,
       .value.string = "XX"},
  };
  options_patch_t patch = {
      .edits = edits, .count = 2, .expected_revision = OPTIONS_REVISION_ANY};
  REQUIRE((options_apply_patch(&patch, NULL)) == (ASCIICHAT_OK));
  image_t *image = image_new(8, 4);
  REQUIRE((image) != nullptr);
  for (int i = 0; i < image->w * image->h; ++i)
    image->pixels[i] = (rgb_pixel_t){.r = 120, .g = 80, .b = 40};
  session_display_config_t config = {.snapshot_mode = true,
                                     .palette_type = PALETTE_CUSTOM,
                                     .custom_palette = "XX",
                                     .color_mode = TERM_COLOR_NONE};
  session_display_ctx_t *display = session_display_create(&config);
  REQUIRE((display) != nullptr);
  for (int mode = RENDER_MODE_FOREGROUND; mode <= RENDER_MODE_HALF_BLOCK;
       ++mode) {
    REQUIRE((options_set_int("render_mode", mode)) == (ASCIICHAT_OK));
    for (int color = TERM_COLOR_NONE; color <= TERM_COLOR_TRUECOLOR; ++color) {
      REQUIRE((options_set_int("color_mode", color)) == (ASCIICHAT_OK));
      char *text = session_display_convert_to_ascii_reuse(display, image);
      REQUIRE((text) != nullptr);
      REQUIRE((session_frame_validate(text, strlen(text), 40, 12)) ==
              (ASCIICHAT_OK));
      session_display_release_ascii(display, text);
    }
  }
  REQUIRE((options_set_int("render_mode", RENDER_MODE_FOREGROUND)) ==
          (ASCIICHAT_OK));
  // Live options restore the renderer palette before the next frame.
  char *palette = (char *)session_display_get_palette_chars(display);
  palette[0] = '\x1b';
  palette[1] = 0;
  CLEAR_ERRNO();
  char *recovered = session_display_convert_to_ascii_reuse(display, image);
  REQUIRE((recovered) != nullptr);
  REQUIRE((session_frame_validate(recovered, strlen(recovered), 40, 12)) ==
          (ASCIICHAT_OK));
  session_display_release_ascii(display, recovered);
  session_display_destroy(display);
  REQUIRE((options_set_int("renderer", ASCII_RENDERER_LUMINANCE)) ==
          (ASCIICHAT_OK));
  config.custom_palette = "界é";
  edits[1].value.string = config.custom_palette;
  REQUIRE((options_apply_patch(&patch, NULL)) == (ASCIICHAT_OK));
  display = session_display_create(&config);
  REQUIRE((display) != nullptr);
  char *wide = session_display_convert_to_ascii_reuse(display, image);
  REQUIRE((wide) != nullptr);
  REQUIRE((session_frame_validate(wide, strlen(wide), 40, 12)) ==
          (ASCIICHAT_OK));
  session_display_release_ascii(display, wide);
  session_display_destroy(display);
  image_destroy(image);
}

typedef struct {
  unsigned frames;
  bool fail;
  char text[4096];
} broadcast_sink_t;
static asciichat_error_t
broadcast_frame_received(const ascii_frame_packet_t *header, const char *text,
                         void *context) {
  auto *sink = static_cast<broadcast_sink_t *>(context);
  REQUIRE((header->width) == (80));
  REQUIRE((header->height) == (24));
  ++sink->frames;
  std::snprintf(sink->text, sizeof(sink->text), "%s", text);
  return ASCIICHAT_OK;
}
static asciichat_error_t broadcast_send(acip_transport_t *transport,
                                        const void *data, size_t length) {
  packet_header_t header;
  REQUIRE((length) >= (sizeof(header)));
  memcpy(&header, data, sizeof(header));
  if (NET_TO_HOST_U16(header.type) != PACKET_TYPE_ASCII_FRAME)
    return ASCIICHAT_OK;
  auto *sink = static_cast<broadcast_sink_t *>(transport->impl_data);
  if (sink->fail)
    return ERROR_NETWORK;
  session_protocol_t protocol;
  session_protocol_init(
      &protocol, transport,
      (session_protocol_media_t){.on_frame = broadcast_frame_received,
                                 .context = sink},
      (acip_client_callbacks_t){0});
  return session_protocol_dispatch(&protocol, PACKET_TYPE_ASCII_FRAME,
                                   (const uint8_t *)data + sizeof(header),
                                   length - sizeof(header));
}
TEST_CASE("host_render/"
          "broadcast_and_targeted_frames_preserve_membership_when_one_"
          "recipient_fails",
          "[host_render] [contract]") {
  socket_init();
  session_host_config_t config = {
      .port = unused_port(), .ipv4_address = "127.0.0.1", .max_clients = 3};
  session_host_t *host = session_host_create(&config);
  REQUIRE((host) != nullptr);
  char frame[1945];
  size_t offset = 0;
  for (unsigned y = 0; y < 24; ++y) {
    memset(frame + offset, 'X', 80);
    offset += 80;
    frame[offset++] = 10;
  }
  frame[offset] = 0;
  REQUIRE((session_host_broadcast_frame(host, frame)) == (ERROR_INVALID_STATE));
  REQUIRE((session_host_send_frame(host, 123, frame)) == (ERROR_INVALID_STATE));
  REQUIRE((session_host_start(host)) == (ASCIICHAT_OK));
  REQUIRE((session_host_start(host)) == (ASCIICHAT_OK));
  broadcast_sink_t sinks[2] = {0};
  acip_transport_t transports[2]{};
  uint32_t ids[2];
  const acip_transport_methods_t methods = {.send = broadcast_send};
  for (unsigned i = 0; i < 2; ++i) {
    transports[i].methods = &methods;
    transports[i].impl_data = &sinks[i];
    ids[i] = session_host_add_client(host, &transports[i],
                                     ACIP_TRANSPORT_BORROWED, "local", 0);
    REQUIRE((ids[i]) != (0));
  }
  uint32_t local = session_host_add_memory_participant(host);
  REQUIRE((local) != (0));
  REQUIRE((session_host_broadcast_frame(host, frame)) == (ASCIICHAT_OK));
  REQUIRE((sinks[0].frames) == (1));
  REQUIRE((sinks[1].frames) == (1));
  REQUIRE(std::strcmp((sinks[0].text), (frame)) == 0);
  REQUIRE((session_host_send_frame(host, ids[1], frame)) == (ASCIICHAT_OK));
  REQUIRE((sinks[0].frames) == (1));
  REQUIRE((sinks[1].frames) == (2));
  sinks[0].fail = true;
  REQUIRE((session_host_broadcast_frame(host, frame)) == (ERROR_NETWORK));
  REQUIRE((sinks[1].frames) == (3));
  REQUIRE((session_host_get_client_count(host)) == (3));
  REQUIRE((session_host_send_frame(host, local, frame)) ==
          (ERROR_INVALID_STATE));
  REQUIRE((session_host_send_frame(host, UINT32_MAX, frame)) ==
          (ERROR_NOT_FOUND));
  sinks[0].fail = false;
  REQUIRE((session_host_send_frame(host, ids[0], frame)) == (ASCIICHAT_OK));
  REQUIRE((sinks[0].frames) == (2));
  REQUIRE((session_host_destroy(host)) == (ASCIICHAT_OK));
  socket_cleanup();
}
TEST_CASE("host_render/"
          "rejected_transport_replacement_and_missing_members_leave_existing_"
          "client_intact",
          "[host_render] [contract]") {
  session_host_config_t config = {.max_clients = 1};
  session_host_t *host = session_host_create(&config);
  REQUIRE((host) != nullptr);
  const acip_transport_methods_t methods = {.send = accept_send};
  acip_transport_t transport = {.methods = &methods};
  uint32_t id = session_host_add_client(host, &transport,
                                        ACIP_TRANSPORT_BORROWED, "local", 0);
  REQUIRE((id) != (0));
  REQUIRE((session_host_set_client_transport(host, id, &transport,
                                             (acip_transport_ownership_t)99)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((session_host_get_client_transport(host, id)) == (&transport));
  REQUIRE(session_host_client_has_transport(host, id));
  REQUIRE((session_host_set_client_transport(host, UINT32_MAX, &transport,
                                             ACIP_TRANSPORT_BORROWED)) ==
          (ERROR_NOT_FOUND));
  REQUIRE((session_host_get_client_transport(host, UINT32_MAX)) == nullptr);
  REQUIRE(!(session_host_client_has_transport(host, UINT32_MAX)));
  REQUIRE((session_host_remove_client(host, UINT32_MAX)) == (ERROR_NOT_FOUND));
  REQUIRE((session_host_get_client_count(host)) == (1));
  REQUIRE((session_host_add_memory_participant(host)) == (0));
  REQUIRE((session_host_add_client(host, &transport, ACIP_TRANSPORT_BORROWED,
                                   "full", 0)) == (0));
  REQUIRE((session_host_destroy(host)) == (ASCIICHAT_OK));
}

TEST_CASE_METHOD(
    HostRenderFixture,
    "host_render/"
    "native_display_backend_renders_borrowed_source_and_can_be_detached",
    "[host_render] [contract]") {
  REQUIRE((options_set_int("width", 40)) == (ASCIICHAT_OK));
  REQUIRE((options_set_int("height", 12)) == (ASCIICHAT_OK));
  REQUIRE((options_set_bool("palette_explicit", true)) == (ASCIICHAT_OK));
  FILE *output = platform_tmpfile();
  REQUIRE((output) != nullptr);
  int saved = platform_dup(1);
  REQUIRE((saved) >= (0));
  REQUIRE((platform_dup2(fileno(output), 1)) == (ASCIICHAT_OK));
  session_display_config_t display_config = {.snapshot_mode = true,
                                             .color_mode = TERM_COLOR_NONE,
                                             .palette_type = PALETTE_CUSTOM,
                                             .custom_palette = "XX"};
  session_display_ctx_t *display = session_display_create(&display_config);
  REQUIRE((display) != nullptr);
  session_host_config_t config = {.max_clients = 1};
  session_host_t *host = session_host_create(&config);
  REQUIRE((host) != nullptr);
  uint32_t id = session_host_add_memory_participant(host);
  REQUIRE((id) != (0));
  image_t *image = image_new(8, 4);
  REQUIRE((image) != nullptr);
  memset(image->pixels, 120, 8 * 4 * sizeof(rgb_pixel_t));
  REQUIRE((session_host_inject_frame(host, id, image)) == (ASCIICHAT_OK));
  REQUIRE((session_host_set_display(host, display)) == (ASCIICHAT_OK));
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  fflush(stdout);
  fflush(output);
  REQUIRE((fseek(output, 0, SEEK_END)) == (0));
  long first = ftell(output);
  REQUIRE((first) > (0));
  char *captured = SAFE_MALLOC((size_t)first + 1, char *);
  REQUIRE((captured) != nullptr);
  rewind(output);
  REQUIRE((fread(captured, 1, (size_t)first, output)) == ((size_t)first));
  captured[first] = '\0';
  check_palette(captured, "X");
  SAFE_FREE(captured);
  REQUIRE((fseek(output, 0, SEEK_END)) == (0));
  REQUIRE((session_host_set_display(host, NULL)) == (ASCIICHAT_OK));
  REQUIRE((render_tick(host)) == (ASCIICHAT_OK));
  fflush(output);
  REQUIRE((ftell(output)) == (first));
  REQUIRE((session_host_destroy(host)) == (ASCIICHAT_OK));
  REQUIRE((session_display_get_palette_chars(display)) != nullptr);
  session_display_destroy(display);
  image_destroy(image);
  REQUIRE((platform_dup2(saved, 1)) == (ASCIICHAT_OK));
  platform_close(saved);
  fclose(output);
}

TEST_CASE("host_render/decodes_and_renders_compressed_discovery_uploads",
          "[host_render] [contract]") {
  setup();
  session_host_config_t config = {.max_clients = 1};
  session_host_t *host = session_host_create(&config);
  REQUIRE(host);
  const uint32_t source = session_host_add_memory_participant(host);
  REQUIRE(source);
  display_t display = {
      .config = {.width = 40,
                 .height = 12,
                 .caps = {.color_level = TERM_COLOR_NONE,
                          .render_mode = RENDER_MODE_FOREGROUND},
                 .palette = get_builtin_palette(PALETTE_STANDARD)->chars}};
  session_host_render_target_t target = {.get_config = display_config,
                                         .render_frame = display_frame,
                                         .context = &display};
  REQUIRE((session_host_set_render_target(host, &target)) == (ASCIICHAT_OK));
  REQUIRE((session_host_receive_packet(host, source, PACKET_TYPE_STREAM_START,
                                       nullptr, 0)) == (ASCIICHAT_OK));

  // Annex B keyframes of the same black-and-white 64x32 checkerboard.
  // The first five bytes are the ACIP keyframe flag, width, and height.
  static const uint8_t hevcFrame[] = {
      0x01, 0x00, 0x40, 0x00, 0x20, 0x00, 0x00, 0x00, 0x01, 0x40, 0x01, 0x0c,
      0x01, 0xff, 0xff, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0x90, 0x00, 0x00,
      0x03, 0x00, 0x00, 0x03, 0x00, 0x1e, 0xba, 0x02, 0x40, 0x00, 0x00, 0x00,
      0x01, 0x42, 0x01, 0x01, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0x90, 0x00,
      0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x1e, 0xa0, 0x20, 0x82, 0x16, 0x5b,
      0xa4, 0xa4, 0xc2, 0xe6, 0x80, 0x80, 0x00, 0x00, 0x03, 0x00, 0x80, 0x00,
      0x00, 0x0c, 0x84, 0x00, 0x00, 0x00, 0x01, 0x44, 0x01, 0xc0, 0x71, 0x81,
      0x12, 0x00, 0x00, 0x01, 0x28, 0x01, 0xad, 0xe0, 0x6d, 0xf2, 0x17, 0x8f,
      0x10, 0x9f, 0xab, 0xff, 0x37, 0xce, 0x6f, 0xea, 0xff, 0xef, 0xfc, 0x14,
      0x5a, 0x27, 0x57, 0x4a, 0x86};
  static const uint8_t h264Frame[] = {
      0x01, 0x00, 0x40, 0x00, 0x20, 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xc0,
      0x0a, 0xda, 0x11, 0x68, 0x40, 0x00, 0x00, 0x03, 0x00, 0x40, 0x00, 0x00,
      0x0c, 0xa3, 0xc4, 0x89, 0xa8, 0x00, 0x00, 0x00, 0x01, 0x68, 0xce, 0x0f,
      0xc8, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x3a, 0x26, 0x28, 0x00, 0x08,
      0xf6, 0x49, 0xc9, 0x8a, 0x00, 0x02, 0x82, 0xb2, 0x75, 0x8a, 0x00, 0x02,
      0x82, 0xb7, 0xc2, 0x38, 0x00, 0x5e, 0x1e, 0x28, 0x1f, 0x30, 0x5e, 0x57,
      0xc8, 0xbb, 0x70, 0x00, 0x12, 0x48, 0x80, 0xe2, 0x7c, 0x1c, 0x4f, 0x83,
      0x89, 0xf1, 0xc4, 0xf8, 0x38, 0x9f, 0x07, 0x13, 0xe3, 0x89, 0xfc, 0x1c,
      0x4f, 0x8e, 0x27, 0xc1, 0xc4, 0xff, 0xf7, 0x9a, 0x90};
  const auto quadrants = [](const char *frame) {
    char *expanded = ansi_expand_rle(frame, strlen(frame));
    REQUIRE(expanded);
    std::istringstream rows(expanded);
    SAFE_FREE(expanded);
    std::string row;
    std::array<char, 4> samples{};
    for (int y = 0; y <= 9; ++y) {
      REQUIRE(static_cast<bool>(std::getline(rows, row)));
      if (y == 3 || y == 9) {
        row.resize(40, ' ');
        size_t index = y == 3 ? 0 : 2;
        samples[index] = row[10];
        samples[index + 1] = row[30];
      }
    }
    return samples;
  };
  const image_frame_packet_t raw_header = {
      .width = HOST_TO_NET_U32(64),
      .height = HOST_TO_NET_U32(32),
      .pixel_format = HOST_TO_NET_U32(PIXEL_FORMAT_RGB)};
  std::array<uint8_t, sizeof(raw_header) + 64 * 32 * 3> blank{};
  memcpy(blank.data(), &raw_header, sizeof(raw_header));
  std::array<char, 4> reference{};
  for (const auto type :
       {PACKET_TYPE_IMAGE_FRAME_H265, PACKET_TYPE_IMAGE_FRAME_H264,
        PACKET_TYPE_IMAGE_FRAME_H265}) {
    CAPTURE(type);
    // Clear the existing image without resetting the codec under test.
    REQUIRE(session_host_receive_packet(host, source, PACKET_TYPE_IMAGE_FRAME,
                                        blank.data(),
                                        blank.size()) == ASCIICHAT_OK);
    const bool hevc = type == PACKET_TYPE_IMAGE_FRAME_H265;
    REQUIRE(session_host_receive_packet(
                host, source, type, hevc ? hevcFrame : h264Frame,
                hevc ? sizeof(hevcFrame) : sizeof(h264Frame)) == ASCIICHAT_OK);
    REQUIRE(render_tick(host) == ASCIICHAT_OK);
    REQUIRE(display.sink.frame);
    INFO("Rendered frame:\n" << display.sink.frame);
    const auto samples = quadrants(display.sink.frame);
    CHECK(samples[0] == samples[3]);
    CHECK(samples[1] == samples[2]);
    CHECK(samples[0] != samples[1]);
    if (display.sink.frames == 1)
      reference = samples;
    else
      CHECK(samples == reference);
  }
  CHECK(display.sink.frames == 3);
  SAFE_FREE(display.sink.frame);
  REQUIRE((session_host_destroy(host)) == (ASCIICHAT_OK));
  teardown();
}

TEST_CASE("host_render/large_video_frames_grow_only_the_back_buffer",
          "[host_render] [contract]") {
  video_frame_buffer_t *buffer = video_frame_buffer_create("large-video");
  REQUIRE(buffer);
  const size_t initial = buffer_capacity(buffer->front_buffer->data);
  const size_t frame_size = (size_t)3840 * 2160 * 3 + 2 * sizeof(uint32_t);
  REQUIRE(initial < frame_size);
  video_frame_t *frame = video_frame_begin_write_sized(buffer, frame_size);
  REQUIRE(frame);
  CHECK(buffer_capacity(frame->data) >= frame_size);
  CHECK(buffer_capacity(buffer->front_buffer->data) == initial);
  frame->size = frame_size;
  video_frame_commit(buffer);

  CHECK_FALSE(video_frame_begin_write_sized(
      buffer, (size_t)VIDEO_FRAME_BUFFER_MAX_SIZE + 1));
  CLEAR_ERRNO();
  REQUIRE(video_frame_peek_latest(buffer) == frame);
  CHECK(frame->size == frame_size);
  CHECK(buffer_capacity(buffer->back_buffer->data) == initial);
  video_frame_buffer_destroy(buffer);
}
