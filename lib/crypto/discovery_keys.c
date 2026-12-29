/**
 * @file
 * @ingroup crypto
 * @brief Discovery Server Public Key Trust Management Implementation
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

/**
 * @weakgroup crypto
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define CRYPTO_DISCOVERY_KEYS_BASE64_KEY_BUFFER_SIZE 128
#define CRYPTO_DISCOVERY_KEYS_NEW_FINGERPRINT_BUFFER_SIZE 65
#define CRYPTO_DISCOVERY_KEYS_QUESTION_BUFFER_SIZE 2048

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define SSH_ED25519_WIRE_KEY_SIZE                                              \
  (sizeof(uint32_t) + 11 + sizeof(uint32_t) + ED25519_PUBLIC_KEY_SIZE)

#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/tui/notice.h>

#include <ascii-chat/crypto/discovery_keys.h>
#include <ascii-chat/crypto/known_hosts.h>

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common.h>
#include <ascii-chat/crypto/keys.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/path.h>
#include <ascii-chat/util/url.h>
#include <libplatform/filesystem.h>
#include <libplatform/question.h>
#include <libplatform/system.h>

#include <ctype.h>
#include <errno.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

// ============================================================================
// Helper Functions
// ============================================================================

/**
 * @brief Check if this is the official ACDS server
 */
/**
 * Determine which servers have automatic HTTPS key trust (no
 * --discovery-service-key needed)
 *
 * Production: Only official ACDS server
 * Debug: Official ACDS server + localhost (IPv4/IPv6) for testing both
 *
 * Note: Different from OPT_ENDPOINT_DISCOVERY_SERVICE (options.h) which sets
 * the default connection endpoint. In debug builds both are localhost-aware but
 * serve different purposes.
 */
static bool is_official_server(const char *acds_server) {
  if (!acds_server) {
    return false;
  }

  // Case-insensitive comparison
  char server_lower[BUFFER_SIZE_SMALL];
  SAFE_STRNCPY(server_lower, acds_server, sizeof(server_lower));
  for (char *p = server_lower; *p; p++) {
    *p = (char)tolower((unsigned char)*p);
  }

  // Check official production server
  if (strcmp(server_lower, ACDS_OFFICIAL_SERVER) == 0 ||
      strcmp(server_lower, "discovery.ascii-chat.com") == 0) {
    return true;
  }

  // In debug builds, also trust localhost for testing (IPv4 and IPv6)
#ifndef NDEBUG
  if (strcmp(server_lower, "localhost") == 0 ||
      strcmp(server_lower, "127.0.0.1") == 0 ||
      strcmp(server_lower, "::1") == 0) {
    return true;
  }
#endif

  return false;
}

// ============================================================================
// HTTPS Download and Key Loading
// ============================================================================

asciichat_error_t
discovery_keys_download_https(const char *url,
                              uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE]) {
  if (!url || !pubkey_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  log_debug("Downloading ACDS key from %s", url);

  // Use existing parse_public_key infrastructure which handles HTTPS URLs
  public_key_t key;
  asciichat_error_t result = parse_public_key(url, &key);
  if (result != ASCIICHAT_OK) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Failed to download and parse ACDS key from %s", url);
  }

  memcpy(pubkey_out, key.key, ED25519_PUBLIC_KEY_SIZE);
  log_debug("Successfully downloaded and parsed ACDS key from %s", url);
  return ASCIICHAT_OK;
}

asciichat_error_t
discovery_keys_load_file(const char *file_path,
                         uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE]) {
  if (!file_path || !pubkey_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  log_debug("Loading ACDS key from file: %s", file_path);

  // Use existing parse_public_key infrastructure which handles file paths
  public_key_t key;
  asciichat_error_t result = parse_public_key(file_path, &key);
  if (result != ASCIICHAT_OK) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to load ACDS key from file: %s",
                     file_path);
  }

  memcpy(pubkey_out, key.key, ED25519_PUBLIC_KEY_SIZE);
  log_debug("Successfully loaded ACDS key from file: %s", file_path);
  return ASCIICHAT_OK;
}

// ============================================================================
// Key Caching
// ============================================================================

