/**
 * @file
 * @ingroup session
 */

/**
 * @brief 🏠 Server-side session hosting abstraction
 * @addtogroup session
 * @{
 *
 * This header provides the server-side session hosting abstraction,
 * encapsulating client management, connection acceptance, and event handling
 * for session hosts.
 *
 * CORE FEATURES:
 * ==============
 * - Server lifecycle management (start, stop)
 * - Client connection handling (add, remove, lookup)
 * - Callback-based event notification
 * - Encryption and authentication support
 *
 * USAGE:
 * ======
 * @code{.c}
 * // Define callbacks
 * void on_client_join(session_host_t *h, uint32_t id, void *data) {
 *     printf("Client %u joined\n", id);
 * }
 *
 * void on_frame(session_host_t *h, uint32_t id, const image_t *frame, void
 * *data) {
 *     // Process video frame from client
 * }
 *
 * // Create and start host
 * session_host_config_t config = {
 *     .port = 27224,
 *     .max_clients = 32,
 *     .callbacks = { .on_client_join = on_client_join, .on_frame_received =
 * on_frame }
 * };
 * session_host_t *h = session_host_create(&config);
 * session_host_start(h);
 *
 * // Run until stopped...
 *
 * // Cleanup
 * session_host_destroy(h);
 * @endcode
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common/limits.h>
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/network/packet/packet.h>
#include <ascii-chat/video/rgba/image.h>
#include <libplatform/terminal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Session Host Types
 * ============================================================================
 */

/**
 * @brief Opaque session host handle
 *
 * Manages server state, client connections, and event callbacks.
 * Created via session_host_create(), destroyed via session_host_destroy().
 *
 * @ingroup session
 */
typedef struct session_host session_host_t;

/**
 * @brief Snapshot of the address, identity, activity, and connection time for
 * one host client.
 *
 * Contains basic information about a connected client.
 *
 * @ingroup session
 */
typedef struct {
  /** @brief Unique client identifier */
  uint32_t client_id;

  /** @brief Client IP address */
  char ip_address[IP_ADDRESS_BUFFER_SIZE];

  /** @brief Client port */
  int port;

  /** @brief Client is currently streaming video */
  bool video_active;

  /** @brief Client is currently streaming audio */
  bool audio_active;

  /** @brief Connection timestamp (Unix time) */
  uint64_t connected_at;
} session_host_client_info_t;

/**
 * @brief Snapshot of the address, identity, activity, and connection time for
 * one host client
 * @brief Host-side event hooks for joins, departures, media, and errors.
 * @ingroup session
 */
typedef struct {
  /**
   * @brief Called when a client joins the session
   * @param h Host handle
   * @param client_id New client's ID
   * @param user_data User-provided context pointer
   */
  void (*on_client_join)(session_host_t *h, uint32_t client_id,
                         void *user_data);

  /**
   * @brief Called when a client leaves the session
   * @param h Host handle
   * @param client_id Departing client's ID
   * @param user_data User-provided context pointer
   */
  void (*on_client_leave)(session_host_t *h, uint32_t client_id,
                          void *user_data);

  /**
   * @brief Called when video frame received from a client
   * @param h Host handle
   * @param client_id Source client's ID
   * @param frame Video frame image
   * @param user_data User-provided context pointer
   */
  void (*on_frame_received)(session_host_t *h, uint32_t client_id,
                            const image_t *frame, void *user_data);

  /**
   * @brief Called when audio samples received from a client
   * @param h Host handle
   * @param client_id Source client's ID
   * @param samples Audio sample buffer (float format)
   * @param count Number of samples
   * @param user_data User-provided context pointer
   */
  void (*on_audio_received)(session_host_t *h, uint32_t client_id,
                            const float *samples, size_t count,
                            void *user_data);

  /**
   * @brief Called when an error occurs
   * @param h Host handle
   * @param error Error code
   * @param message Error message
   * @param user_data User-provided context pointer
   */
  void (*on_error)(session_host_t *h, asciichat_error_t error,
                   const char *message, void *user_data);
} session_host_callbacks_t;

/**
 * @brief Host-side event hooks for joins, departures, media, and errors
 * @brief Listener, capacity, security, and callback settings for a session
 * host.
 * @ingroup session
 */
