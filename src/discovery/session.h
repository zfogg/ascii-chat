/**
 * @weakgroup discovery
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define DISCOVERY_SESSION_ACDS_ADDRESS_BUFFER_SIZE 64
#define DISCOVERY_SESSION_ACDS_URL_BUFFER_SIZE 512

#include <ascii-chat/api.h>
#include <ascii-chat/crypto/handshake/common.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/network/acip/acds_sizes.h>
#include <ascii-chat/network/connection.h>
/**
 * @file
 * @ingroup discovery
 * @brief Discovery session flow management
 *
 * Manages the complete discovery session lifecycle:
 * 1. Connect to ACDS
 * 2. Create or join session
 * 3. NAT negotiation (if needed)
 * 4. Transition to host or participant role
 * 5. Handle host migration
 */

#pragma once
#include <ascii-chat/crypto/handshake/common.h>

#include "negotiate.h"
#include "session/host.h"
#include "session/participant.h"
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/discovery/strings.h>
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/network/webrtc/stun.h>
#include <ascii-chat/network/webrtc/turn.h>
#include <libplatform/compiler.h>
#include <libplatform/mutex.h>
#include <libplatform/socket.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <options/options.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief When code needs to work with host liveness, it keeps
 * `last_ping_sent_ms`, `last_pong_received_ms`, `consecutive_failures`,
 * `max_failures` here instead of scattering it across globals. Initialization
 * establishes the handles and sizes; teardown must release any allocation,
 * lock, thread, or callback context recorded in those fields.
 * @brief Host liveness detection state
 *
 * Participants periodically ping the host to detect disconnects.
 * After 3 consecutive ping failures (10s timeout each), host migration is
 * triggered.
 */
typedef struct {
  uint64_t last_ping_sent_ms; ///< Timestamp of last ping sent (monotonic)
  atomic_t
      last_pong_received_ms; ///< Timestamp of last pong received (monotonic)
  uint32_t consecutive_failures; ///< Number of consecutive ping failures
  uint32_t max_failures; ///< Threshold for triggering migration (default: 3)
  uint64_t ping_interval_ms; ///< Time between pings (default: 3000ms)
  uint64_t timeout_ms;       ///< Timeout for ping response (default: 10000ms)
  bool ping_in_flight;       ///< True if waiting for pong
} host_liveness_t;

/**
 * @brief Callback to check if session should exit
 *
 * Called periodically during blocking operations (e.g., ACDS connect, join).
 * Should return true to gracefully cancel the current operation.
 *
 * @param user_data Opaque pointer provided by caller
 * @return true to cancel operation, false to continue
 */
typedef bool (*discovery_should_exit_fn)(void *user_data);

/**
 * @brief Discovery session state
 */
typedef enum {
  DISCOVERY_STATE_INIT,             ///< Initial state
  DISCOVERY_STATE_CONNECTING_ACDS,  ///< Connecting to ACDS
  DISCOVERY_STATE_CREATING_SESSION, ///< Creating new session
  DISCOVERY_STATE_JOINING_SESSION,  ///< Joining existing session
  DISCOVERY_STATE_WAITING_PEER,     ///< Waiting for peer to join (initiator)
  DISCOVERY_STATE_NEGOTIATING,      ///< NAT negotiation in progress
  DISCOVERY_STATE_STARTING_HOST,    ///< Starting as host
  DISCOVERY_STATE_CONNECTING_HOST,  ///< Connecting to host as participant
  DISCOVERY_STATE_ACTIVE,           ///< Session active (call in progress)
  DISCOVERY_STATE_MIGRATING,        ///< Host migration in progress
  DISCOVERY_STATE_FAILED,           ///< Session failed
  DISCOVERY_STATE_ENDED             ///< Session ended
} discovery_state_t;

/**
 * @brief Discovery session context
 */