asciichat_error_t discovery_keys_get_cache_path(const char *acds_server,
                                                char *path_out,
                                                size_t path_size) {
  if (!acds_server || !path_out || path_size == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  char *config_dir = get_config_dir();
  if (!config_dir) {
    return SET_ERRNO(ERROR_CONFIG, "Failed to get config directory");
  }

  // Path: ~/.config/ascii-chat/acds_keys/<hostname>/key.pub
  safe_snprintf(path_out, path_size,
                "%s" ACDS_KEYS_CACHE_DIR PATH_SEPARATOR_STR
                "%s" PATH_SEPARATOR_STR "key.pub",
                config_dir, acds_server);
  free(config_dir);

  return ASCIICHAT_OK;
}

asciichat_error_t
discovery_keys_load_cached(const char *acds_server,
                           uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE]) {
  if (!acds_server || !pubkey_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  char cache_path[PLATFORM_MAX_PATH_LENGTH];
  asciichat_error_t result = discovery_keys_get_cache_path(
      acds_server, cache_path, sizeof(cache_path));
  if (result != ASCIICHAT_OK) {
    return result;
  }

  // Check if cached key exists
  if (!platform_is_regular_file(cache_path)) {
    return SET_ERRNO(ERROR_FILE_NOT_FOUND, "No cached key for ACDS server: %s",
                     acds_server);
  }

  // Load cached key using existing infrastructure
  return discovery_keys_load_file(cache_path, pubkey_out);
}

asciichat_error_t
discovery_keys_save_cached(const char *acds_server,
                           const uint8_t pubkey[ED25519_PUBLIC_KEY_SIZE]) {
  if (!acds_server || !pubkey) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  char cache_path[PLATFORM_MAX_PATH_LENGTH];
  asciichat_error_t result = discovery_keys_get_cache_path(
      acds_server, cache_path, sizeof(cache_path));
  if (result != ASCIICHAT_OK) {
    return result;
  }

  // Create cache directory if it doesn't exist
  char dir_path[PLATFORM_MAX_PATH_LENGTH];
  safe_snprintf(dir_path, sizeof(dir_path), "%s", cache_path);

  // Find the last path separator (handle both / and \ for cross-platform
  // compatibility)
  char *last_sep = strrchr(dir_path, '\\');
  if (!last_sep) {
    last_sep = strrchr(dir_path, '/');
  }

  if (last_sep) {
    *last_sep = '\0';
    if (!platform_is_directory(dir_path)) {
      result = platform_mkdir_recursive(dir_path, 0700);
      if (result != ASCIICHAT_OK) {
        return SET_ERRNO(ERROR_FILE_OPERATION,
                         "Failed to create ACDS key cache directory: %s",
                         dir_path);
      }
    }
  }

  // Save key in OpenSSH public key format
  FILE *f = platform_fopen("file_stream", cache_path, "w");
  if (!f) {
    return SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                         "Failed to create cache file: %s", cache_path);
  }

  // OpenSSH encodes a length-prefixed algorithm name followed by the key
  // string.
  uint8_t wire_key[SSH_ED25519_WIRE_KEY_SIZE] = {
      0,   0,   0,   11,  's', 's', 'h', '-', 'e', 'd',
      '2', '5', '5', '1', '9', 0,   0,   0,   32};
  memcpy(wire_key + 19, pubkey, ED25519_PUBLIC_KEY_SIZE);
  char base64_key[CRYPTO_DISCOVERY_KEYS_BASE64_KEY_BUFFER_SIZE];
  sodium_bin2base64(base64_key, sizeof(base64_key), wire_key, sizeof(wire_key),
                    sodium_base64_VARIANT_ORIGINAL);

  fprintf(f, "ssh-ed25519 %s acds-cached-key\n", base64_key);
  fclose(f);

  log_debug("Cached ACDS key for server: %s", acds_server);
  return ASCIICHAT_OK;
}

asciichat_error_t discovery_keys_clear_cache(const char *acds_server) {
  if (!acds_server) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  char cache_path[PLATFORM_MAX_PATH_LENGTH];
  asciichat_error_t result = discovery_keys_get_cache_path(
      acds_server, cache_path, sizeof(cache_path));
  if (result != ASCIICHAT_OK) {
    return result;
  }

  if (platform_is_regular_file(cache_path)) {
    if (remove(cache_path) != 0) {
      return SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                           "Failed to delete cached key: %s", cache_path);
    }
    log_debug("Cleared cached ACDS key for server: %s", acds_server);
  }

  return ASCIICHAT_OK;
}

// ============================================================================
// User Verification for Key Changes
// ============================================================================

