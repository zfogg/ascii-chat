#include "../../catch2_c_assertions.h"
#include "client/audio.h"
#include "client/capture.h"
#include "client/connection_internal.h"
#include "client/display.h"
#include "client/protocol_adapter.h"
#include "client/server.h"
#include "session/client_like.h"
#include <ascii-chat/audio/analysis.h>
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/tui/mdns.h>
#include <ascii-chat/util/time.h>
#include <string.h>

static bool exiting, missing_render_callback, active, lost, cancel_on_destroy;
static unsigned starts, destroys, polls, resets, selections, queries, frees,
    sleeps, capture_calls, audio_calls;
static unsigned destroy_failures;
static int capture_failure, audio_failure, selection_result;
static asciichat_error_t start_result, create_result, remote_result,
    runtime_result;
static uint64_t clock_ns = 10 * NS_PER_SEC_INT;
static client_connection_t owned_connection;
static ui_mdns_server_t selected_server;
static bool render_exit(void *context) {
  (void)context;
  return exiting;
}
static bool (*owner_render_callback(void))(void *) {
  return missing_render_callback ? NULL : render_exit;
}
static uint64_t owner_clock(void) { return clock_ns; }
static int owner_capture(void) {
  ++capture_calls;
  return capture_failure;
}
static int owner_audio(void) {
  ++audio_calls;
  return audio_failure;
}
static void owner_sleep(uint32_t delay) {
  (void)delay;
  ++sleeps;
}
static void owner_display(session_display_ctx_t *display) { (void)display; }
static void owner_reset(void) { ++resets; }
static void owner_poll(client_connection_t *connection) {
  (void)connection;
  ++polls;
  lost = true;
}
static bool owner_active(client_connection_t *connection) {
  (void)connection;
  return active;
}
static bool owner_lost(client_connection_t *connection) {
  (void)connection;
  return lost;
}
static asciichat_error_t owner_remote(client_connection_t *connection) {
  (void)connection;
  return remote_result;
}
static asciichat_error_t owner_start(client_connection_t *connection,
                                     const char *address, uint16_t port,
                                     char *password, size_t capacity) {
  (void)password;
  (void)capacity;
  REQUIRE(connection == &owned_connection);
  REQUIRE(strcmp(address, "127.0.0.2") == 0);
  REQUIRE(port == 27002);
  ++starts;
  return start_result;
}
static asciichat_error_t owner_create(client_connection_t **out) {
  if (create_result == ASCIICHAT_OK)
    *out = &owned_connection;
  return create_result;
}
static asciichat_error_t owner_destroy(client_connection_t **connection) {
  REQUIRE(*connection == &owned_connection);
  ++destroys;
  if (destroys <= destroy_failures)
    return ERROR_THREAD;
  *connection = NULL;
  if (cancel_on_destroy)
    exiting = true;
  return ASCIICHAT_OK;
}
static asciichat_error_t owner_runtime(acip_websocket_runtime_t **out) {
  (void)out;
  return runtime_result;
}
static ui_mdns_server_t *owner_query(const ui_mdns_config_t *config,
                                     int *count) {
  REQUIRE(config->max_servers == 20);
  REQUIRE(config->quiet);
  ++queries;
  *count = 1;
  return &selected_server;
}
static int owner_select(const ui_mdns_server_t *servers, int count,
                        uint64_t deadline, ui_mdns_server_t *out) {
  REQUIRE(servers == &selected_server);
  REQUIRE(count == 1);
  REQUIRE(deadline > 0);
  ++selections;
  *out = selected_server;
  return selection_result;
}
static void owner_free(ui_mdns_server_t *servers) {
  REQUIRE(servers == &selected_server);
  ++frees;
}
static asciichat_error_t owner_settings(acip_transport_t *transport,
                                        const options_t *values,
                                        uint32_t request, uint32_t mask) {
  (void)transport;
  (void)request;
  (void)mask;
  REQUIRE(values->width == 80);
  REQUIRE(values->height == 24);
  return ASCIICHAT_OK;
}
#include "../../../src/client/main.c"

