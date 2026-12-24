

/* Storage capacities in elements; text buffers include the terminating NUL. */

#include <ascii-chat/common.h>
#include <ascii-chat/common/limits.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/network/acip/acds_sizes.h>
#include <ascii-chat/network/connection.h>
#pragma once

/**
 * @file network/acip/acds_client.h
 * @brief ACIP client-side protocol library and ACDS client connection API
 * @ingroup acip
 * @addtogroup acds_client
 * @ingroup module_acds
 * @{
 *
 * If you are writing a client, this is the moment where a human-readable
 * session name becomes a real connection. The client opens one authenticated
 * ACIP connection to ACDS, asks what a session means, and—after the user has
 * proved they are allowed to join—receives the endpoint information needed to
 * connect to the host. ACDS coordinates that hand-off; it never carries the
 * video or audio itself.
 *
 * # ACDS Client Protocol
 *
 * ## Protocol Overview
 * - **Transport**: TCP (default port 27225, configurable)
 * - **Protocol**: ACIP binary protocol (not HTTP/JSON)
 * - **Packet Format**: packet_header_t + payload (see network/acip/protocol.h)
 * - **Authentication**: Ed25519 identity signatures and the configured crypto
 * policy
 * - **Encryption**: ACIP session protection negotiated on the discovery
 * connection
 * - **Validation**: CRC32 checksum on every packet payload
 *
 * ## Session Lifecycle (Client Perspective)
 * 1. **Discovery** (Optional): Lookup existing session by string
 *    - Send: SESSION_LOOKUP packet with session_string
 *    - Recv: SESSION_INFO packet with session metadata (no connection details)
 *
 * 2. **Creation** (Host): Create new session and become host
 *    - Send: SESSION_CREATE packet with host public key + signature
 *    - Recv: SESSION_CREATED packet with session_id, participant_id, STUN/TURN
 * servers
 *    - Server assigns participant ID and tracks session in database
 *
 * 3. **Join** (Guest): Connect to existing session
 *    - Send: SESSION_JOIN packet with credentials (password or identity)
 *    - Recv: SESSION_JOINED packet with server address, TURN credentials
 *    - Server verifies credentials and reveals IP:port to authenticated client
 *
 * 4. **P2P Negotiation** (Discovery Mode):
 *    - Send/Recv: WEBRTC_SDP packets for offer/answer
 *    - Send/Recv: WEBRTC_ICE packets for candidate exchange
 *    - Negotiate best connection (host election if no host exists)
 *
 * 5. **Disconnect**: Leave session cleanly
 *    - Send: SESSION_LEAVE packet
 *    - Recv: SESSION_END notification when all participants leave
 *
 * ## Packet Type Summary
 * - SESSION_CREATE (6000): Host creates new session
 * - SESSION_CREATED (6001): Discovery confirms creation
 * - SESSION_LOOKUP (6002): Client queries for session
 * - SESSION_INFO (6003): Discovery returns metadata
 * - SESSION_JOIN (6004): Guest requests to join
 * - SESSION_JOINED (6005): Discovery confirms join with details
 * - SESSION_LEAVE (6006): Client notifies disconnect
 * - SESSION_END (6007): Discovery notifies session closed
 * - WEBRTC_SDP (6009): P2P session description
 * - WEBRTC_ICE (6010): P2P ICE candidate
 *
 * ## Connection Configuration
 * The acds_client_config_t structure specifies:
 * - Server address (IPv4, IPv6, or hostname)
 * - Server port (default: 27225)
 * - Timeout (connection timeout in milliseconds)
 * - Optional callback for graceful shutdown
 *
 * A minimal lookup-and-join flow looks like this:
 * @code{.c}
 * acds_client_t client = {0};
 * acds_client_config_t config;
 * acds_client_config_init_defaults(&config);
 *
 * if (acds_client_connect(&client, &config) == ASCIICHAT_OK) {
 *   acds_session_lookup_result_t info = {0};
 *   if (acds_session_lookup(&client, "happy-sunset-ocean", &info) ==
 * ASCIICHAT_OK && info.found) {
 *     // Fill acds_session_join_params_t with the participant
 * identity/password.
 *     // The successful join result contains the host endpoint and session
 * type.
 *   }
 *   acds_client_disconnect(&client);
 * }
 * @endcode
 *
 * **ACIP Protocol Overview:**
 * - Binary TCP protocol (not HTTP/JSON)
 * - Packet-based with CRC32 validation
 * - Ed25519 identity signatures (alternative to password auth)
 * - Optional password protection
 * - UUID identifiers for sessions and participants (16 bytes each)
 *
 * **Primary Use Case:**
 * Connecting to ACDS (ascii-chat Discovery Service) servers for
 * session discovery and WebRTC peer coordination.
 *
 * **Integration:**
 * This library is part of libasciichat and can be used by any
 * application needing ACIP/ACDS integration.
 *
 * @see network/acip/acds.h for ACDS message structures
 * @see network/acip/protocol.h for ACIP packet types and protocol version
 * @see network/acip/transport.h for transport abstraction layer
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 * @version 1.0 (ACDS Client API)
 * @}
 */

