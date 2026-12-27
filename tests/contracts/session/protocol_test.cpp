#include "session/frame_validation.h"
#include "session/participant.h"
#include "session/protocol.h"
#include <algorithm>
#include <array>
#include <ascii-chat/audio/limits.h>
#include <ascii-chat/common.h>
#include <ascii-chat/network/acip/backpressure.h>
#include <ascii-chat/network/acip/send.h>
#include <ascii-chat/network/acip/server.h>
#include <ascii-chat/network/compression.h>
#include <ascii-chat/network/crc32.h>
#include <ascii-chat/util/endian.h>
#include <atomic>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <options/options.h>
#include <options/rcu.h>
#include <string.h>
#include <string>
#include <thread>
#include <vector>

typedef struct {
  size_t frames, samples, decodes, pongs, controls;
  bool fail_audio, expect_mono_expansion;
} sink_t;

static asciichat_error_t frame(const ascii_frame_packet_t *header,
                               const char *text, void *context) {
  sink_t *sink = static_cast<sink_t *>(context);
  REQUIRE((header->width == 4 && header->height == 1));
  REQUIRE((strcmp(text, "abcd")) == (0));
  sink->frames++;
  return ASCIICHAT_OK;
}

static asciichat_error_t redirected_frame(const ascii_frame_packet_t *header,
                                          const char *text, void *context) {
  REQUIRE((header->width) == (110));
  REQUIRE((header->height) == (70));
  REQUIRE((strlen(text)) == (70 * 111));
  ((sink_t *)context)->frames++;
  return ASCIICHAT_OK;
}

static asciichat_error_t samples(const float *data, size_t count,
                                 void *context) {
  sink_t *sink = static_cast<sink_t *>(context);
  if (sink->fail_audio)
    return SET_ERRNO(ERROR_AUDIO, "Injected playback failure");
  if (sink->expect_mono_expansion) {
    REQUIRE((count) == (2 * AUDIO_CHANNELS));
    for (size_t i = 0; i < count; ++i)
      REQUIRE((data[i]) ==
              Catch::Approx(i / AUDIO_CHANNELS == 0 ? 1.0f : -1.0f));
  } else {
    REQUIRE((count == 2 && data[0] > 0.99f && data[1] < -0.99f));
  }
  sink->samples += count;
  return ASCIICHAT_OK;
}

static asciichat_error_t decode(const void *data, size_t length, float *out,
                                size_t capacity, size_t *count, void *context) {
  sink_t *sink = static_cast<sink_t *>(context);
  REQUIRE((length == 1 && *(const uint8_t *)data == 42 && capacity >= 2));
  out[0] = 1.0f;
  out[1] = -1.0f;
  *count = 2;
  sink->decodes++;
  return ASCIICHAT_OK;
}

static void pong(void *context) { ((sink_t *)context)->controls++; }

static asciichat_error_t send_vectors(acip_transport_t *transport,
                                      const socket_buffer_t *buffers,
                                      size_t count) {
  REQUIRE((count == 2 && buffers[0].len == sizeof(packet_header_t)));
  packet_header_t header;
  memcpy(&header, buffers[0].data, sizeof(header));
  REQUIRE((NET_TO_HOST_U16(header.type) == PACKET_TYPE_PONG &&
           NET_TO_HOST_U32(header.length) == 0));
  ((sink_t *)transport->impl_data)->pongs++;
  return ASCIICHAT_OK;
}

typedef struct {
  unsigned calls;
  bool fail;
  options_t values;
} dimensions_sink_t;
static asciichat_error_t send_dimensions(const options_t *values,
                                         uint32_t request, void *context) {
  (void)request;
  dimensions_sink_t *sink = static_cast<dimensions_sink_t *>(context);
  sink->calls++;
  sink->values = *values;
  return sink->fail ? ERROR_NETWORK : ASCIICHAT_OK;
}
static void test_dimensions(void) {
  REQUIRE((options_state_init()) == (ASCIICHAT_OK));
  REQUIRE((options_set_int("width", 80)) == (ASCIICHAT_OK));
  REQUIRE((options_set_int("height", 24)) == (ASCIICHAT_OK));
  uint64_t revisions[2] = {UINT64_MAX, UINT64_MAX};
  terminal_size_t client = {0}, discovery = {};
  dimensions_sink_t sinks[2] = {};
  REQUIRE((session_protocol_update_settings(&client, &revisions[0],
                                            send_dimensions, &sinks[0])) ==
          (ASCIICHAT_OK));
  REQUIRE((session_protocol_update_settings(&discovery, &revisions[1],
                                            send_dimensions, &sinks[1])) ==
          (ASCIICHAT_OK));
  REQUIRE((sinks[0].calls == 1 && sinks[1].calls == 1));
  REQUIRE((sinks[1].values.width == 80 && sinks[1].values.height == 24));
  REQUIRE((session_protocol_update_settings(&client, &revisions[0],
                                            send_dimensions, &sinks[0])) ==
          (ASCIICHAT_OK));
  REQUIRE((sinks[0].calls) == (1));
  REQUIRE((options_set_int("width", 100)) == (ASCIICHAT_OK));
  sinks[0].fail = true;
  REQUIRE((session_protocol_update_settings(&client, &revisions[0],
                                            send_dimensions, &sinks[0])) ==
          (ERROR_NETWORK));
  REQUIRE((client.cols) == (80));
  REQUIRE((session_protocol_update_settings(&discovery, &revisions[1],
                                            send_dimensions, &sinks[1])) ==
          (ASCIICHAT_OK));
  REQUIRE((discovery.cols == 100 && client.cols == 80));
  REQUIRE((sinks[1].values.width == 100 && sinks[1].values.height == 24));
  sinks[0].fail = false;
  REQUIRE((session_protocol_update_settings(&client, &revisions[0],
                                            send_dimensions, &sinks[0])) ==
          (ASCIICHAT_OK));
  REQUIRE((client.cols == 100 && sinks[0].calls == 3));
  options_state_destroy();
}

