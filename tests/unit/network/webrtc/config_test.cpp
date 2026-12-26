#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/network/webrtc/webrtc.h>
#include <ascii-chat/tests/logging.h>
#include <catch2/catch_test_macros.hpp>

static void setup(void) { REQUIRE((webrtc_init()) == (ASCIICHAT_OK)); }

namespace {
struct webrtc_config_fixture {
  webrtc_config_fixture() { setup(); }
  ~webrtc_config_fixture() { webrtc_destroy(); }
};
} // namespace

TEST_CASE_METHOD(webrtc_config_fixture, "webrtc_config/relay_requires_turn",
                 "[webrtc_config] [unit]") {
  webrtc_config_t config = {.relay_only = true};
  webrtc_peer_connection_t *pc = NULL;
  REQUIRE((webrtc_create_peer_connection(&config, &pc)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((pc) == nullptr);
}

TEST_CASE_METHOD(webrtc_config_fixture,
                 "webrtc_config/turn_requires_complete_credentials",
                 "[webrtc_config] [unit]") {
  turn_server_t turn = {.url = "turn:127.0.0.1:3478", .username = "test"};
  webrtc_config_t config = {.turn_servers = &turn, .turn_count = 1};
  webrtc_peer_connection_t *pc = NULL;
  REQUIRE((webrtc_create_peer_connection(&config, &pc)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((pc) == nullptr);
}

TEST_CASE_METHOD(webrtc_config_fixture,
                 "webrtc_config/rejects_invalid_turn_scheme",
                 "[webrtc_config] [unit]") {
  turn_server_t turn = {.url = "https://127.0.0.1:3478",
                        .username = "test",
                        .credential = "test"};
  webrtc_config_t config = {.turn_servers = &turn, .turn_count = 1};
  webrtc_peer_connection_t *pc = NULL;
  REQUIRE((webrtc_create_peer_connection(&config, &pc)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((pc) == nullptr);
}

TEST_CASE_METHOD(
    webrtc_config_fixture,
    "webrtc_config/accepts_full_discovery_credentials_with_reserved_characters",
    "[webrtc_config] [unit]") {
  turn_server_t turn = {.url = "turn:127.0.0.1:3478?transport=tcp"};
  webrtc_config_t config = {
      .turn_servers = &turn,
      .turn_count = 1,
      .relay_only = true,
      .turn_username = "1900000000:session-name-longer-than-wire-username",
      .turn_credential = "password:@%/+=",
  };
  webrtc_peer_connection_t *pc = NULL;
  REQUIRE((webrtc_create_peer_connection(&config, &pc)) == (ASCIICHAT_OK));
  REQUIRE((pc) != nullptr);
  webrtc_close_peer_connection(pc);
}
