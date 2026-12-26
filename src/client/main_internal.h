#pragma once

#include "client/connection_internal.h"
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/options/options.h>
#include <ascii-chat/tui/mdns.h>
#include <ascii-chat/util/password.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int (*capture_init)(void);
  int (*audio_client_init)(void);
  void (*display_set_context)(session_display_ctx_t *display);
  void (*display_full_reset)(void);
  void (*display_poll_keyboard)(client_connection_t *connection);
  asciichat_error_t (*connection_create)(client_connection_t **out);
  asciichat_error_t (*connection_start)(client_connection_t *connection,
                                        const char *address, uint16_t port,
                                        char *password, size_t capacity);
  asciichat_error_t (*connection_destroy)(client_connection_t **connection);
  bool (*connection_is_active)(client_connection_t *connection);
  bool (*connection_lost)(client_connection_t *connection);
  asciichat_error_t (*connection_remote_error)(client_connection_t *connection);
  bool (*(*get_render_should_exit)(void))(void *);
  uint64_t (*time_get_ns)(void);
  void (*sleep_ms)(uint32_t delay_ms);
  ui_mdns_server_t *(*mdns_query)(const ui_mdns_config_t *config, int *count);
  int (*mdns_select_live)(const ui_mdns_server_t *servers, int count,
                          uint64_t deadline, ui_mdns_server_t *out);
  void (*mdns_free_results)(ui_mdns_server_t *servers);
  asciichat_error_t (*ws_runtime_create)(acip_websocket_runtime_t **out);
  asciichat_error_t (*settings_send)(acip_transport_t *transport,
                                     const options_t *values, uint32_t request,
                                     uint32_t mask);
} client_owner_ops_t;

typedef struct {
  const char *discovered_address;
  int discovered_port;
  int reconnect_attempt;
  char password[PASSWORD_BUFFER_SIZE];
  bool has_ever_connected;
} client_session_state_t;

extern client_session_state_t g_client_session;
extern const client_owner_ops_t g_default_client_owner_ops;
extern const client_owner_ops_t *g_client_owner_ops;

bool client_should_reconnect(asciichat_error_t last_error, int attempt_number,
                             void *user_data);
asciichat_error_t client_run(session_capture_ctx_t *capture,
                             session_display_ctx_t *display, void *user_data);
asciichat_error_t client_select_destination(void *user_data);
int client_initialize_devices(void);
asciichat_error_t client_prepare_destination(void *user_data);

#ifdef __cplusplus
}
#endif