static void test_initial_renderer_capabilities(void) {
  REQUIRE(options_state_init() == ASCIICHAT_OK);
  REQUIRE(options_set_int("renderer", ASCII_RENDERER_GLYPH) == ASCIICHAT_OK);
  REQUIRE(options_set_bool("stabilize", true) == ASCIICHAT_OK);
  terminal_capabilities_packet_t packet;
  session_protocol_build_capabilities(80, 24, &packet);
  acip_render_settings_t remote = {};
  REQUIRE(acip_render_settings_capabilities(&remote, &packet) == ASCIICHAT_OK);
  REQUIRE(remote.caps.text_renderer == ASCII_RENDERER_GLYPH);
  REQUIRE(remote.caps.stabilize);
  REQUIRE(!remote.caps.palette_explicit);
  REQUIRE(std::strcmp(remote.palette,
                      " !\"#$%&'()*+,-./"
                      "0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ["
                      "\\]^_`abcdefghijklmnopqrstuvwxyz{|}~") == 0);
  options_state_destroy();
}

typedef struct {
  acip_render_settings_t host;
  uint8_t reply[ACIP_SETTINGS_MAX_SIZE];
  size_t reply_length;
  unsigned callbacks;
  bool fail_send;
} settings_roundtrip_t;

static bool mock_transport_is_connected(acip_transport_t *transport) {
  (void)transport;
  return true;
}

static asciichat_error_t settings_send(acip_transport_t *transport,
                                       const socket_buffer_t *buffers,
                                       size_t count) {
  auto *test = static_cast<settings_roundtrip_t *>(transport->impl_data);
  if (test->fail_send)
    return ERROR_NETWORK;
  REQUIRE((count) == (2));
  packet_header_t packet;
  memcpy(&packet, buffers[0].data, sizeof(packet));
  REQUIRE((NET_TO_HOST_U16(packet.type)) == (PACKET_TYPE_ACIP_SETTINGS_SYNC));
  return acip_settings_request(&test->host, buffers[1].data, buffers[1].len,
                               test->reply, sizeof(test->reply),
                               &test->reply_length);
}

static void settings_changed(session_participant_t *participant,
                             const session_settings_t *effective,
                             void *context) {
  settings_roundtrip_t *test = static_cast<settings_roundtrip_t *>(context);
  session_settings_t readback;
  // Calling a reader from the callback verifies that notifications run
  // unlocked.
  REQUIRE((session_participant_get_settings(participant, &readback)) ==
          (ASCIICHAT_OK));
  REQUIRE((readback.version == effective->version &&
           readback.width == effective->width));
  test->callbacks++;
}

static void test_participant_settings(void) {
  settings_roundtrip_t test = {};
  const acip_transport_methods_t methods = {
      .sendv = settings_send, .is_connected = mock_transport_is_connected};
  acip_transport_t transport = {.methods = &methods, .impl_data = &test};
  session_participant_config_t config = {.address = "127.0.0.1",
                                         .port = 1,
                                         .callbacks.on_settings_changed =
                                             settings_changed,
                                         .user_data = &test};
  session_participant_t *participant = session_participant_create(&config);
  REQUIRE(participant);
  session_settings_t requested = {.width = 80,
                                  .height = 24,
                                  .color_mode = TERM_COLOR_TRUECOLOR,
                                  .palette_type = PALETTE_STANDARD,
                                  .fps = 30};
  REQUIRE((session_participant_request_settings(participant, &requested)) ==
          (ERROR_INVALID_STATE));
  CLEAR_ERRNO();
  REQUIRE((session_participant_set_transport(participant, &transport,
                                             ACIP_TRANSPORT_BORROWED)) ==
          (ASCIICHAT_OK));
  REQUIRE((session_participant_request_settings(participant, &requested)) ==
          (ASCIICHAT_OK));
  REQUIRE((test.host.width == 80 && test.callbacks == 0));
  test.fail_send = true;
  REQUIRE((session_participant_request_settings(participant, &requested)) ==
          (ERROR_NETWORK));
  test.fail_send = false;
  REQUIRE((session_participant_receive_settings(
              participant, test.reply, test.reply_length)) == (ASCIICHAT_OK));
  REQUIRE((test.callbacks) == (1));
  requested.width = 55;
  requested.palette_type = PALETTE_CUSTOM;
  SAFE_STRNCPY(requested.palette_custom, " .+#",
               sizeof(requested.palette_custom));
  REQUIRE((session_participant_request_settings(participant, &requested)) ==
          (ASCIICHAT_OK));
  REQUIRE((session_participant_receive_settings(
              participant, test.reply, test.reply_length)) == (ASCIICHAT_OK));
  REQUIRE((test.host.width == 55 && test.callbacks == 2 &&
           !strcmp(test.host.palette, " .+#")));
  REQUIRE((session_participant_set_transport(
              participant, NULL, ACIP_TRANSPORT_BORROWED)) == (ASCIICHAT_OK));
  memset(&test.host, 0, sizeof(test.host));
  REQUIRE((session_participant_set_transport(participant, &transport,
                                             ACIP_TRANSPORT_BORROWED)) ==
          (ASCIICHAT_OK));
  requested.width = 70;
  REQUIRE((session_participant_request_settings(participant, &requested)) ==
          (ASCIICHAT_OK));
  REQUIRE((session_participant_receive_settings(
              participant, test.reply, test.reply_length)) == (ASCIICHAT_OK));
  REQUIRE((test.callbacks == 3 && test.host.width == 70));
  REQUIRE((session_participant_set_transport(
              participant, NULL, ACIP_TRANSPORT_BORROWED)) == (ASCIICHAT_OK));
  session_participant_destroy(participant);

  // The public initializer supplies AUTO; callers can submit it unchanged.
  REQUIRE((options_state_init()) == (ASCIICHAT_OK));
  participant = session_participant_create(&config);
  REQUIRE(participant);
  session_settings_init(&requested);
  REQUIRE((requested.color_mode) == (TERM_COLOR_AUTO));
  REQUIRE((requested.fps) == (0));
  terminal_capabilities_t caps =
      detect_terminal_capabilities(options_terminal_settings());
  int expected_color =
      caps.detection_reliable ? caps.color_level : TERM_COLOR_NONE;
  memset(&test.host, 0, sizeof(test.host));
  REQUIRE((session_participant_set_transport(participant, &transport,
                                             ACIP_TRANSPORT_BORROWED)) ==
          (ASCIICHAT_OK));
  asciichat_error_t request_result =
      session_participant_request_settings(participant, &requested);
  REQUIRE((request_result) == (ASCIICHAT_OK));
  REQUIRE((requested.color_mode) == (TERM_COLOR_AUTO));
  REQUIRE((requested.fps) == (0));
  REQUIRE((test.host.caps.desired_fps) == (DEFAULT_MAX_FPS));
  REQUIRE((test.host.caps.color_level) == (expected_color));
  REQUIRE((session_participant_receive_settings(
              participant, test.reply, test.reply_length)) == (ASCIICHAT_OK));
  session_settings_t effective;
  REQUIRE((session_participant_get_settings(participant, &effective)) ==
          (ASCIICHAT_OK));
  REQUIRE((effective.color_mode == expected_color && effective.fps == 60 &&
           test.callbacks == 4));
  REQUIRE((session_participant_set_transport(
              participant, NULL, ACIP_TRANSPORT_BORROWED)) == (ASCIICHAT_OK));
  session_participant_destroy(participant);
  options_state_destroy();
}

