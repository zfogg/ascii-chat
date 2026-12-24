#pragma once

/**
 * @file crypto/keys/types.h
 * @brief Key type definitions for modular key management
 * @ingroup keys
 * @addtogroup keys
 * @{
 *
 * This header contains the core key type definitions that can be shared
 * between the main keys.h and the specialized key modules without circular
 * dependencies.
 *
 * All keys in this system are 32 bytes - Ed25519, X25519, and GPG-derived keys.
 * This fixed size simplifies protocol design and key management.
 *
 * @note Key Type Restriction: Only Ed25519 and X25519 are supported.
 *       RSA and ECDSA are NOT supported due to libsodium limitations and
 *       protocol design requiring fixed-size keys.
 *
 * @note GPG Support: GPG keys are parsed and converted to Ed25519/X25519
 * format. GPG agent support exists but is currently disabled.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date October 2025
 */

#include <ascii-chat/crypto/sizes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief The normalized public identity used by ascii-chat's crypto and
 * key-management code
 * @name Key Type Definitions
 * @{
 */

/**
 * @brief Key type enumeration
 *
 * Represents the type of cryptographic key being used.
 * All keys are ultimately converted to X25519 for key exchange.
 *
 * @note RSA and ECDSA are NOT supported because:
 *       - libsodium (our crypto library) only supports Ed25519/X25519
 *       - RSA/ECDSA require variable-length keys and signatures
 *       - Protocol assumes fixed 128-byte authenticated handshake (ephemeral:32
 * + identity:32 + sig:64)
 *       - Adding RSA/ECDSA support would require OpenSSL and protocol changes
 *
 * @ingroup keys
 */
typedef enum {
  KEY_TYPE_UNKNOWN = 0, /**< Unknown or invalid key type */
  KEY_TYPE_ED25519, /**< SSH Ed25519 key (converts to X25519 for key exchange)
                     */
  KEY_TYPE_X25519,  /**< Native X25519 key (raw hex or base64) */
  KEY_TYPE_GPG      /**< GPG key (Ed25519 variant, derived to X25519) */
} key_type_t;

/**
 * @brief The normalized public identity used by ascii-chat's crypto and
 * key-management code.
 *
 * `type` records whether the key came from Ed25519, X25519, or GPG. `key`
 * always holds the normalized 32-byte public value used by the protocol, and
 * `comment` preserves the optional human-readable label from the source key.
 *
 * @note Key size: Always 32 bytes (simplifies protocol and key management)
 * @note Comment: Optional label for the key (max 256 chars including null
 * terminator)
 * @note Conversion: Ed25519 and GPG keys are converted to X25519 for key
 * exchange
 *
 * @ingroup keys
 */
typedef struct {
  key_type_t type; /**< Key type (Ed25519, X25519, or GPG) */
  uint8_t key[CRYPTO_PUBLIC_KEY_SIZE]; /**< Public key data (always 32 bytes) */
  char comment[MAX_COMMENT_LEN]; /**< Key comment/label (e.g., "user@hostname")
                                  */
} public_key_t;

/**
 * @brief Private identity-key material used for server authentication and
 * signing.
 *
 * Supports Ed25519 signing keys and X25519 private scalars, along with the
 * public key and labels needed when a key is loaded from a file or delegated
 * to an SSH/GPG agent. The server currently receives identity keys through the
 * configured `--key` option; this type itself is not tied to a command-line
 * flag.
 *
 * @note Ed25519 keys: 64 bytes (32-byte seed + 32-byte public key)
 * @note X25519 keys: 32 bytes (private scalar)
 * @note Agent support: Can use SSH agent or GPG agent for signing (keys stay in
 * agent)
 * @note GPG support: use_gpg_agent flag exists but GPG agent support is
 * currently disabled
 *
 * @warning GPG agent: use_gpg_agent flag exists but functionality is currently
 * disabled. Setting use_gpg_agent=true will not work until GPG support is
 * re-enabled.
 *
 * @ingroup keys
 */
typedef struct {
  key_type_t type; /**< Key type (Ed25519, X25519, or GPG) */
  union {
    uint8_t ed25519[ED25519_PRIVATE_KEY_SIZE]; /**< Ed25519 seed (32) + public
                                                  key (32) = 64 bytes */
    uint8_t x25519[X25519_KEY_SIZE]; /**< X25519 private key (32 bytes) */
  } key;              /**< Private key data (union based on key type) */
  bool use_ssh_agent; /**< If true, use SSH agent for signing (key stays in
                         agent) */
  bool use_gpg_agent; /**< If true, use GPG agent for signing (currently
                         disabled) */
  uint8_t public_key[CRYPTO_PUBLIC_KEY_SIZE]; /**< Ed25519 public key (for agent
                                                 mode or verification) */
  char key_comment[MAX_COMMENT_LEN];          /**< SSH key comment (for agent
                                                 identification) */
  char gpg_keygrip[MAX_GPG_KEYGRIP_LEN]; /**< GPG keygrip (40 hex chars + null)
                                            for gpg-agent signing */
  /**
   * @brief Private identity-key material used for server authentication and
   * signing
   */
} private_key_t;

#ifdef __cplusplus
}
#endif

/** @} */