#include "../../asciichat_errno.h"
#include "../../crypto/handshake/common.h"
#include "../../crypto/policy.h"
#include "../../network/acip/acds.h"
#include "../../network/acip/transport.h"
#include <libplatform/socket.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================
// ACDS Client Configuration
// ============================================================================

// Forward declaration of callback type from parallel_connect.h
typedef bool (*parallel_connect_should_exit_fn)(void *user_data);

/**
 * @brief acds client config is intentionally a small, concrete record. Fields
 * such as `server_port`, `timeout_ms`, `security_policy`, `identity_key` give
 * callers the identity and current value they need. It is normally borrowed
 * from, or owned by, the surrounding subsystem—not independently managed.
 * @brief acds client keeps the values that move through the subsystem:
 * `config`, `connected`, `transport`, `connection`. Some members are pointers
 * into caller- or subsystem-owned memory, so lifetime follows the API that
 * populated them rather than the struct copy itself.
 * @brief Session creation request parameters
 * @brief Values returned after ACDS creates a session. The expiry timestamp
 * tells the caller how long the discovery record remains valid; the identifier
 * and endpoint details are copied into connection state before this temporary
 * result is released.
 * @brief Session join parameters
 * @brief Outcome of an ACDS join request. `success` controls whether the
 * session type, server port, and error fields are meaningful; callers inspect
 * the response, copy endpoint details they need, and discard the temporary
 * result.
 * @brief Result returned by ACDS for a session-string lookup. `found` gates the
 * remaining fields; capabilities, participant counts, password/verification
 * requirements, and creation/expiry timestamps describe the session a client
 * may join.
 * @brief ACDS client connection configuration
 */
typedef struct {
  char server_address[HOSTNAME_BUFFER_SIZE]; ///< ACDS server address (e.g.,
                                             ///< "discovery.ascii.chat" or
                                             ///< "127.0.0.1")
  uint16_t server_port; ///< ACDS server port (default: 27225)
  uint32_t timeout_ms;  ///< Connection timeout in milliseconds
  crypto_policy_t
      security_policy; ///< Signaling policy, independent of peer media policy
  const char *identity_key; ///< Optional private identity key path, borrowed
                            ///< during connect

  // Optional: callback to check if connection should be abandoned (e.g.,
  // shutdown signal)
  parallel_connect_should_exit_fn should_exit_callback;
  void *callback_data;
} acds_client_config_t;

/**
 * @brief ACDS client connection handle
 */
typedef struct {
  acds_client_config_t config;
  bool connected; ///< Connection status
  acip_transport_t
      *transport; ///< Transport used for the initial crypto handshake
  network_connection_t *connection;
  crypto_handshake_context_t *handshake_ctx; ///< Borrowed from connection owner
} acds_client_t;

// ============================================================================
// Connection Management
// ============================================================================

/**
 * @brief Connect to ACDS server
 *
 * Establishes TCP connection to the discovery server.
 *
 * @param client Client handle (output)
 * @param config Connection configuration
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t acds_client_connect(acds_client_t *client,
                                      const acds_client_config_t *config);

/**
 * @brief Disconnect from ACDS server
 *
 * Closes the connection and cleans up resources.
 *
 * @param client Client handle
 */
void acds_client_disconnect(acds_client_t *client);

// ============================================================================
// Session Management
// ============================================================================

/**
 * @brief Session creation request parameters
 */
