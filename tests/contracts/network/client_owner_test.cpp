#include <catch2/catch_test_macros.hpp>

extern "C" {
#include "client/audio.h"
#include "client/capture.h"
#include "client/connection_internal.h"
#include "client/display.h"
#include "client/main_internal.h"
#include "client/protocol_adapter.h"
#include "client/server.h"
#include "session/client_like.h"
#include <ascii-chat/audio/analysis.h>
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/tui/mdns.h>
#include <ascii-chat/tui/splash.h>
#include <ascii-chat/util/time.h>
}

#include <cstring>

namespace {
bool exiting, missing_render_callback, active, lost, cancel_on_destroy;
unsigned starts, destroys, polls, resets, selections, queries, frees, sleeps,
    capture_calls, audio_calls;
unsigned destroy_failures;
int capture_failure, audio_failure, selection_result;
asciichat_error_t start_result, create_result, remote_result, runtime_result;
uint64_t clock_ns = 10 * NS_PER_SEC_INT;
client_connection_t owned_connection;
ui_mdns_server_t selected_server;

bool render_exit(void *context) {
  (void)context;
  return exiting;
}
bool (*owner_render_callback(void))(void *) {
  return missing_render_callback ? nullptr : render_exit;
}
uint64_t owner_clock(void) { return clock_ns; }
int owner_capture(void) {
  ++capture_calls;
  return capture_failure;
}
int owner_audio(void) {
  ++audio_calls;
  return audio_failure;
}
void owner_sleep(uint32_t delay) {
  (void)delay;
  ++sleeps;
}
void owner_display(session_display_ctx_t *display) { (void)display; }
void owner_reset(void) { ++resets; }
void owner_poll(client_connection_t *connection) {
  (void)connection;
  ++polls;
  lost = true;
}
bool owner_active(client_connection_t *connection) {
  (void)connection;
  return active;
}
bool owner_lost(client_connection_t *connection) {
  (void)connection;
  return lost;
}
asciichat_error_t owner_remote(client_connection_t *connection) {
  (void)connection;
  return remote_result;
}
asciichat_error_t owner_start(client_connection_t *connection,
                              const char *address, uint16_t port,
                              char *password, size_t capacity) {
  (void)password;
  (void)capacity;
  REQUIRE(connection == &owned_connection);
  REQUIRE(std::strcmp(address, "127.0.0.2") == 0);
  REQUIRE(port == 27002);
  ++starts;
  return start_result;
}
asciichat_error_t owner_create(client_connection_t **out) {
  if (create_result == ASCIICHAT_OK)
    *out = &owned_connection;
  return create_result;
}
asciichat_error_t owner_destroy(client_connection_t **connection) {
  REQUIRE(*connection == &owned_connection);
  ++destroys;
  if (destroys <= destroy_failures)
    return ERROR_THREAD;
  *connection = nullptr;
  if (cancel_on_destroy)
    exiting = true;
  return ASCIICHAT_OK;
}
asciichat_error_t owner_runtime(acip_websocket_runtime_t **out) {
  (void)out;
  return runtime_result;
}
ui_mdns_server_t *owner_query(const ui_mdns_config_t *config, int *count) {
  REQUIRE(config->max_servers == 20);
  REQUIRE(config->quiet);
  ++queries;
  *count = 1;
  return &selected_server;
}
int owner_select(const ui_mdns_server_t *servers, int count, uint64_t deadline,
                 ui_mdns_server_t *out) {
  REQUIRE(servers == &selected_server);
  REQUIRE(count == 1);
  REQUIRE(deadline > 0);
  ++selections;
  *out = selected_server;
  return selection_result;
}
void owner_free(ui_mdns_server_t *servers) {
  REQUIRE(servers == &selected_server);
  ++frees;
}
asciichat_error_t owner_settings(acip_transport_t *transport,
                                 const options_t *values, uint32_t request,
                                 uint32_t mask) {
  (void)transport;
  (void)request;
  (void)mask;
  REQUIRE(values->width == 80);
  REQUIRE(values->height == 24);
  return ASCIICHAT_OK;
}

const client_owner_ops_t fake_client_owner_ops = {
    .capture_init = owner_capture,
    .audio_client_init = owner_audio,
    .display_set_context = owner_display,
    .display_full_reset = owner_reset,
    .display_poll_keyboard = owner_poll,
    .connection_create = owner_create,
    .connection_start = owner_start,
    .connection_destroy = owner_destroy,
    .connection_is_active = owner_active,
    .connection_lost = owner_lost,
    .connection_remote_error = owner_remote,
    .get_render_should_exit = owner_render_callback,
    .time_get_ns = owner_clock,
    .sleep_ms = owner_sleep,
    .mdns_query = owner_query,
    .mdns_select_live = owner_select,
    .mdns_free_results = owner_free,
    .ws_runtime_create = owner_runtime,
    .settings_send = owner_settings,
};

struct ClientOwnerFixture {
  ClientOwnerFixture() {
    g_client_owner_ops = &fake_client_owner_ops;
    exiting = missing_render_callback = active = lost = cancel_on_destroy =
        false;
    starts = destroys = polls = resets = selections = queries = frees = sleeps =
        capture_calls = audio_calls = destroy_failures = 0;
    capture_failure = audio_failure = selection_result = 0;
    start_result = create_result = remote_result = runtime_result =
        ASCIICHAT_OK;
    clock_ns = 10 * NS_PER_SEC_INT;
    std::memset(&owned_connection, 0, sizeof(owned_connection));
    std::memset(&selected_server, 0, sizeof(selected_server));
    std::memset(&g_client_session, 0, sizeof(g_client_session));
    log_init(nullptr, LOG_ERROR, false, false);
    log_set_terminal_output(false);
    REQUIRE(options_state_init() == ASCIICHAT_OK);
    REQUIRE(options_set_int("width", 80) == ASCIICHAT_OK);
    REQUIRE(options_set_int("height", 24) == ASCIICHAT_OK);
    REQUIRE(options_set_bool("audio_enabled", false) == ASCIICHAT_OK);
    g_client_session.discovered_address = "127.0.0.2";
    g_client_session.discovered_port = 27002;
    SAFE_STRNCPY(selected_server.name, "fixture-server",
                 sizeof(selected_server.name));
    SAFE_STRNCPY(selected_server.ipv4, "127.0.0.2",
                 sizeof(selected_server.ipv4));
    selected_server.port = 27002;
  }