static void test_rendered_frame_validation(void) {
  REQUIRE((session_frame_validate(" ", 1, 0, 1)) == (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();
  REQUIRE((session_frame_validate(" ", 1, 16384, 16384)) ==
          (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();
  REQUIRE((session_frame_validate(" ", (size_t)FRAME_RENDER_MAX_BYTES + 1, 1,
                                  1)) == (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();
  struct {
    const char *text;
    uint32_t width, height;
  } valid[] = {
      {"    ", 4, 1},
      {"    \r\n    ", 4, 2},
      {"abcd\n", 4, 1},
      {"\033[38;2;0;255;128mabcd\033[0m", 4, 1},
      {"\033[48;5;255m \033[3b\033[m", 4, 1},
      {"\033[H\033[97;40mabcd\033[0m", 4, 1},
      {"界é ", 4, 1},
      {"e\xcc\x81\xcc\x80"
       "abc",
       4, 1},
      {"▀▄█ ", 4, 1},
      {"zzzz\n____\n|+|+", 4, 3},
  };
  for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i)
    REQUIRE((session_frame_validate(valid[i].text, strlen(valid[i].text),
                                    valid[i].width, valid[i].height)) ==
            (ASCIICHAT_OK));
  const char *invalid[] = {
      "abc",
      "abcde",
      "abcd\nabc",
      "abcd\nabcd",
      "abcd\n\n",
      "abcd\r",
      "abc\tabcd",
      "abc\a",
      "abc\033",
      "abc\033[",
      "abc\033[31",
      "abc\033]52;c;SGVsbG8=\a",
      "abc\033]0;title\a",
      "abc\033[6n",
      "abc\033[?25l",
      "abc\033Ppayload\033\\",
      "abc\033_Ga=T;AAAA\033\\",
      "abc\033[999999999999999999999b",
      "a\033[4b",
      "\033[4b",
      "abc\033[38;2;256;0;0md",
      "abc\033[38;5md",
      "abc\033[1;2;3;4;5;6;7;8;9;0;0;0;0;0;0;0;0md",
      "\033[8mabcd",
      "\033[31mabcd",
      "abc\033[2Jd",
      "abc\033[2;2Hd",
      "abc\xc0\xaf",
      "abc\xed\xa0\x80",
      "abc\xf4\x90\x80\x80",
      "abc\xe2\x82",
      "abc\xc2\x9b",
      ("\xcc\x81"
       "abcd"),
      "abc界",
  };
  for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
    REQUIRE((session_frame_validate(invalid[i], strlen(invalid[i]), 4, 1)) ==
            (ERROR_INVALID_FRAME));
    CLEAR_ERRNO();
  }
  const char embedded[] = {'a', 'b', 'c', 'd', 0, 'x'};
  REQUIRE((session_frame_validate(embedded, sizeof(embedded), 4, 1)) ==
          (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();
  // Every possible truncation of a color token and UTF-8 token is rejected;
  // buffers have no accessible NUL terminator requirement.
  const char *tokens[] = {"\033[38;2;255;0;128m", "界"};
  for (size_t t = 0; t < 2; ++t)
    for (size_t n = 1; n < strlen(tokens[t]); ++n) {
      char *bytes = SAFE_MALLOC(n + 4, char *);
      memcpy(bytes, "abcd", 4);
      memcpy(bytes + 4, tokens[t], n);
      REQUIRE((session_frame_validate(bytes, n + 4, 4, 1)) ==
              (ERROR_INVALID_FRAME));
      SAFE_FREE(bytes);
      CLEAR_ERRNO();
    }
  acip_render_settings_t rendering = {
      .revision = 2, .caps.render_mode = RENDER_MODE_FOREGROUND};
  SAFE_STRNCPY(rendering.palette, "é界e\xcc\x81", sizeof(rendering.palette));
  REQUIRE((session_frame_validate_contract("界é ", strlen("界é "), 4, 1,
                                           &rendering, 0)) == (ASCIICHAT_OK));
  REQUIRE((session_frame_validate_contract("    ", 4, 4, 1, &rendering, 0)) ==
          (ASCIICHAT_OK));
  REQUIRE((session_frame_validate_contract("XXXX", 4, 4, 1, &rendering, 0)) ==
          (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();
  rendering.caps.render_mode = RENDER_MODE_HALF_BLOCK;
  REQUIRE((session_frame_validate_contract("▀▄█ ", strlen("▀▄█ "), 4, 1,
                                           &rendering, 0)) == (ASCIICHAT_OK));
  REQUIRE((session_frame_validate_contract("░▒▓█", strlen("░▒▓█"), 4, 1,
                                           &rendering, 0)) == (ASCIICHAT_OK));
  rendering.caps.render_mode = RENDER_MODE_BACKGROUND;
  REQUIRE((session_frame_validate_contract("    ", 4, 4, 1, &rendering, 0)) ==
          (ASCIICHAT_OK));
  REQUIRE((session_frame_validate_contract("abcd", 4, 4, 1, &rendering, 0)) ==
          (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();
  rendering.caps.render_mode = RENDER_MODE_FOREGROUND;
  SAFE_STRNCPY(rendering.palette, ".", sizeof(rendering.palette));
  REQUIRE((session_frame_validate_contract(",,,,", 4, 4, 1, &rendering,
                                           FRAME_RENDER_CONTRACT_RAIN)) ==
          (ASCIICHAT_OK));
  REQUIRE((session_frame_validate_contract("|_+ ", 4, 4, 1, &rendering,
                                           FRAME_RENDER_CONTRACT_GRID)) ==
          (ASCIICHAT_OK));
  uint8_t metadata[FRAME_RENDER_CONTRACT_MAX];
  size_t metadata_size, consumed;
  uint32_t effects;
  acip_render_settings_t decoded;
  REQUIRE((frame_render_contract_encode(&rendering, 0, metadata,
                                        &metadata_size)) == (ASCIICHAT_OK));
  REQUIRE((frame_render_contract_decode(metadata, metadata_size, &decoded,
                                        &effects, &consumed)) ==
          (ASCIICHAT_OK));
  REQUIRE((consumed == metadata_size && decoded.revision == 2 &&
           !strcmp(decoded.palette, ".")));
  for (size_t n = 0; n < metadata_size; ++n) {
    REQUIRE((frame_render_contract_decode(metadata, n, &decoded, &effects,
                                          &consumed)) == (ERROR_INVALID_FRAME));
    CLEAR_ERRNO();
  }
  metadata[3] = 2;
  REQUIRE((frame_render_contract_decode(metadata, metadata_size, &decoded,
                                        &effects, &consumed)) ==
          (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();
  // Explicit wire contract is attached to the frame, not whichever settings
  // happen to be current when a queued frame is received.
  SAFE_STRNCPY(rendering.palette, "abcd", sizeof(rendering.palette));
  rendering.revision = 1;
  REQUIRE((frame_render_contract_encode(&rendering, 0, metadata,
                                        &metadata_size)) == (ASCIICHAT_OK));
  uint8_t packet[sizeof(ascii_frame_packet_t) + FRAME_RENDER_CONTRACT_MAX + 4];
  ascii_frame_packet_t wire_header = {
      .width = HOST_TO_NET_U32(4),
      .height = HOST_TO_NET_U32(1),
      .original_size = HOST_TO_NET_U32(4),
      .checksum = HOST_TO_NET_U32(asciichat_crc32("abcd", 4)),
      .flags = HOST_TO_NET_U32(FRAME_FLAG_RENDER_CONTRACT)};
  memcpy(packet, &wire_header, sizeof(wire_header));
  memcpy(packet + sizeof(wire_header), metadata, metadata_size);
  memcpy(packet + sizeof(wire_header) + metadata_size, "abcd", 4);
  sink_t sink = {};
  session_protocol_t protocol;
  acip_transport_t transport = {};
  session_protocol_init(
      &protocol, &transport,
      (session_protocol_media_t){.on_frame = frame, .context = &sink},
      (acip_client_callbacks_t){0});
  protocol.settings_revision =
      2; // A later ACK need not invalidate a queued older frame.
  asciichat_error_t dispatch_result =
      session_protocol_dispatch(&protocol, PACKET_TYPE_ASCII_FRAME, packet,
                                sizeof(wire_header) + metadata_size + 4);
  asciichat_error_context_t dispatch_error = {};
  errno_has(&dispatch_error);
  REQUIRE((dispatch_result) == (ASCIICHAT_OK));
  REQUIRE((sink.frames) == (1));
  packet[sizeof(wire_header) + FRAME_RENDER_CONTRACT_HEADER] = 'X';
  REQUIRE((session_protocol_dispatch(&protocol, PACKET_TYPE_ASCII_FRAME, packet,
                                     sizeof(wire_header) + metadata_size +
                                         4)) == (ERROR_INVALID_FRAME));
  REQUIRE((sink.frames) == (1));
  CLEAR_ERRNO();
  packet[sizeof(wire_header) + FRAME_RENDER_CONTRACT_HEADER] = 'a';
  REQUIRE((session_protocol_dispatch(&protocol, PACKET_TYPE_ASCII_FRAME, packet,
                                     sizeof(wire_header) + metadata_size +
                                         3)) == (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();
  packet[sizeof(wire_header) + 3] =
      9; // Schema, never reinterpret as text/legacy.
  REQUIRE((session_protocol_dispatch(&protocol, PACKET_TYPE_ASCII_FRAME, packet,
                                     sizeof(wire_header) + metadata_size +
                                         4)) == (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();
  packet[sizeof(wire_header) + 3] = 1;
  REQUIRE((session_protocol_dispatch(&protocol, PACKET_TYPE_ASCII_FRAME, packet,
                                     sizeof(wire_header) + metadata_size +
                                         4)) == (ASCIICHAT_OK));
  REQUIRE((sink.frames) == (2));
  // Deterministic arbitrary-byte corpus. Neither rejection nor a subsequent
  // valid frame may poison parser state; no content is emitted by validation.
  uint32_t random = 253;
  for (size_t n = 1; n <= 128; ++n) {
    char bytes[128];
    for (size_t i = 0; i < n; ++i) {
      random = (uint32_t)((uint64_t)random * 1664525u + 1013904223u);
      bytes[i] = (char)(random >> 24);
    }
    asciichat_error_t result = session_frame_validate(bytes, n, 4, 1);
    REQUIRE((result == ASCIICHAT_OK || result == ERROR_INVALID_FRAME));
    CLEAR_ERRNO();
    REQUIRE((session_frame_validate("    ", 4, 4, 1)) == (ASCIICHAT_OK));
  }
}

extern "C" void test_session_protocol(void) {
  test_rendered_frame_validation();
  test_dimensions();
  test_initial_renderer_capabilities();
  test_participant_settings();
  sink_t sinks[2] = {};
  sinks[0].expect_mono_expansion = true;
  const acip_transport_methods_t methods = {.sendv = send_vectors};
  acip_transport_t transports[2] = {
      {.methods = &methods, .impl_data = &sinks[0]},
      {.methods = &methods, .impl_data = &sinks[1]}};
  session_protocol_t protocols[2];
  buffer_workspace_t ascii_workspace = {};
  for (int i = 0; i < 2; i++) {
    session_protocol_init(
        &protocols[i], &transports[i],
        (session_protocol_media_t){.on_frame = frame,
                                   .on_samples = samples,
                                   .decode_opus = decode,
                                   .context = &sinks[i],
                                   .frame_workspace =
                                       i == 0 ? &ascii_workspace : NULL},
        (acip_client_callbacks_t){.on_pong = pong, .app_ctx = &sinks[i]});
  }
  uint8_t payload[256];
  ascii_frame_packet_t header = {
      .width = HOST_TO_NET_U32(4),
      .height = HOST_TO_NET_U32(1),
      .original_size = HOST_TO_NET_U32(4),
      .checksum = HOST_TO_NET_U32(asciichat_crc32("abcd", 4))};
  memcpy(payload, &header, sizeof(header));
  memcpy(payload + sizeof(header), "abcd", 4);
  REQUIRE((session_protocol_dispatch(&protocols[0], PACKET_TYPE_ASCII_FRAME,
                                     payload, sizeof(header) + 4)) ==
          (ASCIICHAT_OK));
  REQUIRE((sinks[0].frames == 1 && sinks[1].frames == 0));
  REQUIRE(
      (protocols[0].frames_received == 1 && protocols[1].frames_received == 0));
  // Even a checksum-valid hostile frame must never reach presentation. A
  // rejected frame does not commit snapshot/FPS/UI state or poison recovery.
  const char hostile[] = "a\033]52;c;AAAA\a";
  ascii_frame_packet_t hostile_header = header;
  hostile_header.original_size = HOST_TO_NET_U32(sizeof(hostile) - 1);
  hostile_header.checksum =
      HOST_TO_NET_U32(asciichat_crc32(hostile, sizeof(hostile) - 1));
  memcpy(payload, &hostile_header, sizeof(hostile_header));
  memcpy(payload + sizeof(hostile_header), hostile, sizeof(hostile) - 1);
  REQUIRE((session_protocol_dispatch(
              &protocols[0], PACKET_TYPE_ASCII_FRAME, payload,
              sizeof(hostile_header) + sizeof(hostile) - 1)) ==
          (ERROR_INVALID_FRAME));
  REQUIRE((sinks[0].frames) == (1));
  REQUIRE((protocols[0].frames_received) == (1));
  CLEAR_ERRNO();
  memcpy(payload, &header, sizeof(header));
  memcpy(payload + sizeof(header), "abcd", 4);
  // Resize/explicit-size change: a structurally valid old frame is skipped,
  // then accepted again once the viewport grows. The protocol stays usable.
  REQUIRE((options_state_init()) == (ASCIICHAT_OK));
  REQUIRE((options_set_int("width", 20)) == (ASCIICHAT_OK));
  REQUIRE((options_set_int("height", 10)) == (ASCIICHAT_OK));
  ascii_frame_packet_t wide = header;
  wide.width = HOST_TO_NET_U32(21);
  wide.original_size = HOST_TO_NET_U32(21);
  wide.checksum = HOST_TO_NET_U32(asciichat_crc32("                     ", 21));
  memcpy(payload, &wide, sizeof(wide));
  memset(payload + sizeof(wide), ' ', 21);
  protocols[0].media.terminal_output = true;
  REQUIRE((session_protocol_dispatch(&protocols[0], PACKET_TYPE_ASCII_FRAME,
                                     payload, sizeof(header) + 21)) ==
          (ASCIICHAT_OK));
  REQUIRE((sinks[0].frames) == (1));
  REQUIRE((protocols[0].frames_skipped_viewport) == (1));
  REQUIRE((options_set_int("width", 80)) == (ASCIICHAT_OK));
  memcpy(payload, &header, sizeof(header));
  memcpy(payload + sizeof(header), "abcd", 4);
  REQUIRE((session_protocol_dispatch(&protocols[0], PACKET_TYPE_ASCII_FRAME,
                                     payload, sizeof(header) + 4)) ==
          (ASCIICHAT_OK));
  REQUIRE((sinks[0].frames) == (2));
  // A redirected snapshot may exceed the controller's synthetic80x24 fallback.
  // Effective output dimensions still bound it; there is no physical viewport.
  REQUIRE((options_set_int("width", 110)) == (ASCIICHAT_OK));
  REQUIRE((options_set_int("height", 70)) == (ASCIICHAT_OK));
  const size_t large_length = 70 * 111;
  uint8_t *large = SAFE_MALLOC(sizeof(header) + large_length, uint8_t *);
  for (size_t row = 0; row < 70; ++row) {
    memset(large + sizeof(header) + row * 111, ' ', 110);
    large[sizeof(header) + row * 111 + 110] = '\n';
  }
  ascii_frame_packet_t large_header = {
      .width = HOST_TO_NET_U32(110),
      .height = HOST_TO_NET_U32(70),
      .original_size = HOST_TO_NET_U32(large_length),
      .checksum = HOST_TO_NET_U32(
          asciichat_crc32(large + sizeof(header), large_length))};
  memcpy(large, &large_header, sizeof(header));
  protocols[0].media.on_frame = redirected_frame;
  REQUIRE((session_protocol_dispatch(&protocols[0], PACKET_TYPE_ASCII_FRAME,
                                     large, sizeof(header) + large_length)) ==
          (ASCIICHAT_OK));
  REQUIRE((sinks[0].frames) == (3));
  REQUIRE((protocols[0].frames_skipped_viewport) == (1));
  SAFE_FREE(large);
  protocols[0].media.on_frame = frame;
  protocols[0].media.terminal_output = false;
  options_state_destroy();
  payload[sizeof(header)] ^= 1;
  REQUIRE((session_protocol_dispatch(&protocols[1], PACKET_TYPE_ASCII_FRAME,
                                     payload, sizeof(header) + 4)) ==
          (ERROR_INVALID_FRAME));
  REQUIRE((sinks[1].frames) == (0));
  CLEAR_ERRNO();
  void *encoded = NULL;
  size_t compressed = 0;
  REQUIRE((compress_data("abcd", 4, &encoded, &compressed, 1)) ==
          (ASCIICHAT_OK));
  REQUIRE(compressed <= sizeof(payload) - sizeof(header));
  memcpy(payload + sizeof(header), encoded, compressed);
  buffer_release(encoded);
  header.flags = HOST_TO_NET_U32(FRAME_FLAG_IS_COMPRESSED);
  header.compressed_size = HOST_TO_NET_U32((uint32_t)compressed);
  memcpy(payload, &header, sizeof(header));
  REQUIRE((session_protocol_dispatch(&protocols[1], PACKET_TYPE_ASCII_FRAME,
                                     payload, sizeof(header) + compressed)) ==
          (ASCIICHAT_OK));
  REQUIRE((sinks[1].frames) == (1));
  buffer_stats_t before, after;
  buffer_domain_stats(buffer_default_domain(), &before);
  for (unsigned i = 0; i < 100; ++i)
    REQUIRE((session_protocol_dispatch(&protocols[0], PACKET_TYPE_ASCII_FRAME,
                                       payload, sizeof(header) + compressed)) ==
            (ASCIICHAT_OK));
  buffer_domain_stats(buffer_default_domain(), &after);
  REQUIRE(
      (before.allocations == after.allocations && before.hits == after.hits));
  // A short successful zstd decode must fail before CRC reads stale workspace
  // bytes. Check both reusable and allocation fallback receive paths.
  header.original_size = HOST_TO_NET_U32(5);
  header.width = HOST_TO_NET_U32(5);
  memcpy(payload, &header, sizeof(header));
  for (unsigned i = 0; i < 2; ++i) {
    uint64_t received = protocols[i].frames_received;
    REQUIRE((session_protocol_dispatch(&protocols[i], PACKET_TYPE_ASCII_FRAME,
                                       payload, sizeof(header) + compressed)) ==
            (ERROR_COMPRESSION));
    REQUIRE((protocols[i].frames_received) == (received));
    CLEAR_ERRNO();
  }
  header.original_size = HOST_TO_NET_U32(4);
  header.width = HOST_TO_NET_U32(4);
  memcpy(payload, &header, sizeof(header));

  REQUIRE((session_protocol_dispatch(
              &protocols[1], PACKET_TYPE_ASCII_FRAME, payload,
              sizeof(header) + compressed - 1)) == (ERROR_INVALID_FRAME));
  CLEAR_ERRNO();

  sinks[0].expect_mono_expansion = true;
  audio_batch_packet_t audio = {.batch_count = HOST_TO_NET_U32(1),
                                .total_samples = HOST_TO_NET_U32(2),
                                .sample_rate = HOST_TO_NET_U32(48000),
                                .channels = HOST_TO_NET_U32(1)};
  memcpy(payload, &audio, sizeof(audio));
  uint32_t quantized[2] = {HOST_TO_NET_U32(2147483647U),
                           HOST_TO_NET_U32((uint32_t)-2147483647)};
  memcpy(payload + sizeof(audio), quantized, sizeof(quantized));
  REQUIRE((session_protocol_dispatch(
              &protocols[0], PACKET_TYPE_AUDIO_BATCH, payload,
              sizeof(audio) + sizeof(quantized))) == (ASCIICHAT_OK));
  REQUIRE((sinks[0].samples == 2 * AUDIO_CHANNELS && sinks[1].samples == 0));
  sinks[0].fail_audio = true;
  REQUIRE((session_protocol_dispatch(
              &protocols[0], PACKET_TYPE_AUDIO_BATCH, payload,
              sizeof(audio) + sizeof(quantized))) == (ERROR_AUDIO));
  CLEAR_ERRNO();

  // Deliberately unaligned input checks size-table parsing without uint16_t
  // loads.
  uint8_t storage[24] = {};
  uint8_t *opus = storage + 1;
  uint32_t opus_header[4] = {HOST_TO_NET_U32(48000), HOST_TO_NET_U32(20),
                             HOST_TO_NET_U32(2), 0};
  memcpy(opus, opus_header, sizeof(opus_header));
  uint16_t sizes[2] = {HOST_TO_NET_U16(1), HOST_TO_NET_U16(1)};
  memcpy(opus + 16, sizes, sizeof(sizes));
  opus[20] = opus[21] = 42;
  REQUIRE((session_protocol_dispatch(&protocols[1],
                                     PACKET_TYPE_AUDIO_OPUS_BATCH, opus, 22)) ==
          (ASCIICHAT_OK));
  REQUIRE((sinks[1].decodes == 2 && sinks[1].samples == 4));
  REQUIRE((session_protocol_dispatch(&protocols[1],
                                     PACKET_TYPE_AUDIO_OPUS_BATCH, opus, 21)) ==
          (ERROR_NETWORK_PROTOCOL));
  REQUIRE((sinks[1].decodes) ==
          (2)); // Malformed batches deliver no partial audio.
  CLEAR_ERRNO();

  server_state_packet_t state = {.active_client_count = HOST_TO_NET_U32(3)};
  REQUIRE((session_protocol_dispatch(&protocols[1], PACKET_TYPE_SERVER_STATE,
                                     &state, sizeof(state))) == (ASCIICHAT_OK));
  REQUIRE(
      (protocols[1].active_client_count == 3 && protocols[1].layout_changed));
  REQUIRE(
      (!protocols[0].server_state_initialized && !protocols[0].layout_changed));
  REQUIRE((session_protocol_dispatch(&protocols[0], PACKET_TYPE_PING, NULL,
                                     0)) == (ASCIICHAT_OK));
  REQUIRE((sinks[0].pongs == 1 && sinks[1].pongs == 0));
  REQUIRE((session_protocol_dispatch(&protocols[1], PACKET_TYPE_PONG, NULL,
                                     0)) == (ASCIICHAT_OK));
  REQUIRE((sinks[1].controls == 1 && sinks[0].controls == 0));
  buffer_workspace_destroy(&ascii_workspace);
  log_info("PASS: shared participant protocol, compressed frames, CRC, PCM, "
           "Opus bounds, error propagation and owner "
           "isolation");
}

namespace {
constexpr packet_type_t render_dimensions_type = PACKET_TYPE_RENDER_DIMENSIONS;

struct dimensions_pair {
  uint32_t width = 0;
  uint32_t height = 0;
  bool operator==(const dimensions_pair &) const = default;
};

struct render_event {
  packet_type_t type;
  dimensions_pair size;
};

struct render_peer {
  acip_transport_t wire{};
  acip_frame_workspace_t server_workspace{};
  session_protocol_t client{};
  std::mutex mutex;
  std::condition_variable changed;
  std::vector<render_event> packets;
  std::vector<dimensions_pair> rendered;
  asciichat_error_t error = ASCIICHAT_OK;
  bool malformed = false;
  std::atomic<bool> blocked{false};
  bool enqueue_pong = false;

  static asciichat_error_t display(const ascii_frame_packet_t *header,
                                   const char *text, void *ctx) {
    auto &peer = *static_cast<render_peer *>(ctx);
    const std::string rows(text, header->original_size);
    size_t count = 0;
    size_t from = 0;
    for (size_t pos = rows.find('\n'); pos != std::string::npos;
         pos = rows.find('\n', from)) {
      peer.malformed |= pos - from != header->width;
      peer.malformed |= rows.find_first_not_of('#', from) != pos;
      ++count;
      from = pos + 1;
    }
    peer.malformed |= from != rows.size() || count != header->height;
    peer.malformed |= peer.client.rendered_dimensions.width != header->width ||
                      peer.client.rendered_dimensions.height != header->height;
    peer.rendered.push_back({header->width, header->height});
    return ASCIICHAT_OK;
  }

  static asciichat_error_t send(acip_transport_t *wire, const void *data,
                                size_t length) {
    auto &peer = *static_cast<render_peer *>(wire->impl_data);
    std::lock_guard lock(peer.mutex);
    packet_header_t header;
    if (length < sizeof(header)) {
      peer.malformed = true;
      return ERROR_NETWORK_PROTOCOL;
    }
    memcpy(&header, data, sizeof(header));
    const auto type = static_cast<packet_type_t>(NET_TO_HOST_U16(header.type));
    const auto *payload = static_cast<const uint8_t *>(data) + sizeof(header);
    const size_t size = length - sizeof(header);
    if (type == PACKET_TYPE_ASCII_FRAME || type == render_dimensions_type) {
      uint32_t width, height;
      if (size < sizeof(width) + sizeof(height)) {
        peer.malformed = true;
        return ERROR_NETWORK_PROTOCOL;
      }
      memcpy(&width, payload, sizeof(width));
      memcpy(&height, payload + sizeof(width), sizeof(height));
      peer.packets.push_back(
          {type, {NET_TO_HOST_U32(width), NET_TO_HOST_U32(height)}});
    } else {
      peer.packets.push_back({type, {}});
    }
    const auto live = peer.client.rendered_dimensions;
    peer.error = session_protocol_dispatch(&peer.client, type, payload, size);
    if (type == render_dimensions_type) {
      peer.malformed |= peer.client.rendered_dimensions.width != live.width ||
                        peer.client.rendered_dimensions.height != live.height;
    }
    if (type == render_dimensions_type && peer.enqueue_pong) {
      peer.enqueue_pong = false;
      if (peer.error == ASCIICHAT_OK)
        peer.error = acip_send_pong(wire);
    }
    peer.changed.notify_all();
    return peer.error;
  }

  render_peer() {
    static const acip_transport_methods_t methods = {
        .send = send,
        .close = [](acip_transport_t *) { return ASCIICHAT_OK; },
        .queued_bytes = [](acip_transport_t *wire) -> size_t {
          return static_cast<render_peer *>(wire->impl_data)->blocked.load()
                     ? 1
                     : 0;
        },
    };
    wire.methods = &methods;
    wire.impl_data = this;
    atomic_store_bool(&wire.send_render_dimensions, true);
    session_protocol_init(&client, &wire,
                          {.on_frame = display, .context = this}, {});
    REQUIRE(acip_outbound_create(&wire) == ASCIICHAT_OK);
  }

  ~render_peer() {
    acip_outbound_destroy(&wire);
    acip_frame_workspace_destroy(&server_workspace);
  }

  void queue(dimensions_pair size) {
    const std::string row = std::string(size.width, '#') + '\n';
    std::string text;
    for (uint32_t i = 0; i < size.height; ++i)
      text += row;
    REQUIRE(acip_send_ascii_frame(&wire, &server_workspace, text.data(),
                                  text.size(), size.width, size.height,
                                  "render regression") == ASCIICHAT_OK);
  }

  void wait_for_render(size_t before, dimensions_pair size) {
    std::unique_lock lock(mutex);
    REQUIRE(changed.wait_for(lock, std::chrono::seconds(1), [&] {
      return rendered.size() > before || error != ASCIICHAT_OK;
    }));
    REQUIRE(error == ASCIICHAT_OK);
    REQUIRE_FALSE(malformed);
    REQUIRE(rendered.back() == size);
  }

  void submit(dimensions_pair size) {
    size_t before;
    {
      std::lock_guard lock(mutex);
      before = rendered.size();
    }
    queue(size);
    wait_for_render(before, size);
  }

  void verify() {
    std::lock_guard lock(mutex);
    dimensions_pair previous;
    size_t index = 0;
    for (const auto &size : rendered) {
      while (index < packets.size() && packets[index].type == PACKET_TYPE_PONG)
        ++index;
      if (size != previous) {
        CAPTURE(size.width, size.height, index, rendered.size());
        REQUIRE(index < packets.size());
        REQUIRE(packets[index].type == render_dimensions_type);
        REQUIRE(packets[index++].size == size);
      }
      REQUIRE(index < packets.size());
      REQUIRE(packets[index].type == PACKET_TYPE_ASCII_FRAME);
      REQUIRE(packets[index++].size == size);
      previous = size;
    }
    while (index < packets.size() && packets[index].type == PACKET_TYPE_PONG)
      ++index;
    REQUIRE(index == packets.size());
  }
};
} // namespace

TEST_CASE("session_protocol/dimensions immediately bracket changed frames for "
          "six joining and leaving clients",
          "[render_dimensions] [integration]") {
  using namespace std::chrono_literals;
  constexpr std::array<unsigned, 10> counts{1, 3, 6, 2, 5, 1, 4, 6, 3, 1};
  std::array<std::unique_ptr<render_peer>, 6> peers;
  const auto start = std::chrono::steady_clock::now();
  for (size_t phase = 0; phase < counts.size(); ++phase) {
    for (size_t i = 0; i < peers.size(); ++i) {
      if (i < counts[phase] && !peers[i])
        peers[i] = std::make_unique<render_peer>();
      else if (i >= counts[phase] && peers[i]) {
        peers[i]->verify();
        peers[i].reset();
      }
    }
    const auto deadline = start + 1500ms * (phase + 1);
    do {
      for (size_t i = 0; i < counts[phase]; ++i)
        peers[i]->submit({16 + 4 * counts[phase] + static_cast<uint32_t>(i),
                          4 + counts[phase]});
      std::this_thread::sleep_for(50ms);
    } while (std::chrono::steady_clock::now() < deadline);
  }
  for (const auto &peer : peers) {
    if (peer)
      peer->verify();
  }
}

TEST_CASE("session_protocol/coalescing and a priority control cannot separate "
          "frame geometry",
          "[render_dimensions] [integration]") {
  auto peer = std::make_unique<render_peer>();
  peer->submit({20, 5});
  {
    std::lock_guard lock(peer->mutex);
    peer->enqueue_pong = true;
  }
  peer->blocked.store(true);
  peer->queue({24, 6});
  peer->queue({28, 7});
  peer->queue({32, 8});
  peer->blocked.store(false);
  peer->wait_for_render(1, {32, 8});
  {
    std::unique_lock lock(peer->mutex);
    REQUIRE(peer->changed.wait_for(lock, std::chrono::seconds(1), [&] {
      return std::any_of(peer->packets.begin(), peer->packets.end(),
                         [](const render_event &event) {
                           return event.type == PACKET_TYPE_PONG;
                         });
    }));
  }
  peer->verify();
}
