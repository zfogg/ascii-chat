/**
 * @weakgroup session
 * @{
 */

/**
 * @file
 * @ingroup session
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/buffer.h>
#include <ascii-chat/network/acip/client.h>
#include <ascii-chat/network/acip/settings.h>
#include <libplatform/terminal.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Callbacks borrow decoded buffers for the duration of the call. Device and UI
 * ownership remain with the mode; one receive worker owns this protocol state.
 */
typedef struct {
  asciichat_error_t (*on_frame)(const ascii_frame_packet_t *header,
                                const char *text, void *context);
  asciichat_error_t (*on_samples)(const float *samples, size_t count,
                                  void *context);
  asciichat_error_t (*decode_opus)(const void *data, size_t length,
                                   float *samples, size_t capacity,
                                   size_t *decoded, void *context);
  void (*on_audio_packet)(size_t length, void *context);
  void *context;
  bool terminal_output; // Drop valid obsolete geometry during terminal/settings
                        // resize transitions.
  buffer_workspace_t *frame_workspace; // Optional; receive worker owns it
                                       // through callback completion.
  /**
   */
} session_protocol_media_t;

/**
 * @brief session protocol media keeps the values that move through the
 * subsystem: `context`, `terminal_output`, `frame_workspace`. Some members are
 * pointers into caller- or subsystem-owned memory, so lifetime follows the API
 * that populated them rather than the struct copy itself.
 */
typedef struct {
  acip_transport_t *transport; // Borrowed until the receive worker joins.
  acip_client_session_t client_session;
  session_protocol_media_t media;
  acip_client_callbacks_t control;
  asciichat_error_t callback_result;
  uint64_t packets_received;
  uint64_t frames_received;
  uint64_t frames_skipped_viewport;
  render_dimensions_packet_t
      pending_dimensions; // Announced, awaiting its frame.
  render_dimensions_packet_t received_dimensions; // Latest validated geometry.
  render_dimensions_packet_t
      rendered_dimensions;   // Published only at presentation.
  uint32_t rendered_effects; // Validated FRAME_RENDER_CONTRACT_* flags.
  uint64_t audio_packets_received;
  uint32_t active_client_count;
  bool server_state_initialized;
  bool layout_changed;
  uint32_t settings_request;
  uint32_t settings_revision;
  uint32_t settings_status;
  acip_render_settings_t effective_render_settings;
  /**
   * @brief This is the handoff point for session protocol. Callers fill
   * `transport`, `media`, `control`, `callback_result` before passing it on;
   * consumers read the values during the operation and return ownership only
   * where the member contract explicitly says they do.
   */
} session_protocol_t;

ASCIICHAT_API void session_protocol_init(session_protocol_t *protocol,
                                         acip_transport_t *transport,
                                         session_protocol_media_t media,
                                         acip_client_callbacks_t control);
/* Dispatch borrows its payload from the shared connection executor. */
ASCIICHAT_API asciichat_error_t
session_protocol_dispatch(session_protocol_t *protocol, packet_type_t type,
                          const void *payload, size_t length);

/* Physical capability advertisement for the initial join. */
ASCIICHAT_API void
session_protocol_build_capabilities(unsigned short width, unsigned short height,
                                    terminal_capabilities_packet_t *packet);
typedef asciichat_error_t (*session_protocol_send_settings_fn)(
    const options_t *values, uint32_t request, void *context);
/* Call on the connection owner thread. UI publishes automatic dimensions
 * through options. Each connection retains its own last successfully advertised
 * size; failed sends are retried. */
ASCIICHAT_API asciichat_error_t session_protocol_update_settings(
    terminal_size_t *advertised, uint64_t *advertised_revision,
    session_protocol_send_settings_fn send, void *context);

#ifdef __cplusplus
}
#endif

/** @} */