typedef struct {
  /** @brief Port to listen on (default: 27224) */
  int port;

  /** @brief IPv4 address to bind to (NULL for any) */
  const char *ipv4_address;

  /** @brief IPv6 address to bind to (NULL for any) */
  const char *ipv6_address;

  /** @brief Maximum number of clients */
  int max_clients;

  /** @brief Enable encryption (default: true) */
  bool encryption_enabled;

  /** Start the configured native QUIC and HTTP/3 listeners with this host. */
  bool configured_quic_listeners;

  /** @brief Path to server identity key */
  const char *key_path;

  /** @brief Password for client authentication (optional) */
  const char *password;

  /** @brief Event callbacks */
  session_host_callbacks_t callbacks;

  /** @brief User-provided context pointer passed to callbacks */
  void *user_data;

  /** @brief Display context for local frame rendering (optional, can be NULL)
   */
  /**
   * @brief Listener, capacity, security, and callback settings for a session
   * host
   */
  struct session_display_ctx *display_context;
} session_host_config_t;

/* ============================================================================
 * Session Host Lifecycle Functions
 * @{
 */

/**
 * @brief Create a new session host
 * @param config Host configuration (must not be NULL)
 * @return Pointer to host handle, or NULL on failure
 *
 * Creates a session host with the specified configuration.
 * The host is not started until session_host_start() is called.
 *
 * @note Call session_host_destroy() to free resources when done.
 * @note On failure, sets asciichat_errno with error details.
 *
 * @ingroup session
 */
ASCIICHAT_API session_host_t *session_host_create(const session_host_config_t *config);

/** Set the host's receive capabilities before admitting peers (browser
 * WebCodecs). */
ASCIICHAT_API void session_host_set_video_decode_capabilities(session_host_t *host,
                                                uint32_t capabilities);

/**
 * @brief Destroy session host and free resources
 * @param host Host to destroy (can be NULL)
 *
 * Stops if running, disconnects all clients, and releases all resources.
 * Safe to call with NULL.
 *
 * @ingroup session
 */
ASCIICHAT_API asciichat_error_t session_host_destroy(session_host_t *host);

/** @} */

/* ============================================================================
 * Session Host Server Control Functions
 * @{
 */

/**
 * @brief Start accepting client connections
 * @param host Host handle (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Binds to the configured port and starts accepting connections.
 * This function may start background threads for connection handling.
 *
 * @ingroup session
 */
asciichat_error_t session_host_start(session_host_t *host);

/**
 * @brief Stop accepting connections and disconnect all clients
 * @param host Host handle (must not be NULL)
 *
 * Gracefully stops the server, disconnects all clients, and cleans up.
 *
 * @ingroup session
 */
asciichat_error_t session_host_stop(session_host_t *host);

/**
 * @brief Check if host is running
 * @param host Host handle (can be NULL)
 * @return true if running, false otherwise
 *
 * @ingroup session
 */
bool session_host_is_running(session_host_t *host);

/** @} */

/* ============================================================================
 * Session Host Client Management Functions
 * @{
 */

/** Register a transport-backed client. The same API accepts TCP, WebSocket,
 * and WebRTC. Ownership transfers only on success. NULL registers a participant
 * whose transport will be supplied later. on_client_join runs after admission.
 */
ASCIICHAT_API uint32_t session_host_add_client(session_host_t *host,
                                 acip_transport_t *transport,
                                 acip_transport_ownership_t ownership,
                                 const char *ip, int port);

/**
 * @brief Add a memory participant (host's own media)
 * @param host Host handle (must not be NULL)
 * @return Assigned participant ID on success, 0 on failure
 *
 * Registers a memory participant for the host's own webcam/audio. This allows
 * the host to participate in the session without network loopback. Media is
 * injected directly into the mixer via session_host_inject_frame().
 *
 * @note on_client_join callback is invoked on successful registration.
 * @note Only one memory participant per host is supported.
 *
 * @ingroup session
 */
ASCIICHAT_API uint32_t session_host_add_memory_participant(session_host_t *host);

/**
 * @brief Inject a video frame from memory participant
 * @param host Host handle (must not be NULL)
 * @param participant_id Memory participant ID
 * @param frame Video frame image (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Injects a video frame directly into the mixer from a memory participant.
 * This bypasses network I/O and is used when the host participates in the
 * session with their own webcam.
 *
 * @note Frame data is copied, so caller retains ownership.
 *
 * @ingroup session
 */