typedef struct {
  uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE];  ///< Ed25519 public key
                                                     ///< (host identity)
  uint8_t identity_seckey[ED25519_PRIVATE_KEY_SIZE]; ///< Ed25519 secret key
                                                     ///< (for signing)
  uint8_t capabilities;              ///< Bit 0: video, Bit 1: audio
  uint8_t max_participants;          ///< Maximum participants (1-128)
  bool has_password;                 ///< Password protection enabled
  char password[ACIP_PASSWORD_SIZE]; ///< Optional password (if has_password)
  bool acds_expose_ip;               ///< Explicitly allow public IP disclosure
                                     ///< (--acds-expose-ip opt-in)
  uint8_t
      session_type; ///< acds_session_type_t: 0=DIRECT_TCP (default), 1=WEBRTC
  const char
      *reserved_string; ///< Optional reserved string (NULL = auto-generate)
  char server_address[ACIP_ADDRESS_SIZE]; ///< Server address where clients
                                          ///< should connect
  uint16_t server_port; ///< Server port where clients should connect
  uint16_t quic_port;
  char webtransport_url[512];
} acds_session_create_params_t;

/**
 * @brief Session creation result
 */
typedef struct {
  char session_string[ACIP_MAX_SESSION_STRING_LEN +
                      1]; ///< Generated session string (null-terminated)
  uint8_t session_id[SESSION_ID_SIZE]; ///< Session UUID
  uint64_t expires_at;                 ///< Expiration timestamp (Unix ms)
} acds_session_create_result_t;

/**
 * @brief Create a new session on the discovery server
 *
 * Sends SESSION_CREATE packet and receives SESSION_CREATED response.
 *
 * @param client Connected ACDS client
 * @param params Session creation parameters
 * @param result Session creation result (output)
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t
acds_session_create(acds_client_t *client,
                    const acds_session_create_params_t *params,
                    acds_session_create_result_t *result);

/**
 * @brief Session lookup result
 *
 * NOTE: Does NOT include server connection information (IP/port).
 * Server address is only revealed after successful authentication via
 * acds_session_join().
 */
typedef struct {
  bool found;                                   ///< Session exists
  uint8_t session_id[SESSION_ID_SIZE];          ///< Session UUID (if found)
  uint8_t host_pubkey[ED25519_PUBLIC_KEY_SIZE]; ///< Host's Ed25519 public key
  uint8_t capabilities;                         ///< Session capabilities
  uint8_t max_participants;                     ///< Maximum participants
  uint8_t current_participants;                 ///< Current participant count
  bool has_password;                            ///< Password required to join
  uint64_t created_at;        ///< Creation timestamp (Unix ms)
  uint64_t expires_at;        ///< Expiration timestamp (Unix ms)
  bool require_server_verify; ///< ACDS policy: server must verify client
                              ///< identity
  bool require_client_verify; ///< ACDS policy: client must verify server
                              ///< identity
} acds_session_lookup_result_t;

/**
 * @brief Look up session by string
 *
 * Sends SESSION_LOOKUP packet and receives SESSION_INFO response.
 *
 * @param client Connected ACDS client
 * @param session_string Session string to look up
 * @param result Lookup result (output)
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t acds_session_lookup(acds_client_t *client,
                                      const char *session_string,
                                      acds_session_lookup_result_t *result);

/**
 * @brief Session join parameters
 */
typedef struct {
  const char *session_string;                        ///< Session to join
  uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE];  ///< Participant's Ed25519
                                                     ///< public key
  uint8_t identity_seckey[ED25519_PRIVATE_KEY_SIZE]; ///< Ed25519 secret key
                                                     ///< (for signing)
  bool has_password;                                 ///< Password provided
  char password[ACIP_PASSWORD_SIZE]; ///< Password (if has_password)
} acds_session_join_params_t;

/**
 * @brief Session join result
 *
 * Server connection information is ONLY included after successful
 * authentication. This prevents IP address leakage to unauthenticated clients.
 */
typedef struct {
  bool success;                            ///< Join succeeded
  uint8_t participant_id[SESSION_ID_SIZE]; ///< Participant UUID (if success)
  uint8_t session_id[SESSION_ID_SIZE];     ///< Session UUID (if success)
  uint8_t error_code;                      ///< Error code (if !success)
  char error_message[ACIP_ERROR_MESSAGE_SIZE +
                     1]; ///< Error message (if !success, null-terminated)
  uint8_t session_type;  ///< acds_session_type_t: 0=DIRECT_TCP, 1=WEBRTC (if
                         ///< success)
  char server_address[ACIP_ADDRESS_SIZE +
                      1]; ///< Server IP/hostname (if success, null-terminated)
  uint16_t server_port;   ///< Server port (if success)
} acds_session_join_result_t;