asciichat_error_t discovery_keys_verify_change(
    const char *acds_server, const uint8_t old_pubkey[ED25519_PUBLIC_KEY_SIZE],
    const uint8_t new_pubkey[ED25519_PUBLIC_KEY_SIZE]) {
  if (!acds_server || !old_pubkey || !new_pubkey) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  char old_fingerprint[HEX_STRING_SIZE_32],
      new_fingerprint[CRYPTO_DISCOVERY_KEYS_NEW_FINGERPRINT_BUFFER_SIZE];
  compute_key_fingerprint(old_pubkey, old_fingerprint);
  compute_key_fingerprint(new_pubkey, new_fingerprint);

  // Ask user to confirm
  char question[CRYPTO_DISCOVERY_KEYS_QUESTION_BUFFER_SIZE];
  safe_snprintf(
      question, sizeof(question),
      "ACDS SERVER KEY HAS CHANGED\nServer: %s\n\nOld SHA256: %s\nNew SHA256: "
      "%s\n\n"
      "This may indicate key rotation or a man-in-the-middle attack.\n"
      "Verify the new fingerprint with the operator before "
      "accepting.\n\nAccept new ACDS server key",
      acds_server, old_fingerprint, new_fingerprint);
  bool accepted = ui_notice_confirm_kind(UI_PROMPT_DISCOVERY_KEY_CHANGE,
                                         UI_NOTICE_DANGER, question, 120);
  if (!accepted) {
    return SET_ERRNO(ERROR_CRYPTO_VERIFICATION,
                     "User rejected ACDS key change for: %s", acds_server);
  }

  log_info("User accepted ACDS key change for: %s", acds_server);
  return ASCIICHAT_OK;
}

// ============================================================================
// Main Verification Function
// ============================================================================

asciichat_error_t
discovery_keys_verify(const char *acds_server, const char *key_spec,
                      uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE]) {
  if (!acds_server || !pubkey_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  uint8_t new_pubkey[ED25519_PUBLIC_KEY_SIZE];
  asciichat_error_t result;
  bool is_official = is_official_server(acds_server);

  // ===========================================================================
  // Step 1: Obtain the public key
  // ===========================================================================

  if (!key_spec && is_official) {
    // Automatic trust for official server: try SSH key first, then GPG
    log_info("Attempting automatic HTTPS key trust for official ACDS server");

    public_key_t key;
    result = parse_public_key(ACDS_OFFICIAL_KEY_SSH_URL, &key);
    if (result != ASCIICHAT_OK) {
      log_debug("SSH key download failed, trying GPG key");
      result = parse_public_key(ACDS_OFFICIAL_KEY_GPG_URL, &key);
    }

    if (result != ASCIICHAT_OK) {
      return SET_ERRNO(ERROR_NETWORK,
                       "Failed to download key from official ACDS server");
    }

    memcpy(new_pubkey, key.key, ED25519_PUBLIC_KEY_SIZE);

  } else if (!key_spec) {
    // No key_spec and not official server = error
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Third-party ACDS servers require explicit "
                     "--discovery-service-key configuration."
                     "Only %s has automatic trust.",
                     ACDS_OFFICIAL_SERVER);

  } else {
    // Use parse_public_key for all other cases (handles HTTPS, files, github:,
    // gitlab:, etc.)
    public_key_t key;
    result = parse_public_key(key_spec, &key);
    if (result != ASCIICHAT_OK) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Failed to load/download ACDS key from: %s", key_spec);
    }

    memcpy(new_pubkey, key.key, ED25519_PUBLIC_KEY_SIZE);
  }

  // ===========================================================================
  // Step 2: Check cache and handle key changes
  // ===========================================================================

  uint8_t cached_pubkey[ED25519_PUBLIC_KEY_SIZE] = {0};
  // Missing cache on a first connection is an expected fallback, not a
  // user-facing error notification.
  bool cache_suppressed = errno_notifications_suppress(true);
  asciichat_errno_scope_t cache_scope = errno_scope_begin();
  result = discovery_keys_load_cached(acds_server, cached_pubkey);
  errno_scope_end(cache_scope, ASCIICHAT_ERRNO_HANDLED);
  errno_notifications_suppress(cache_suppressed);

  if (result == ASCIICHAT_OK) {
    // Cached key exists - compare
    if (memcmp(cached_pubkey, new_pubkey, ED25519_PUBLIC_KEY_SIZE) != 0) {
      // Key changed - require user verification
      result =
          discovery_keys_verify_change(acds_server, cached_pubkey, new_pubkey);
      if (result != ASCIICHAT_OK) {
        return result; // User rejected or error
      }

      // User accepted - update cache
      result = discovery_keys_save_cached(acds_server, new_pubkey);
      if (result != ASCIICHAT_OK) {
        log_warn("Failed to update cached key, continuing anyway");
      }
    } else {
      log_debug("ACDS key matches cached key for: %s", acds_server);
    }

  } else {
    // No cached key - save it for next time
    log_info("First connection to ACDS server: %s, caching key", acds_server);
    result = discovery_keys_save_cached(acds_server, new_pubkey);
    if (result != ASCIICHAT_OK) {
      log_warn("Failed to cache key, continuing anyway");
    }
  }

  // ===========================================================================
  // Step 3: Return verified key
  // ===========================================================================

  memcpy(pubkey_out, new_pubkey, ED25519_PUBLIC_KEY_SIZE);
  log_debug("ACDS key verification successful for: %s", acds_server);
  return ASCIICHAT_OK;
}

/** @} */
