/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/network/acip/acds_client.h>
#include <ascii-chat/network/acip/client.h>
#include <ascii-chat/network/webrtc/peer_manager.h>

asciichat_error_t acip_send_image_frame(acip_transport_t *, const void *,
                                        uint32_t, uint32_t, uint32_t) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "ACIP image sending unavailable in the browser mirror");
}

asciichat_error_t
acip_client_receive_and_dispatch(acip_transport_t *,
                                 const acip_client_callbacks_t *) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "ACIP packet dispatch unavailable in the browser mirror");
}

void acip_transport_destroy(acip_transport_t *) {}

acip_transport_t *acip_tcp_transport_create(const char *, socket_t,
                                            crypto_context_t *) {
  SET_ERRNO(ERROR_NOT_SUPPORTED,
            "Native TCP transport unavailable in the browser mirror");
  return NULL;
}

asciichat_error_t webrtc_peer_manager_handle_sdp(webrtc_peer_manager_t *,
                                                 const acip_webrtc_sdp_t *) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native WebRTC signaling unavailable in the browser mirror");
}

asciichat_error_t webrtc_peer_manager_handle_ice(webrtc_peer_manager_t *,
                                                 const acip_webrtc_ice_t *) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native WebRTC signaling unavailable in the browser mirror");
}

void acds_client_config_init_defaults(acds_client_config_t *config) {
  if (!config) {
    SET_ERRNO(ERROR_INVALID_PARAM, "ACDS client defaults require a config");
    return;
  }
  *config = (acds_client_config_t){0};
}

asciichat_error_t acds_client_connect(acds_client_t *,
                                      const acds_client_config_t *) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native ACDS connection unavailable in the browser mirror");
}

asciichat_error_t acds_client_connect_verified(acds_client_t *,
                                               const acds_client_config_t *,
                                               const uint8_t *, const char *) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native ACDS connection unavailable in the browser mirror");
}

void acds_client_disconnect(acds_client_t *) {}

asciichat_error_t acds_session_lookup(acds_client_t *, const char *,
                                      acds_session_lookup_result_t *) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native ACDS lookup unavailable in the browser mirror");
}

/** @} */
