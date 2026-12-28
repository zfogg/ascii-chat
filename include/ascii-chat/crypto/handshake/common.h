/**
 * @weakgroup handshake
 * @{
 */

#pragma once

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define CRYPTO_HANDSHAKE_COMMON_EXPECTED_SERVER_KEY_BUFFER_SIZE 256

#include <ascii-chat/api.h>
#include <ascii-chat/common/limits.h>
#include <ascii-chat/crypto/sizes.h>

/**
 * @file
 * @ingroup handshake
 * @brief Common declarations and data structures for cryptographic handshake
 */

#include "../../crypto/crypto.h"
#include "../../crypto/keys.h"
#include "../../network/packet/packet.h"
#include <libplatform/socket.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct acip_transport;

/**
 * @name Authentication Requirement Flags
 * @{
 *
 * Flags sent in AUTH_CHALLENGE packet to indicate server requirements.
 */

/** @brief Server requires password authentication */
#define AUTH_REQUIRE_PASSWORD 0x01U
/** @brief Server requires client key authentication (whitelist) */
#define AUTH_REQUIRE_CLIENT_KEY 0x02U

/** @} */

/**
 * @brief Cryptographic handshake state enumeration
 *
 * Represents the current state of the handshake protocol.
 * Handshake follows a strict state machine - invalid transitions return errors.
 *
 * @ingroup handshake
 */
typedef enum {
  CRYPTO_HANDSHAKE_DISABLED = 0, /**< No encryption (handshake disabled) */
  CRYPTO_HANDSHAKE_INIT, /**< Initial state (ready to start handshake) */
  CRYPTO_HANDSHAKE_KEY_EXCHANGE,   /**< DH key exchange in progress */
  CRYPTO_HANDSHAKE_AUTHENTICATING, /**< Authentication challenge/response */
  CRYPTO_HANDSHAKE_READY,          /**< Handshake complete, encryption ready */
  CRYPTO_HANDSHAKE_FAILED          /**< Handshake failed (cannot recover) */
} crypto_handshake_state_t;

/**
 * @brief Cryptographic handshake context structure
 *
 * Manages the complete handshake state for a single connection, including
 * key exchange, authentication, and connection metadata.
 *
 * @note Server/Client specific fields:
 *       - Server-only: server_public_key, server_private_key, client_whitelist
 *       - Client-only: client_public_key, client_private_key,
 * expected_server_key
 *
 * @note Dynamic crypto parameters: All size fields are stored in crypto_ctx
 *       and accessed via ctx->crypto_ctx.* (public_key_size,
 * auth_public_key_size, etc.)
 *
 * @note Authentication modes:
 *       - Password: Uses Argon2id-derived key for authentication
 *       - Client key: Uses Ed25519 signature for client authentication
 * (whitelist)
 *       - Server identity: Uses Ed25519 signature for server authentication
 * (known_hosts)
 *
 * @note State validation: Functions validate current state before proceeding.
 *       Invalid state transitions return ERROR_INVALID_STATE.
 *
 * @ingroup handshake
 */
/**
 */