ASCIICHAT_API asciichat_error_t session_host_inject_frame(session_host_t *host,
                                            uint32_t participant_id,
                                            const image_t *frame);

/**
 * @brief Inject audio samples from memory participant
 * @param host Host handle (must not be NULL)
 * @param participant_id Memory participant ID
 * @param samples Audio sample buffer (float format, must not be NULL)
 * @param count Number of samples
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Injects audio samples directly into the mixer from a memory participant.
 * This bypasses network I/O and is used when the host participates in the
 * session with their own audio.
 *
 * @note Sample data is copied, so caller retains ownership.
 *
 * @ingroup session
 */
ASCIICHAT_API asciichat_error_t session_host_inject_audio(session_host_t *host,
                                            uint32_t participant_id,
                                            const float *samples, size_t count);

/**
 * @brief Remove a client by ID
 * @param host Host handle (must not be NULL)
 * @param client_id Client ID to remove
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Disconnects and removes a client from the session.
 *
 * @note on_client_leave callback is invoked before removal.
 *
 * @ingroup session
 */
ASCIICHAT_API asciichat_error_t session_host_remove_client(session_host_t *host,
                                             uint32_t client_id);

/**
 * @brief Find a client by ID
 * @param host Host handle (must not be NULL)
 * @param client_id Client ID to find
 * @param info Output client info structure (must not be NULL)
 * @return ASCIICHAT_OK on success, ERROR_NOT_FOUND if not found
 *
 * Retrieves information about a connected client.
 *
 * @ingroup session
 */
asciichat_error_t session_host_find_client(session_host_t *host,
                                           uint32_t client_id,
                                           session_host_client_info_t *info);

/**
 * @brief Get number of connected clients
 * @param host Host handle (can be NULL)
 * @return Number of connected clients, 0 if NULL
 *
 * @ingroup session
 */
int session_host_get_client_count(session_host_t *host);

/**
 * @brief Get list of all connected client IDs
 * @param host Host handle (must not be NULL)
 * @param ids Output array for client IDs (must not be NULL)
 * @param max_ids Maximum number of IDs to return (size of ids array)
 * @return Number of IDs written to array
 *
 * @ingroup session
 */
int session_host_get_client_ids(session_host_t *host, uint32_t *ids,
                                int max_ids);

/** @} */

/* ============================================================================
 * Session Host Broadcast Functions
 * @{
 */

/**
 * @brief Broadcast ASCII frame to all clients
 * @param host Host handle (must not be NULL)
 * @param frame ASCII frame data (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Sends an ASCII frame to all connected clients.
 *
 * @ingroup session
 */
asciichat_error_t session_host_broadcast_frame(session_host_t *host,
                                               const char *frame);

/**
 * @brief Send ASCII frame to a specific client
 * @param host Host handle (must not be NULL)
 * @param client_id Target client ID
 * @param frame ASCII frame data (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * @ingroup session
 */
asciichat_error_t session_host_send_frame(session_host_t *host,
                                          uint32_t client_id,
                                          const char *frame);

/** @} */

/* ============================================================================
 * Session Host Render Thread Functions
 * @{
 */

/**
 * @brief Set a native terminal display context for local frame rendering
 * @param host Host handle (must not be NULL)
 * @param display Display context for rendering frames locally (can be NULL to
 * disable)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Configures the host to render frames locally to the provided display context.
 * This allows the host to see its own rendered output during testing.
 * If display is NULL, local rendering is disabled.
 *
 * @note Can be called before or after render thread is started.
 *
 * @ingroup session
 */
ASCIICHAT_API asciichat_error_t session_host_set_display(session_host_t *host,
                                           struct session_display_ctx *display);

/** Rendering inputs for a local display backend. Palette is borrowed during the
 * render cycle. */
/**
 * @brief When code needs to work with session host render config, it keeps
 * `caps`, `palette`, `width`, `height` here instead of scattering it across
 * globals. Initialization establishes the handles and sizes; teardown must
 * release any allocation, lock, thread, or callback context recorded in those
 * fields.
 * @ingroup session
 */
typedef struct {
  terminal_capabilities_t caps;
  const char *palette;
  int width;
  int height;
} session_host_render_config_t;

