/* Private ABI for the Rust discovery client. */
#include <ascii-chat/common.h>
#include <ascii-chat/network/acip/acds_protocol.h>
#include <ascii-chat/network/acip/client.h>
#include <ascii-chat/network/connection.h>
#include <ascii-chat/network/render_contract.h>
#include <ascii-chat/options/rcu.h>

#include "../../src/common/session/protocol.h"
#include "../../src/discovery/session.h"

typedef struct {
  const char *name, *error, *address, *turn_user, *turn_password,
      *webtransport_url;
  uint8_t session[SESSION_ID_SIZE], participant[SESSION_ID_SIZE],
      host[SESSION_ID_SIZE];
  uint16_t port, quic_port;
  uint8_t session_type;
  bool terminal;
} rust_acds_view_t;

ASCIICHAT_API acds_protocol_t *asciichat_rust_v1_acds_new(acds_protocol_send_fn send,
                                            void *data) {
  acds_protocol_t *protocol =
      SAFE_CALLOC(1, sizeof(*protocol), acds_protocol_t *);
  if (protocol)
    acds_protocol_init(protocol, send, data);
  return protocol;
}

ASCIICHAT_API void asciichat_rust_v1_acds_destroy(acds_protocol_t *protocol) {
  acds_protocol_destroy(protocol);
  SAFE_FREE(protocol);
}

ASCIICHAT_API int asciichat_rust_v1_acds_view(const acds_protocol_t *protocol,
                                rust_acds_view_t *view) {
  const acip_session_joined_t *joined = &protocol->joined;
  *view = (rust_acds_view_t){
      .name = protocol->name,
      .error = protocol->error,
      .terminal = protocol->terminal,
      .address = joined->server_address,
      .port = joined->server_port,
      .quic_port = protocol->quic_port,
      .session_type = joined->session_type,
      .turn_user = joined->turn_username,
      .turn_password = joined->turn_password,
      .webtransport_url = protocol->webtransport_url,
  };
  memcpy(view->session, joined->session_id, SESSION_ID_SIZE);
  memcpy(view->participant, joined->participant_id, SESSION_ID_SIZE);
  memcpy(view->host,
         joined->host_established ? joined->host_id : joined->initiator_id,
         SESSION_ID_SIZE);
  return protocol->state;
}

typedef void (*rust_discovery_frame_fn)(const char *, size_t, uint32_t,
                                        uint32_t, void *);

typedef struct {
  discovery_session_t *session;
  network_connection_t *connection;
  session_protocol_t protocol;
  const uint8_t *pixels;
  uint32_t width, height;
  uint64_t deadline, last_upload;
  rust_discovery_frame_fn frame;
  void *user_data;
  bool captured;
} rust_discovery_capture_t;

static bool rust_discovery_expired(void *context) {
  const rust_discovery_capture_t *capture = context;
  return time_get_ns() >= capture->deadline;
}

static void rust_discovery_pong(void *context) {
  rust_discovery_capture_t *capture = context;
  discovery_session_host_pong(capture->session);
}

static asciichat_error_t
rust_discovery_present(const ascii_frame_packet_t *header, const char *text,
                       void *context) {
  rust_discovery_capture_t *capture = context;
  if (capture->captured ||
      !(capture->protocol.rendered_effects & FRAME_RENDER_CONTRACT_GRID))
    return ASCIICHAT_OK;
  capture->frame(text, strlen(text), header->width, header->height,
                 capture->user_data);
  capture->captured = true;
  network_connection_request_stop(capture->connection);
  return ASCIICHAT_OK;
}

static asciichat_error_t
rust_discovery_receive(network_connection_t *connection, packet_type_t type,
                       const void *payload, size_t length, void *context) {
  rust_discovery_capture_t *capture = context;
  asciichat_error_t result =
      session_protocol_dispatch(&capture->protocol, type, payload, length);
  if (result != ASCIICHAT_OK || capture->captured)
    return result;

  uint64_t now = time_get_ns();
  if (!capture->last_upload ||
      now - capture->last_upload >= 100 * NS_PER_MS_INT) {
    result = acip_send_image_frame(network_connection_transport(connection),
                                   capture->pixels, capture->width,
                                   capture->height, PIXEL_FORMAT_RGB);
    if (result != ASCIICHAT_OK)
      return result;
    capture->last_upload = now;
  }
  return ASCIICHAT_OK;
}

ASCIICHAT_API int asciichat_rust_v1_discovery_init(void) {
  asciichat_error_t code = asciichat_shared_init_embedded();
  return code == ASCIICHAT_OK ? options_state_init() : code;
}

