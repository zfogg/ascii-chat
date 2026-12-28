/**
 * @weakgroup crypto
 * @{
 */

/**
 * @file
 * @ingroup crypto
 * @brief Discovery Server Public Key Trust Management
 *
 * This module handles verification and trust management for ACDS server public
 * keys. It provides functionality to:
 * - Download keys from HTTPS URLs using lib/crypto/http_client.h
 * - Load keys from local files (SSH/GPG formats)
 * - Special-case automatic trust for discovery-service.ascii-chat.com
 * - Cache keys locally and detect changes (requires user verification)
 * - Parse github:user and gitlab:user.gpg key specifications
 *
 * ## Trust Model
 *
 * **Official ACDS Server (discovery-service.ascii-chat.com)**:
 * - Automatically downloads BOTH SSH (/key.pub) and GPG (/key.gpg) public
 *   keys from https://discovery.ascii-chat.com
 * - Caches both keyfiles locally under ~/.config/ascii-chat/acds_keys/<host>/
 * - Verifies the server identity against one of them (SSH preferred, GPG
 *   fallback) and ensures both agree when both are available
 * - On key/signature mismatch, instructs the user to delete the cached public
 *   keys from the app data directory and exits
 *
 * **Third-Party ACDS Servers**:
 * - Requires explicit --discovery-service-key configuration
 * - Can be HTTPS URL, local file path, or github:user/gitlab:user specification
 * - Keys are cached after first successful download/verification
 * - Key changes require user verification
 *
 * ## Usage
 *
 * @code{.c}
 * // Download and verify key from HTTPS URL
 * uint8_t pubkey[32];
 * asciichat_error_t result = discovery_keys_verify("acds.example.com",
 *                                             "https://acds.example.com/key.pub",
 *                                             pubkey);
 *
 * // Automatic trust for official server
 * result = discovery_keys_verify("discovery-service.ascii-chat.com", NULL,
 * pubkey);
 *
 * // Load from local file
 * result = discovery_keys_verify("acds.example.com", "/path/to/key.pub",
 * pubkey);
 *
 * // GitHub key
 * result = discovery_keys_verify("acds.example.com", "github:zfogg", pubkey);
 * @endcode
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

#pragma once

#include "../asciichat_errno.h"
#include "../common.h"
#include "../network/acip/acds.h"
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/options/service.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Official ACDS server hostname (automatic HTTPS key trust)
 *
 * References the authoritative definition from network/acip/acds.h
 */
#define ACDS_OFFICIAL_SERVER ACDS_OFFICIAL_SERVER_HOSTNAME

/**
 * @brief Default HTTPS URLs for official ACDS keys
 */

/**
 * @brief Key cache directory (relative to config dir)
 */
#define ACDS_KEYS_CACHE_DIR "acds_keys"