/** Local output can use a registered client's capabilities/transport, or a
 * display backend.
 * @brief session host render target is intentionally a small, concrete record.
 * Fields such as `client_id`, `context` give callers the identity and current
 * value they need. It is normally borrowed from, or owned by, the surrounding
 * subsystem—not independently managed. Callbacks execute under the host client
 * lock and must not call host APIs.
 * @ingroup session
 */
typedef struct {
  uint32_t client_id;
  asciichat_error_t (*get_config)(void *context,
                                  session_host_render_config_t *config);
  void (*render_frame)(void *context, const char *frame, size_t size, int width,
                       int height);
  void *context;
} session_host_render_target_t;

/** Set local output on native or WASM hosts. NULL disables the local target.
 * A client target is rendered once and delivered through its existing
 * transport. A backend's context must outlive its registration.
 */
asciichat_error_t
session_host_set_render_target(session_host_t *host,
                               const session_host_render_target_t *target);

/**
 * @brief Start media rendering thread (video mixing and audio distribution)
 * @param host Host handle (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Starts the render thread which collects video frames from all participants,
 * generates mixed ASCII frames, and broadcasts them to all clients. Also
 * handles audio mixing and distribution.
 *
 * @note The host must be running before starting the render thread.
 * @note Call session_host_stop_render() to stop the thread.
 *
 * @ingroup session
 */
ASCIICHAT_API asciichat_error_t session_host_start_render(session_host_t *host);

/**
 * @brief Stop media rendering thread
 * @param host Host handle (must not be NULL)
 *
 * Gracefully stops the render thread and cleans up audio resources.
 *
 * @ingroup session
 */
ASCIICHAT_API void session_host_stop_render(session_host_t *host);

/** @} */

/* ============================================================================
 * Session Host Transport Functions (WebRTC Integration)
 * @{
 */

/**
 * @brief Forward declaration of ACIP transport
 *
 * Opaque transport interface for send/receive operations.
 * Used for WebRTC DataChannels, WebSockets, and other transports.
 *
 * @see acip_transport_t in network/acip/transport.h
 *
 * @ingroup session
 */
typedef struct acip_transport acip_transport_t;

/**
 * @brief Select a transport for a specific client in the host
 *
 * Selects the transport used for this client by all send/receive operations.
 * Detaching clears the selection; no backend-specific fallback is retained.
 *
 * @param host Host handle (must not be NULL)
 * @param client_id Client ID whose transport should be replaced
 * @param transport Selected transport, or NULL to detach without a fallback
 * @param ownership Responsibility for destroying the selected transport
 * @return ASCIICHAT_OK on success, ERROR_NOT_FOUND if client not found, other
 * error on failure
 *
 * @note Replacing an owned transport destroys it. Ownership transfers only on
 * success.
 *
 * @ingroup session
 */
asciichat_error_t
session_host_set_client_transport(session_host_t *host, uint32_t client_id,
                                  acip_transport_t *transport,
                                  acip_transport_ownership_t ownership);

/**
 * @brief Get the current transport for a specific client in the host
 *
 * Returns the currently active transport, regardless of its backend.
 *
 * @param host Host handle (must not be NULL)
 * @param client_id Client ID whose transport should be retrieved
 * @return Borrowed transport pointer, NULL if no transport is registered or
 * client not found
 *
 * @ingroup session
 */
acip_transport_t *session_host_get_client_transport(session_host_t *host,
                                                    uint32_t client_id);

/**
 * @brief Check if a specific client has an active ACIP transport
 *
 * Includes TCP, WebRTC, and WebSocket transports.
 *
 * @param host Host handle (must not be NULL)
 * @param client_id Client ID to check
 * @return true if a transport is set, false otherwise
 *
 * @ingroup session
 */
bool session_host_client_has_transport(session_host_t *host,
                                       uint32_t client_id);

/** @} */

/** @} */

/** Process a packet delivered by an event-driven transport. */
ASCIICHAT_API asciichat_error_t session_host_receive_packet(session_host_t *host,
                                              uint32_t client_id,
                                              packet_type_t type,
                                              const void *data, size_t len);
/** Run one shared host video cycle without starting a thread. */
ASCIICHAT_API asciichat_error_t session_host_render_video(session_host_t *host);

asciichat_error_t session_host_accept_peer(session_host_t *,
                                           acip_transport_t *);
/** Mix and distribute one 20 ms audio frame without starting a thread. */
ASCIICHAT_API asciichat_error_t session_host_render_audio(session_host_t *host);

#ifdef __cplusplus
}
#endif