static const client_owner_ops_t fake_client_owner_ops = {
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

bool should_exit(void) { return exiting; }
void signal_exit(void) { exiting = true; }
void set_interrupt_callback(void (*callback)(void)) {
  REQUIRE(callback == NULL);
}
void audio_cleanup(void) {}
void capture_cleanup(void) {}
session_capture_ctx_t *capture_get_context(void) { return NULL; }
audio_context_t *audio_get_context(void) { return NULL; }
acip_transport_t *server_connection_get_transport(client_connection_t *c) {
  (void)c;
  return NULL;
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

void network_client_owner_test_setup(void) {
  g_client_owner_ops = &fake_client_owner_ops;
  exiting = missing_render_callback = active = lost = cancel_on_destroy = false;
  starts = destroys = polls = resets = selections = queries = frees = sleeps =
      capture_calls = audio_calls = destroy_failures = 0;
  capture_failure = audio_failure = selection_result = 0;
  start_result = create_result = remote_result = runtime_result = ASCIICHAT_OK;
  clock_ns = 10 * NS_PER_SEC_INT;
  memset(&owned_connection, 0, sizeof(owned_connection));
  memset(&selected_server, 0, sizeof(selected_server));
  memset(&g_client_session, 0, sizeof(g_client_session));
  log_init(NULL, LOG_ERROR, false, false);
  log_set_terminal_output(false);
  REQUIRE(options_state_init() == ASCIICHAT_OK);
  REQUIRE(options_set_int("width", 80) == ASCIICHAT_OK);
  REQUIRE(options_set_int("height", 24) == ASCIICHAT_OK);
  REQUIRE(options_set_bool("audio_enabled", false) == ASCIICHAT_OK);
  g_client_session.discovered_address = "127.0.0.2";
  g_client_session.discovered_port = 27002;
  SAFE_STRNCPY(selected_server.name, "fixture-server",
               sizeof(selected_server.name));
  SAFE_STRNCPY(selected_server.ipv4, "127.0.0.2", sizeof(selected_server.ipv4));
  selected_server.port = 27002;
}
void network_client_owner_test_teardown(void) {
  g_client_owner_ops = &g_default_client_owner_ops;
  splash_intro_done();
  splash_wait_for_animation();
  ui_controller_shutdown();
  options_state_destroy();
  CLEAR_ERRNO_ALL();
  log_destroy();
}

void client_owner_test_lan_selection_commits_the_chosen_endpoint_and_releases_query_results(
    void) {
  REQUIRE(options_set_bool("lan_discovery", true) == ASCIICHAT_OK);
  REQUIRE(client_select_destination(NULL) == ASCIICHAT_OK);
  REQUIRE(queries == 1);
  REQUIRE(selections == 1);
  REQUIRE(frees == 1);
  REQUIRE(strcmp(GET_OPTION(address), "127.0.0.2") == 0);
  REQUIRE(GET_OPTION(port) == 27002);
  REQUIRE(strcmp(g_client_session.discovered_address, "127.0.0.2") == 0);
  REQUIRE(g_client_session.discovered_port == 27002);
}
void client_owner_test_cancelled_lan_selection_preserves_configured_endpoint_and_cleans_up(
    void) {
  REQUIRE(options_set_bool("lan_discovery", true) == ASCIICHAT_OK);
  selection_result = -1;
  REQUIRE(client_prepare_destination(NULL) == ERROR_NETWORK);
  REQUIRE(frees == 1);
  REQUIRE(capture_calls == 0);
  REQUIRE(strcmp(GET_OPTION(address), OPT_ADDRESS_DEFAULT) == 0);
  REQUIRE(GET_OPTION(port) == OPT_PORT_INT_DEFAULT);
}
void client_owner_test_explicit_destination_and_disabled_discovery_do_not_open_the_picker(
    void) {
  REQUIRE(client_select_destination(NULL) == ASCIICHAT_OK);
  options_t *values = SAFE_MALLOC(sizeof(*values), options_t *);
  *values = *options_get();
  values->lan_discovery = true;
  SAFE_STRNCPY(values->address, "192.0.2.1", sizeof(values->address));
  REQUIRE(options_state_set(values) == ASCIICHAT_OK);
  REQUIRE(client_select_destination(NULL) == ASCIICHAT_OK);
  SAFE_STRNCPY(values->address, OPT_ADDRESS_DEFAULT, sizeof(values->address));
  values->port = 27003;
  REQUIRE(options_state_set(values) == ASCIICHAT_OK);
  REQUIRE(client_select_destination(NULL) == ASCIICHAT_OK);
  REQUIRE(queries == 0);
  SAFE_FREE(values);
}
void client_owner_test_device_failure_is_returned_before_connection_attempts_and_audio_failure_is_optional(
    void) {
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
void client_owner_test_missing_render_callback_and_failed_dial_are_cleaned_up_by_the_owner(
    void) {
  missing_render_callback = true;
  REQUIRE(client_run(NULL, NULL, NULL) == ERROR_INVALID_STATE);
  REQUIRE(starts == 0);
  REQUIRE(destroys == 1);
  missing_render_callback = false;
  start_result = ERROR_CRYPTO_AUTH;
  REQUIRE(client_run(NULL, NULL, NULL) == ERROR_CRYPTO_AUTH);
  REQUIRE(starts == 1);
  REQUIRE(destroys == 2);
}
void client_owner_test_failed_worker_join_is_retried_before_borrowed_resources_can_be_released(
    void) {
  start_result = ERROR_NETWORK;
  destroy_failures = 2;
  cancel_on_destroy = true;
  REQUIRE(client_run(NULL, NULL, NULL) == ASCIICHAT_OK);
  REQUIRE(starts == 1);
  REQUIRE(destroys == 3);
  REQUIRE(sleeps == 2);
}
void client_owner_test_expired_snapshot_on_disconnect_succeeds_and_does_not_request_reconnection(
    void) {
  REQUIRE(options_set_bool("snapshot_mode", true) == ASCIICHAT_OK);
  REQUIRE(options_set_double("snapshot_delay", 0) == ASCIICHAT_OK);
  atomic_store_u64(&owned_connection.snapshot_first_frame_time_ns,
                   clock_ns - NS_PER_SEC_INT);
  REQUIRE(client_run(NULL, NULL, NULL) == ASCIICHAT_OK);
  REQUIRE(exiting);
  REQUIRE(destroys == 1);
}
void client_owner_test_live_connection_publishes_dimensions_and_retains_a_peer_rejection(
    void) {
  active = true;
  remote_result = ERROR_CRYPTO_VERIFICATION;
  REQUIRE(client_run(NULL, NULL, NULL) == ERROR_CRYPTO_VERIFICATION);
  REQUIRE(polls == 1);
  REQUIRE(resets == 1);
  REQUIRE(owned_connection.advertised_dimensions.cols == 80);
  REQUIRE(owned_connection.advertised_dimensions.rows == 24);
  REQUIRE(g_client_session.has_ever_connected);
  REQUIRE(destroys == 1);
}
void client_owner_test_runtime_and_connection_creation_failures_do_not_attempt_unowned_cleanup(
    void) {
  g_client_session.discovered_address = "wss://fixture.invalid";
  runtime_result = ERROR_MEMORY;
  REQUIRE(client_run(NULL, NULL, NULL) == ERROR_MEMORY);
  g_client_session.discovered_address = "127.0.0.2";
  create_result = ERROR_MEMORY;
  REQUIRE(client_run(NULL, NULL, NULL) == ERROR_MEMORY);
  REQUIRE(starts == 0);
  REQUIRE(destroys == 0);
}
void client_owner_test_retry_policy_distinguishes_fatal_rejections_from_transient_disconnects(
    void) {
  const asciichat_error_t fatal[] = {
      ERROR_CRYPTO_AUTH,      ERROR_CRYPTO_KEY,       ERROR_CRYPTO_VERIFICATION,
      ERROR_CONFIG,           ERROR_INVALID_PASSWORD, ERROR_INVALID_SIGNATURE,
      ERROR_NETWORK_PROTOCOL, ERROR_INTERNAL};
  for (size_t i = 0; i < ARRAY_SIZE(fatal); ++i)
    REQUIRE(!(client_should_reconnect(fatal[i], 1, NULL)));
  REQUIRE(client_should_reconnect(ERROR_NETWORK, 1, NULL));
  REQUIRE(options_set_bool("snapshot_mode", true) == ASCIICHAT_OK);
  REQUIRE(!(client_should_reconnect(ERROR_NETWORK, 1, NULL)));
}