typedef struct {
  // State
  discovery_state_t state;
  asciichat_error_t error;
  uint64_t waiting_peer_start_ns; ///< Timestamp when entered WAITING_PEER state
                                  ///< (for timeout)

  // Session info
  uint8_t session_id[SESSION_ID_SIZE];
  uint8_t participant_id[SESSION_ID_SIZE];
  uint8_t initiator_id[SESSION_ID_SIZE];
  char session_string[SESSION_STRING_BUFFER_SIZE];
  char password[ACIP_PASSWORD_SIZE]; ///< Session password used when joining
                                     ///< password-protected sessions
  bool is_initiator;
  bool is_host;
  bool join_only;    ///< Skip host candidacy for a short-lived participant.
  bool direct_tcp;   ///< Use the disclosed host endpoint when joining.
  bool host_elected; ///< True if we've been elected as host (even if waiting
                     ///< for peer)

  // Identity keys (Ed25519) - Multi-key support
  uint8_t
      identity_pubkey[ED25519_PUBLIC_KEY_SIZE]; ///< Ed25519 public key for this
                                                ///< participant (primary key)
  uint8_t identity_seckey[ED25519_PRIVATE_KEY_SIZE]; ///< Ed25519 secret key for
                                                     ///< signing (primary key)

  // Multi-key support: all identity keys for multi-key handshake
  uint8_t identity_pubkeys[MAX_SESSION_KEYS]
                          [ED25519_PUBLIC_KEY_SIZE]; ///< All public keys for
                                                     ///< multi-key protocol
  uint8_t identity_seckeys[MAX_SESSION_KEYS]
                          [ED25519_PRIVATE_KEY_SIZE]; ///< Matching Ed25519
                                                      ///< signing keys
  size_t num_identity_keys; ///< Number of identity keys loaded

  // ACDS connection
  network_connection_t *acds_connection;
  acip_transport_t
      *acds_transport; ///< Persistent transport for ACDS communication
  uint64_t
      last_acds_keepalive_ns; ///< Last keepalive sent to the discovery service
  char acds_address[DISCOVERY_SESSION_ACDS_ADDRESS_BUFFER_SIZE];
  uint16_t acds_port;
  char acds_url
      [DISCOVERY_SESSION_ACDS_URL_BUFFER_SIZE]; ///< ACDS WebSocket URL (ws://
                                                ///< or wss://, if set uses
                                                ///< WebSocket instead of TCP)

  // Host info (when not us)
  uint8_t host_id[SESSION_ID_SIZE];
  char host_address[ACIP_ADDRESS_SIZE];
  uint16_t host_port;
  uint8_t session_type; ///< 0 = DIRECT_TCP, 1 = WEBRTC

  // WebRTC credentials (for WebRTC sessions)
  char turn_username[ACIP_TURN_AUTH_SIZE];
  char turn_password[ACIP_PASSWORD_SIZE];

  // Negotiation (initial host negotiation)
  negotiate_ctx_t negotiate;

  // Optional NAT hint for fresh measured handoff probes
  nat_quality_t cached_nat_quality;
  bool nat_quality_cached;
  uint64_t nat_quality_measured_ms;

  // NAT detection threading (non-blocking background detection)
  platform_thread_t nat_detection_thread;
  bool nat_detection_thread_started;
  bool nat_detection_completed; ///< Protected by nat_quality_mutex
  bool nat_detection_attempted;
  uint64_t nat_detection_last_attempt_ms;
  mutex_t nat_quality_mutex;

  // Host liveness detection (participants only)
  host_liveness_t liveness;

  uint64_t handoff_last_sample_ms;
  uint32_t handoff_sequence;
  uint32_t handoff_generation;
  bool handoff_pending;
  bool host_authority_received;
  uint32_t host_authority_generation;
  uint32_t host_authority_sequence;

  uint64_t host_loss_detected_ms; ///< Local deadline origin while awaiting ACDS
                                  ///< recovery

  // WebRTC support (NEW)
  /**
   * @brief The useful part of discovery session is in `state`, `error`,
   * `waiting_peer_start_ns`, `is_initiator`: together they describe what is
   * pending, who owns it, and how much data is valid. Keep the object with its
   * parent operation and use the parent cleanup path.
   */
  struct webrtc_peer_manager
      *peer_manager; ///< WebRTC peer connection manager (NULL for TCP sessions)
  bool webrtc_transport_ready; ///< True when DataChannel is open and transport
                               ///< created
  bool webrtc_connection_initiated; ///< True when we've called
                                    ///< webrtc_peer_manager_connect()
  int webrtc_retry_attempt; ///< Current retry attempt number (0 = initial, 1+ =
                            ///< retries)
  uint64_t webrtc_last_attempt_time_ms; ///< Timestamp of last connection
                                        ///< attempt (monotonic time)
  uint64_t
      webrtc_disconnected_since_ms; ///< Start of a transient peer disconnection

  // WebRTC ICE servers (for STUN/TURN support)
  // These must be stored in the session to keep memory valid for peer manager
  // lifetime Forward declare - actual types defined in network/webrtc/stun.h
  // and network/webrtc/turn.h
  stun_server_t *stun_servers; ///< STUN servers from ACDS
  size_t stun_count;           ///< Number of STUN servers
  turn_server_t *turn_servers; ///< TURN servers from ACDS
  size_t turn_count;           ///< Number of TURN servers

  // Role contexts (only one is active at a time)
  session_host_t *host_ctx;
  session_participant_t *participant_ctx;
  acip_transport_t *host_control_transport; ///< Host control connection
                                            ///< retained during WebRTC media.
  network_connection_t *host_control_connection; ///< Ownership transferred with
                                                 ///< the control connection.

  // Callbacks for state changes
  void (*on_state_change)(discovery_state_t new_state, void *user_data);
  void (*on_session_ready)(const char *session_string, void *user_data);
  void (*on_error)(asciichat_error_t error, const char *message,
                   void *user_data);
  void *callback_user_data;

  // Exit callback for graceful shutdown during blocking operations
  discovery_should_exit_fn should_exit_callback;
  void *exit_callback_data;
} discovery_session_t;