/**
 * @brief Verify and load ACDS server public key
 *
 * This function handles all ACDS key verification scenarios:
 *
 * **Automatic Trust (discovery-service.ascii-chat.com only)**:
 * - If acds_server == "discovery-service.ascii-chat.com" and key_spec == NULL:
 *   - Downloads from ACDS_OFFICIAL_KEY_SSH_URL or ACDS_OFFICIAL_KEY_GPG_URL
 *   - Caches key locally
 *   - Trusts without user verification (first time)
 *   - Requires user verification if key changes
 *
 * **Explicit Key Specification**:
 * - HTTPS URL: Downloads key from URL, caches it
 * - Local file: Loads key from file path
 * - github:user: Fetches SSH or GPG key from GitHub
 * - gitlab:user.gpg: Fetches GPG key from GitLab
 *
 * **Caching Behavior**:
 * - Keys are cached in ~/.config/ascii-chat/acds_keys/<hostname>/
 * - Cache invalidation requires user confirmation (prevents MITM attacks)
 *
 * @param acds_server ACDS server hostname (e.g., "acds.example.com")
 * @param key_spec Key specification:
 *                 - NULL: automatic trust for discovery-service.ascii-chat.com
 * only
 *                 - HTTPS URL: https://example.com/key.pub
 *                 - File path: /path/to/key.pub or ~/.ssh/server.pub
 *                 - GitHub: github:username
 *                 - GitLab: gitlab:username.gpg
 * @param pubkey_out Ed25519 public key output (32 bytes)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t
discovery_keys_verify(const char *acds_server, const char *key_spec,
                      uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Download key from HTTPS URL
 *
 * Downloads a public key from an HTTPS URL using lib/crypto/http_client.h.
 * Supports both SSH (OpenSSH format) and GPG (ASCII-armored or binary) keys.
 *
 * @param url HTTPS URL to download from
 * @param pubkey_out Ed25519 public key output (32 bytes)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t
discovery_keys_download_https(const char *url,
                              uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Load key from local file
 *
 * Loads a public key from a local file. Supports:
 * - OpenSSH format (.pub files)
 * - GPG ASCII-armored format (.asc, .gpg)
 * - Binary OpenPGP key format
 *
 * @param file_path Path to key file
 * @param pubkey_out Ed25519 public key output (32 bytes)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t
discovery_keys_load_file(const char *file_path,
                         uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Get cached key path for ACDS server
 *
 * Returns the local cache path for a given ACDS server's key.
 * Path: ~/.config/ascii-chat/acds_keys/<hostname>/key.pub
 *
 * @param acds_server ACDS server hostname
 * @param path_out Output buffer for cache path
 * @param path_size Size of output buffer
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t discovery_keys_get_cache_path(
    const char *acds_server, char *path_out, size_t path_size);

/**
 * @brief Get cached GPG key path for ACDS server
 *
 * Returns the local cache path for a given ACDS server's GPG key.
 * Path: ~/.config/ascii-chat/acds_keys/<hostname>/key.gpg
 *
 * @param acds_server ACDS server hostname
 * @param path_out Output buffer for cache path
 * @param path_size Size of output buffer
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t discovery_keys_get_gpg_cache_path(
    const char *acds_server, char *path_out, size_t path_size);

/**
 * @brief Check if cached key exists and load it
 *
 * Attempts to load a cached key for the given ACDS server.
 *
 * @param acds_server ACDS server hostname
 * @param pubkey_out Ed25519 public key output (32 bytes)
 * @return ASCIICHAT_OK if cached key exists and loaded successfully, error
 * otherwise
 */
asciichat_error_t
discovery_keys_load_cached(const char *acds_server,
                           uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Save key to cache
 *
 * Caches a public key for the given ACDS server.
 *
 * @param acds_server ACDS server hostname
 * @param pubkey Public key to cache (32 bytes)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t
discovery_keys_save_cached(const char *acds_server,
                           const uint8_t pubkey[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Verify key change with user
 *
 * When a cached key doesn't match the newly downloaded/loaded key,
 * prompts the user to verify the change.
 *
 * Displays:
 * - Old key fingerprint (SHA256)
 * - New key fingerprint (SHA256)
 * - Warning about potential MITM attack
 * - Prompt: "Accept new key? (y/N): "
 *
 * @param acds_server ACDS server hostname
 * @param old_pubkey Previous cached key (32 bytes)
 * @param new_pubkey New downloaded key (32 bytes)
 * @return ASCIICHAT_OK if user accepts, ERROR_USER_REJECTED if declined
 */
ASCIICHAT_API asciichat_error_t discovery_keys_verify_change(
    const char *acds_server, const uint8_t old_pubkey[ED25519_PUBLIC_KEY_SIZE],
    const uint8_t new_pubkey[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Clear cached key for ACDS server
 *
 * Removes the cached key for the given ACDS server. Useful for testing
 * or forcing key re-download.
 *
 * @param acds_server ACDS server hostname
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t discovery_keys_clear_cache(const char *acds_server);

#ifdef __cplusplus
}
#endif

/** @} */