ASCIICHAT_API int asciichat_rust_v1_discovery_snapshot(
    const char *service_url, const char *service_host, uint16_t service_port,
    const char *session_name, const char *password, bool direct_tcp,
    uint16_t columns, uint16_t rows, uint64_t timeout_ns, const uint8_t *pixels,
    uint32_t width, uint32_t height, rust_discovery_frame_fn frame,
    void *user_data) {
  if (!session_name || !*session_name || !columns || !rows || !timeout_ns ||
      !pixels || !width || !height || !frame ||
      strlen(session_name) >=
          sizeof(((discovery_session_t *)0)->session_string) ||
      (password &&
       strlen(password) >= sizeof(((discovery_session_t *)0)->password)) ||
      (service_url &&
       strlen(service_url) >= sizeof(((discovery_session_t *)0)->acds_url)) ||
      (service_host && strlen(service_host) >=
                           sizeof(((discovery_session_t *)0)->acds_address)))
    return ERROR_INVALID_PARAM;

  uint64_t now = time_get_ns();
  rust_discovery_capture_t capture = {
      .pixels = pixels,
      .width = width,
      .height = height,
      .deadline = timeout_ns > UINT64_MAX - now ? UINT64_MAX : now + timeout_ns,
      .frame = frame,
      .user_data = user_data,
  };
  discovery_config_t config = {
      .acds_address = service_host,
      .acds_port = service_port,
      .acds_url = service_url,
      .session_string = session_name,
      .password = password,
      .join_only = true,
      .direct_tcp = direct_tcp,
      .should_exit_callback = rust_discovery_expired,
      .exit_callback_data = &capture,
  };
  acip_websocket_runtime_t *runtime = NULL;
  asciichat_error_t result = ASCIICHAT_OK;
  if (service_url) {
    result = acip_websocket_runtime_create(&runtime);
    if (result != ASCIICHAT_OK)
      return result;
  }
  capture.session = discovery_session_create(&config);
  if (!capture.session) {
    result = ERROR_NETWORK;
    goto done;
  }
  result = discovery_session_start(capture.session);
  while (result == ASCIICHAT_OK || result == ERROR_NETWORK_TIMEOUT) {
    if (rust_discovery_expired(&capture)) {
      result = ERROR_NETWORK_TIMEOUT;
      break;
    }
    discovery_state_t state = discovery_session_get_state(capture.session);
    if (state == DISCOVERY_STATE_ACTIVE) {
      result = ASCIICHAT_OK;
      break;
    }
    if (state == DISCOVERY_STATE_FAILED || state == DISCOVERY_STATE_ENDED) {
      result = capture.session->error ? capture.session->error : ERROR_NETWORK;
      break;
    }
    result = discovery_session_process(capture.session, 25 * NS_PER_MS_INT);
  }
  if (result != ASCIICHAT_OK)
    goto done;

  session_participant_t *participant =
      discovery_session_get_participant(capture.session);
  if (!participant) {
    result = ERROR_INVALID_STATE;
    goto done;
  }
  capture.connection = session_participant_connection(participant);
  acip_transport_t *transport = session_participant_get_transport(participant);
  if (!capture.connection || !transport) {
    result = ERROR_NETWORK;
    goto done;
  }
  const bool encrypted_transport =
      acip_transport_get_type(transport) == ACIP_TRANSPORT_WEBRTC &&
      network_connection_secure(capture.connection);
  if (!encrypted_transport &&
      !ACIP_CRYPTO_HAS_ENCRYPT(
          network_connection_crypto_mode(capture.connection))) {
    result =
        SET_ERRNO(ERROR_CRYPTO, "Discovery media connection is not encrypted");
    goto done;
  }

  terminal_capabilities_packet_t capabilities;
  session_protocol_build_capabilities(columns, rows, &capabilities);
  result =
      acip_send_capabilities(transport, &capabilities, sizeof(capabilities));
  if (result == ASCIICHAT_OK)
    result = acip_send_stream_start(transport, STREAM_TYPE_VIDEO);
  if (result != ASCIICHAT_OK)
    goto done;
  session_protocol_init(
      &capture.protocol, transport,
      (session_protocol_media_t){.on_frame = rust_discovery_present,
                                 .context = &capture},
      (acip_client_callbacks_t){.on_pong = rust_discovery_pong,
                                .app_ctx = &capture});
  network_connection_callbacks_t callbacks = {.packet = rust_discovery_receive};
  result = network_connection_run_until(capture.connection, &callbacks,
                                        &capture, capture.deadline);
  if (capture.captured)
    result = ASCIICHAT_OK;
  else if (result == ASCIICHAT_OK)
    result = ERROR_NETWORK;

done:
  if (capture.session) {
    discovery_session_stop(capture.session);
    asciichat_error_t cleanup = discovery_session_destroy(capture.session);
    if (result == ASCIICHAT_OK)
      result = cleanup;
  }
  acip_websocket_runtime_destroy(&runtime);
  return result;
}