typedef struct crypto_handshake_context_t {
  /** Core cryptographic context */
  crypto_context_t
      crypto_ctx; /**< Core crypto context (keys, encryption state) */
  crypto_handshake_state_t
      state;      /**< Current handshake state (validated by each function) */
  bool is_server; /**< True if this is the server side */
  uint8_t password_failure;   /**< Password-only rejection flags, for
                                 application-owned retry. */
  bool defer_password_prompt; /**< Application owns interactive password entry
                                 and reconnect. */

  /** Server identity (server only) */
  public_key_t server_public_key;   /**< Server's long-term Ed25519 public key
                                       (identity) */
  private_key_t server_private_key; /**< Server's long-term Ed25519 private key
                                       (for signing) */

  /** Client identity (client only) */
  public_key_t client_public_key;   /**< Client's Ed25519 public key (for
                                       authentication) */
  private_key_t client_private_key; /**< Client's Ed25519 private key (for
                                       signing challenges) */
  char expected_server_key
      [CRYPTO_HANDSHAKE_COMMON_EXPECTED_SERVER_KEY_BUFFER_SIZE]; /**< Expected
                                                                    server key
                                                                    fingerprint
                                                                    (client
                                                                    only, for
                                                                    known_hosts)
                                                                  */
  uint8_t expected_server_key_bytes
      [ED25519_PUBLIC_KEY_SIZE]; /**< Expected Ed25519 identity key supplied by
                                    a browser client */
  bool expected_server_key_bytes_set; /**< Whether expected_server_key_bytes is
                                         configured */
  char client_gpg_key_id
      [GPG_FINGERPRINT_HEX_BUFFER_SIZE]; /**< Client's GPG key ID (8/16/40 hex
                                            chars + null terminator, for server
                                            verification) */

  /** Connection info for known_hosts */
  char server_hostname[HOSTNAME_BUFFER_SIZE]; /**< Server hostname
                                                 (user-provided) */
  char server_ip[HOSTNAME_BUFFER_SIZE]; /**< Server IP address (resolved from
                                           connection) */
  uint16_t server_port;                 /**< Server port */

  /** Authentication configuration */
  bool addressless_transport; /**< Peer transports use explicit identities, not
                                 IP:port TOFU. */
  bool verify_server_key; /**< Client: verify server key against known_hosts */
  bool require_client_auth; /**< Server: require client authentication
                               (whitelist) */
  bool require_client_server_verification; /**< Server: reject clients that do
                                              not prove they verified the
                                              server's identity key */
  bool allow_unlisted_client_identity;     ///< Require proof of key possession
                                           ///< without whitelist membership
                                           ///< (discovery)
  bool server_uses_client_auth; /**< Client: whether server requested client
                                   authentication */
  char client_keys_path[PLATFORM_MAX_PATH_LENGTH]; /**< Server: client keys file
                                                      path (whitelist) */

  /** Client whitelist (server only) */
  public_key_t
      *client_whitelist; /**< Pointer to whitelist array (server only) */
  size_t num_whitelisted_clients;   /**< Number of whitelisted clients */
  public_key_t client_ed25519_key;  /**< Client's Ed25519 key (received during
                                       handshake) */
  bool client_ed25519_key_verified; /**< Whether client's Ed25519 key was
                                       verified against whitelist */
  bool client_sent_identity; /**< Whether client provided an identity key during
                                handshake */

  /** Password authentication */
  bool has_password; /**< Whether password authentication is enabled */
  char password[PASSWORD_BUFFER_SIZE]; /**< Password for authentication
                                          (temporary storage, cleared after use)
                                        */

  /** Mutual authentication (client challenges server) */
  uint8_t client_challenge_nonce
      [AUTH_CHALLENGE_SIZE]; /**< Client-generated nonce for server to prove
                                knowledge of shared secret */

} crypto_handshake_context_t;

/**
 * @brief This is the handoff point for crypto handshake context. Callers fill
 * `crypto_ctx`, `state`, `is_server`, `password_failure` before passing it on;
 * consumers read the values during the operation and return ownership only
 * where the member contract explicitly says they do.
 * @name Common Handshake Functions
 * @{
 */

/**
 * @brief Initialize named crypto handshake context
 * @param name Debug name for the crypto context (typically
 * "crypto_client_<id>")
 * @param ctx Handshake context to initialize (must not be NULL)
 * @param is_server True if this is the server side, false for client
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * The context is automatically registered with the debug naming system.
 */
ASCIICHAT_API asciichat_error_t crypto_handshake_init(
    const char *name, crypto_handshake_context_t *ctx, bool is_server);

/**
 * @brief Set crypto parameters from crypto_parameters_packet_t
 * @param ctx Handshake context
 * @param params Negotiated crypto parameters (from capabilities negotiation)
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t
crypto_handshake_set_parameters(crypto_handshake_context_t *ctx,
                                const crypto_parameters_packet_t *params);

/**
 * @brief Validate crypto packet size based on session parameters
 * @param ctx Handshake context (must have parameters set)
 * @param packet_type Packet type to validate
 * @param packet_size Actual packet size received
 * @return ASCIICHAT_OK if valid, error code on failure
 */
asciichat_error_t
crypto_handshake_validate_packet_size(const crypto_handshake_context_t *ctx,
                                      uint16_t packet_type, size_t packet_size);

/**
 * @brief Initialize named crypto handshake context with password authentication
 * @param name Debug name for the crypto context (typically
 * "crypto_client_<id>")
 * @param ctx Handshake context to initialize (must not be NULL)
 * @param is_server True if this is the server side, false for client
 * @param password Password for authentication (must meet length requirements)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * The context is automatically registered with the debug naming system.
 */
asciichat_error_t
crypto_handshake_init_with_password(const char *name,
                                    crypto_handshake_context_t *ctx,
                                    bool is_server, const char *password);

/**
 * @brief Cleanup crypto handshake context with secure memory wiping
 * @param ctx Handshake context to cleanup
 */
void crypto_handshake_destroy(crypto_handshake_context_t *ctx);

/**
 * @brief Check if handshake is complete and encryption is ready
 * @param ctx Handshake context
 * @return true if handshake is complete and encryption is ready, false
 * otherwise
 */
ASCIICHAT_API bool
crypto_handshake_is_ready(const crypto_handshake_context_t *ctx);

/**
 * @brief Get the crypto context for encryption/decryption
 * @param ctx Handshake context
 * @return Pointer to crypto context, or NULL if ctx is NULL
 */
const crypto_context_t *
crypto_handshake_get_context(const crypto_handshake_context_t *ctx);

#ifdef __cplusplus
}
#endif

/** @} */

/** @} */