  ~ClientOwnerFixture() {
    g_client_owner_ops = &g_default_client_owner_ops;
    splash_intro_done();
    splash_wait_for_animation();
    ui_controller_shutdown();
    options_state_destroy();
    CLEAR_ERRNO_ALL();
    log_destroy();
  }
};
} // namespace

extern "C" {
bool should_exit(void) { return exiting; }
void signal_exit(void) { exiting = true; }
void set_interrupt_callback(void (*callback)(void)) {
  REQUIRE(callback == nullptr);
}
void audio_cleanup(void) {}
void capture_cleanup(void) {}
session_capture_ctx_t *capture_get_context(void) { return nullptr; }
audio_context_t *audio_get_context(void) { return nullptr; }
acip_transport_t *server_connection_get_transport(client_connection_t *c) {
  (void)c;
  return nullptr;
}
int capture_init(void) { return owner_capture(); }
int audio_client_init(void) { return owner_audio(); }
void display_set_context(session_display_ctx_t *d) { owner_display(d); }
void display_full_reset(void) { owner_reset(); }
void display_poll_keyboard(client_connection_t *c) { owner_poll(c); }
asciichat_error_t client_connection_create(client_connection_t **out) {
  return owner_create(out);
}
asciichat_error_t client_connection_start(client_connection_t *c,
                                          const char *addr, uint16_t port,
                                          char *pw, size_t cap) {
  return owner_start(c, addr, port, pw, cap);
}
asciichat_error_t client_connection_destroy(client_connection_t **c) {
  return owner_destroy(c);
}
bool server_connection_is_active(client_connection_t *c) {
  return owner_active(c);
}
bool client_protocol_connection_lost(client_connection_t *c) {
  return owner_lost(c);
}
asciichat_error_t server_connection_get_remote_error(client_connection_t *c) {
  return owner_remote(c);
}
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "lan_selection_commits_the_chosen_endpoint_and_releases_query_results",
    "[client_owner] [contract]") {
  REQUIRE(options_set_bool("lan_discovery", true) == ASCIICHAT_OK);
  REQUIRE(client_select_destination(nullptr) == ASCIICHAT_OK);
  REQUIRE(queries == 1);
  REQUIRE(selections == 1);
  REQUIRE(frees == 1);
  REQUIRE(std::strcmp(GET_OPTION(address), "127.0.0.2") == 0);
  REQUIRE(GET_OPTION(port) == 27002);
  REQUIRE(std::strcmp(g_client_session.discovered_address, "127.0.0.2") == 0);
  REQUIRE(g_client_session.discovered_port == 27002);
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "cancelled_lan_selection_preserves_configured_endpoint_and_cleans_up",
    "[client_owner] [contract]") {
  REQUIRE(options_set_bool("lan_discovery", true) == ASCIICHAT_OK);
  selection_result = -1;
  REQUIRE(client_prepare_destination(nullptr) == ERROR_NETWORK);
  REQUIRE(frees == 1);
  REQUIRE(capture_calls == 0);
  REQUIRE(std::strcmp(GET_OPTION(address), OPT_ADDRESS_DEFAULT) == 0);
  REQUIRE(GET_OPTION(port) == OPT_PORT_INT_DEFAULT);
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "explicit_destination_and_disabled_discovery_do_not_open_the_picker",
    "[client_owner] [contract]") {
  REQUIRE(client_select_destination(nullptr) == ASCIICHAT_OK);
  options_t *values = SAFE_MALLOC(sizeof(*values), options_t *);
  *values = *options_get();
  values->lan_discovery = true;
  SAFE_STRNCPY(values->address, "192.0.2.1", sizeof(values->address));
  REQUIRE(options_state_set(values) == ASCIICHAT_OK);
  REQUIRE(client_select_destination(nullptr) == ASCIICHAT_OK);
  SAFE_STRNCPY(values->address, OPT_ADDRESS_DEFAULT, sizeof(values->address));
  values->port = 27003;
  REQUIRE(options_state_set(values) == ASCIICHAT_OK);
  REQUIRE(client_select_destination(nullptr) == ASCIICHAT_OK);
  REQUIRE(queries == 0);
  SAFE_FREE(values);
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "device_failure_is_returned_before_connection_attempts_and_audio_failure_"
    "is_optional",
    "[client_owner] [contract]") {
  capture_failure = ERROR_MEDIA_INIT;
  REQUIRE(client_initialize_devices() == ERROR_MEDIA_INIT);
  REQUIRE(capture_calls == 1);
  REQUIRE(audio_calls == 0);
  capture_failure = 0;
  audio_failure = ERROR_AUDIO;
  REQUIRE(options_set_bool("audio_enabled", true) == ASCIICHAT_OK);
  REQUIRE(client_initialize_devices() == ASCIICHAT_OK);
  REQUIRE(audio_calls == 1);
  REQUIRE(starts == 0);
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "missing_render_callback_and_failed_dial_are_cleaned_up_by_the_owner",
    "[client_owner] [contract]") {
  missing_render_callback = true;
  REQUIRE(client_run(nullptr, nullptr, nullptr) == ERROR_INVALID_STATE);
  REQUIRE(starts == 0);
  REQUIRE(destroys == 1);
  missing_render_callback = false;
  start_result = ERROR_CRYPTO_AUTH;
  REQUIRE(client_run(nullptr, nullptr, nullptr) == ERROR_CRYPTO_AUTH);
  REQUIRE(starts == 1);
  REQUIRE(destroys == 2);
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "failed_worker_join_is_retried_before_borrowed_resources_can_be_released",
    "[client_owner] [contract]") {
  start_result = ERROR_NETWORK;
  destroy_failures = 2;
  cancel_on_destroy = true;
  REQUIRE(client_run(nullptr, nullptr, nullptr) == ASCIICHAT_OK);
  REQUIRE(starts == 1);
  REQUIRE(destroys == 3);
  REQUIRE(sleeps == 2);
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "expired_snapshot_on_disconnect_succeeds_and_does_not_request_reconnection",
    "[client_owner] [contract]") {
  REQUIRE(options_set_bool("snapshot_mode", true) == ASCIICHAT_OK);
  REQUIRE(options_set_double("snapshot_delay", 0) == ASCIICHAT_OK);
  atomic_store_u64(&owned_connection.snapshot_first_frame_time_ns,
                   clock_ns - NS_PER_SEC_INT);
  REQUIRE(client_run(nullptr, nullptr, nullptr) == ASCIICHAT_OK);
  REQUIRE(exiting);
  REQUIRE(destroys == 1);
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "live_connection_publishes_dimensions_and_retains_a_peer_rejection",
    "[client_owner] [contract]") {
  active = true;
  remote_result = ERROR_CRYPTO_VERIFICATION;
  REQUIRE(client_run(nullptr, nullptr, nullptr) == ERROR_CRYPTO_VERIFICATION);
  REQUIRE(polls == 1);
  REQUIRE(resets == 1);
  REQUIRE(owned_connection.advertised_dimensions.cols == 80);
  REQUIRE(owned_connection.advertised_dimensions.rows == 24);
  REQUIRE(g_client_session.has_ever_connected);
  REQUIRE(destroys == 1);
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "runtime_and_connection_creation_failures_do_not_attempt_unowned_cleanup",
    "[client_owner] [contract]") {
  g_client_session.discovered_address = "wss://fixture.invalid";
  runtime_result = ERROR_MEMORY;
  REQUIRE(client_run(nullptr, nullptr, nullptr) == ERROR_MEMORY);
  g_client_session.discovered_address = "127.0.0.2";
  create_result = ERROR_MEMORY;
  REQUIRE(client_run(nullptr, nullptr, nullptr) == ERROR_MEMORY);
  REQUIRE(starts == 0);
  REQUIRE(destroys == 0);
}

TEST_CASE_METHOD(
    ClientOwnerFixture,
    "client_owner/"
    "retry_policy_distinguishes_fatal_rejections_from_transient_disconnects",
    "[client_owner] [contract]") {
  const asciichat_error_t fatal[] = {
      ERROR_CRYPTO_AUTH,      ERROR_CRYPTO_KEY,       ERROR_CRYPTO_VERIFICATION,
      ERROR_CONFIG,           ERROR_INVALID_PASSWORD, ERROR_INVALID_SIGNATURE,
      ERROR_NETWORK_PROTOCOL, ERROR_INTERNAL};
  for (size_t i = 0; i < ARRAY_SIZE(fatal); ++i)
    REQUIRE_FALSE(client_should_reconnect(fatal[i], 1, nullptr));
  REQUIRE(client_should_reconnect(ERROR_NETWORK, 1, nullptr));
  REQUIRE(options_set_bool("snapshot_mode", true) == ASCIICHAT_OK);
  REQUIRE_FALSE(client_should_reconnect(ERROR_NETWORK, 1, nullptr));
}