/**
 * @brief Join an existing session
 *
 * Sends SESSION_JOIN packet and receives SESSION_JOINED response.
 *
 * @param client Connected ACDS client
 * @param params Join parameters
 * @param result Join result (output)
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t acds_session_join(acds_client_t *client,
                                    const acds_session_join_params_t *params,
                                    acds_session_join_result_t *result);

// ============================================================================
// Cryptographic Signature Helpers
// ============================================================================

/**
 * @brief Sign a SESSION_CREATE message
 *
 * Computes Ed25519 signature over: type || timestamp || capabilities ||
 * max_participants
 *
 * @param identity_seckey Ed25519 secret key (64 bytes)
 * @param timestamp Unix milliseconds timestamp
 * @param capabilities Capabilities bitfield
 * @param max_participants Maximum participants (1-128)
 * @param signature_out Output buffer for signature (64 bytes)
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t acds_sign_session_create(
    const uint8_t identity_seckey[ED25519_PRIVATE_KEY_SIZE], uint64_t timestamp,
    uint8_t capabilities, uint8_t max_participants,
    uint8_t signature_out[ED25519_SIGNATURE_SIZE]);

/**
 * @brief Verify SESSION_CREATE signature
 *
 * Verifies Ed25519 signature matches the message fields.
 *
 * @param identity_pubkey Ed25519 public key (32 bytes)
 * @param timestamp Unix milliseconds timestamp
 * @param capabilities Capabilities bitfield
 * @param max_participants Maximum participants
 * @param signature Signature to verify (64 bytes)
 * @return ASCIICHAT_OK if valid, ERROR_CRYPTO_VERIFY_FAILED if invalid
 */
asciichat_error_t acds_verify_session_create(
    const uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE], uint64_t timestamp,
    uint8_t capabilities, uint8_t max_participants,
    const uint8_t signature[ED25519_SIGNATURE_SIZE]);

/**
 * @brief Sign a SESSION_JOIN message
 *
 * Computes Ed25519 signature over: type || timestamp || session_string
 *
 * @param identity_seckey Ed25519 secret key (64 bytes)
 * @param timestamp Unix milliseconds timestamp
 * @param session_string Session string (null-terminated)
 * @param signature_out Output buffer for signature (64 bytes)
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t
acds_sign_session_join(const uint8_t identity_seckey[ED25519_PRIVATE_KEY_SIZE],
                       uint64_t timestamp, const char *session_string,
                       uint8_t signature_out[ED25519_SIGNATURE_SIZE]);

/**
 * @brief Verify SESSION_JOIN signature
 *
 * Verifies Ed25519 signature matches the message fields.
 *
 * @param identity_pubkey Ed25519 public key (32 bytes)
 * @param timestamp Unix milliseconds timestamp
 * @param session_string Session string (null-terminated)
 * @param signature Signature to verify (64 bytes)
 * @return ASCIICHAT_OK if valid, ERROR_CRYPTO_VERIFY_FAILED if invalid
 */
asciichat_error_t
acds_verify_session_join(const uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE],
                         uint64_t timestamp, const char *session_string,
                         const uint8_t signature[ED25519_SIGNATURE_SIZE]);

/**
 * @brief Check if timestamp is within acceptable window
 *
 * Validates timestamp is recent (within window_seconds of current time) and not
 * in the future.
 *
 * @param timestamp_ms Unix milliseconds timestamp
 * @param window_seconds Acceptable age window (e.g., 300 for 5 minutes)
 * @return true if timestamp is valid, false if too old or in the future
 */
bool acds_validate_timestamp(uint64_t timestamp_ms, uint32_t window_seconds);

// ============================================================================
// Helper Functions
// ============================================================================

/**
 * @brief Initialize ACDS client configuration with defaults
 *
 * Sets default values:
 * - server_address: "127.0.0.1"
 * - server_port: 27225
 * - timeout_ms: 5000
 *
 * @param config Configuration to initialize
 */
void acds_client_config_init_defaults(acds_client_config_t *config);

#define ACDS_TRANSPORT_METADATA_MAX 521
/* ACQT v1 is optional. An absent extension decodes to no advertised endpoints.
 */
asciichat_error_t acds_transport_metadata_encode(uint16_t quic_port,
                                                 const char *url, void *output,
                                                 size_t capacity,
                                                 size_t *length);
asciichat_error_t acds_transport_metadata_decode(const void *bytes,
                                                 size_t length,
                                                 uint16_t *quic_port, char *url,
                                                 size_t capacity);

#ifdef __cplusplus
}
#endif
