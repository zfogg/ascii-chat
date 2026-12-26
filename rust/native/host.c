/* Native session host adapters for caller-owned packet transports. */
#include <ascii-chat/network/browser/transport.h>

#include "../../src/common/session/host.h"
#include "../../src/common/session/protocol.h"

ASCIICHAT_API session_host_t *asciichat_rust_v1_host_new(int capacity) {
  if (capacity <= 0 || capacity > MAX_SESSION_PARTICIPANTS)
    return NULL;
  session_host_config_t config = {.max_clients = capacity};
  return session_host_create(&config);
}

ASCIICHAT_API uint32_t asciichat_rust_v1_host_add_remote(
    session_host_t *host, browser_transport_t *transport) {
  uint32_t id =
      session_host_add_client(host, NULL, ACIP_TRANSPORT_BORROWED, "rust", 0);
  if (!id)
    return 0;
  asciichat_error_t code = session_host_set_client_transport(
      host, id, browser_transport_base(transport), ACIP_TRANSPORT_BORROWED);
  if (code != ASCIICHAT_OK) {
    session_host_remove_client(host, id);
    return 0;
  }
  return id;
}

ASCIICHAT_API int asciichat_rust_v1_host_set_local(session_host_t *host,
                                                   uint32_t id) {
  session_host_render_target_t target = {.client_id = id};
  return session_host_set_render_target(host, id ? &target : NULL);
}

ASCIICHAT_API int asciichat_rust_v1_host_viewport(session_host_t *host,
                                                  uint32_t id, uint16_t columns,
                                                  uint16_t rows) {
  terminal_capabilities_packet_t packet;
  session_protocol_build_capabilities(columns, rows, &packet);
  return session_host_receive_packet(host, id, PACKET_TYPE_CLIENT_CAPABILITIES,
                                     &packet, sizeof(packet));
}

ASCIICHAT_API int asciichat_rust_v1_host_inject_rgb(session_host_t *host,
                                                    uint32_t client,
                                                    const uint8_t *pixels,
                                                    int width, int height) {
  const image_t view = {
      .w = width, .h = height, .pixels = (rgb_pixel_t *)pixels};
  return session_host_inject_frame(host, client, &view);
}
