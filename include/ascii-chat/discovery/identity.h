/**
 * @weakgroup acds_identity
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup acds_identity
 * @brief Identity key management for discovery server
 *
 * Simple Ed25519 key generation, storage, and fingerprint computation.
 * This is a minimal inline implementation - will be refactored to lib/identity/
 * in the future when we add randomart and other features.
 */

#include <ascii-chat/api.h>
#include <ascii-chat/crypto/sizes.h>
#include <stdbool.h>
#include <stdint.h>
// NOTE: Use explicit path to avoid Windows include resolution picking up
// options/common.h
#include "../common.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Generate new Ed25519 keypair
 * @param public_key Output buffer for 32-byte public key
 * @param secret_key Output buffer for 64-byte secret key
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t
acds_identity_generate(uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                       uint8_t secret_key[ED25519_PRIVATE_KEY_SIZE]);

/**
 * @brief Load an identity from a file or inline private-key armor
 * @param path File path or inline OpenSSH/OpenPGP private key
 * @param public_key Output buffer for 32-byte public key
 * @param secret_key Output buffer for 64-byte secret key
 * @return ASCIICHAT_OK on success, ERROR_CONFIG if file doesn't exist
 */
ASCIICHAT_API asciichat_error_t acds_identity_load(
    const char *path, uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
    uint8_t secret_key[ED25519_PRIVATE_KEY_SIZE]);

/** Validate a discovery identity without prompting for a passphrase. */
asciichat_error_t acds_identity_validate(const char *source);

/**
 * @brief Save identity to file
 * @param path Path to identity file
 * @param public_key 32-byte public key
 * @param secret_key 64-byte secret key
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t acds_identity_save(
    const char *path, const uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
    const uint8_t secret_key[ED25519_PRIVATE_KEY_SIZE]);

/**
 * @brief Compute SHA256 fingerprint of public key
 * @param public_key 32-byte Ed25519 public key
 * @param fingerprint Output buffer for 65 bytes (64 hex chars + null
 * terminator)
 */
ASCIICHAT_API void
acds_identity_fingerprint(const uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                          char fingerprint[HEX_STRING_SIZE_32]);

/**
 * @brief Get default identity file path for current platform
 * @param path_out Output buffer for path (should be at least 256 bytes)
 * @param path_size Size of output buffer
 * @return ASCIICHAT_OK on success, error code otherwise
 *
 * Returns:
 * - Unix: ~/.config/ascii-chat/acds_identity
 * - Windows: %APPDATA%\ascii-chat\acds_identity
 */
asciichat_error_t acds_identity_default_path(char *path_out, size_t path_size);

#ifdef __cplusplus
}
#endif

/** @} */