/**
 * @brief Configuration for discovery session
 */
typedef struct {
  // ACDS server
  const char *acds_address; ///< ACDS address (default: "127.0.0.1")
  uint16_t acds_port;       ///< ACDS port (default: 27225)
  const char *acds_url;     ///< ACDS WebSocket URL (ws:// or wss://, mutually
                            ///< exclusive with acds_port)

  // Session to join (NULL = create new)
  const char *session_string; ///< Session string to join (or NULL to create)
  const char *password;       ///< Session password (optional)
  bool join_only;             ///< Join as a participant and never start a host.
  bool direct_tcp; ///< Join over TCP when the host discloses its address.

  // Local server config (if we become host)
  uint16_t local_port; ///< Local port for hosting (default: 27224)

  // Callbacks
  void (*on_state_change)(discovery_state_t new_state, void *user_data);
  void (*on_session_ready)(const char *session_string, void *user_data);
  void (*on_error)(asciichat_error_t error, const char *message,
                   void *user_data);
  void *callback_user_data;

  // Exit callback for graceful shutdown during blocking operations
  discovery_should_exit_fn should_exit_callback;
  void *exit_callback_data;
  /**
   */
} discovery_config_t;

/**
 * @brief Configuration for discovery session
 * @brief Create a new discovery session
 * @param config Session configuration
 * @return New session or NULL on error
 */
ASCIICHAT_API discovery_session_t *discovery_session_create(const discovery_config_t *config);

/**
 * @brief Destroy discovery session and free resources
 * @param session Session to destroy
 */
ASCIICHAT_API asciichat_error_t discovery_session_destroy(discovery_session_t *session);

/**
 * @brief Start the discovery session
 *
 * Connects to ACDS and either creates or joins a session.
 *
 * @param session Session context
 * @return ASCIICHAT_OK on success
 */
ASCIICHAT_API asciichat_error_t discovery_session_start(discovery_session_t *session);

/**
 * @brief Process session events (call in main loop)
 *
 * Handles incoming ACDS messages, negotiation, and state transitions.
 *
 * @param session Session context
 * @param timeout_ns Max time to wait for events in nanoseconds (0 =
 * non-blocking)
 * @return ASCIICHAT_OK on success, error on failure
 */
ASCIICHAT_API asciichat_error_t discovery_session_process(discovery_session_t *session,
                                            int64_t timeout_ns);

/**
 * @brief Stop the discovery session
 * @param session Session context
 */
ASCIICHAT_API void discovery_session_stop(discovery_session_t *session);

/**
 * @brief Get current session state
 * @param session Session context
 * @return Current state
 */
discovery_state_t
discovery_session_get_state(const discovery_session_t *session);

/**
 * @brief Check if session is active (call in progress)
 * @param session Session context
 * @return True if active
 */
ASCIICHAT_API bool discovery_session_is_active(const discovery_session_t *session);

/**
 * @brief Get session string
 * @param session Session context
 * @return Session string or NULL if not yet assigned
 */
const char *discovery_session_get_string(const discovery_session_t *session);

/**
 * @brief Check if we are the host
 * @param session Session context
 * @return True if we are hosting
 */
ASCIICHAT_API bool discovery_session_is_host(const discovery_session_t *session);

/**
 * @brief Get host context (if we are host)
 * @param session Session context
 * @return Host context or NULL
 */
ASCIICHAT_API session_host_t *discovery_session_get_host(discovery_session_t *session);

/**
 * @brief Get participant context (if we are participant)
 * @param session Session context
 * @return Participant context or NULL
 */
ASCIICHAT_API session_participant_t *
discovery_session_get_participant(discovery_session_t *session);

/**
 * @brief Detect host disconnect (check connection status)
 * @param session Session context
 * @return ASCIICHAT_OK if host alive, error if disconnected
 */
asciichat_error_t
discovery_session_check_host_alive(discovery_session_t *session);

/** Record a host reply using the same clock as liveness deadlines. */
ASCIICHAT_API void discovery_session_host_pong(discovery_session_t *session);

/**
 * @brief Report host disconnect and await the ACDS recovery decision
 * @param session Session context
 * @param disconnect_reason Reason code for disconnect
 * @return ASCIICHAT_OK if the host loss report was sent
 */
ASCIICHAT_API asciichat_error_t
discovery_session_handle_host_disconnect(discovery_session_t *session,
                                         uint32_t disconnect_reason);

#ifdef __cplusplus
}
#endif

/** Apply a committed role change after media workers have stopped. */
ASCIICHAT_API asciichat_error_t discovery_session_apply_handoff(discovery_session_t *session);

/** @} */
