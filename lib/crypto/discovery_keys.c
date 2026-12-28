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
#include <ascii-chat/network/http/client/client.h>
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

asciichat_error_t discovery_keys_get_gpg_cache_path(const char *acds_server,
                                                    char *path_out,
                                                    size_t path_size) {
  if (!acds_server || !path_out || path_size == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  char *config_dir = get_config_dir();
  if (!config_dir) {
    return SET_ERRNO(ERROR_CONFIG, "Failed to get config directory");
  }

  // Path: ~/.config/ascii-chat/acds_keys/<hostname>/key.gpg
  safe_snprintf(path_out, path_size,
                "%s" ACDS_KEYS_CACHE_DIR PATH_SEPARATOR_STR
                "%s" PATH_SEPARATOR_STR "key.gpg",
                config_dir, acds_server);
  free(config_dir);

  return ASCIICHAT_OK;
}

static asciichat_error_t ensure_parent_dir(const char *file_path) {
  char dir_path[PLATFORM_MAX_PATH_LENGTH];
  safe_snprintf(dir_path, sizeof(dir_path), "%s", file_path);

  // Find the last path separator (handle both / and \ for cross-platform
  // compatibility)
  char *last_sep = strrchr(dir_path, '\\');
  if (!last_sep) {
    last_sep = strrchr(dir_path, '/');
  }

  if (last_sep) {
    *last_sep = '\0';
    if (!platform_is_directory(dir_path)) {
      asciichat_error_t result = platform_mkdir_recursive(dir_path, 0700);
      if (result != ASCIICHAT_OK) {
        return SET_ERRNO(ERROR_FILE_OPERATION,
                         "Failed to create ACDS key cache directory: %s",
                         dir_path);
      }
    }
  }
  return ASCIICHAT_OK;
}

static asciichat_error_t save_raw_cache_file(const char *path,
                                             const char *content) {
  if (!path || !content) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL parameter");
  }

  asciichat_error_t result = ensure_parent_dir(path);
  if (result != ASCIICHAT_OK) {
    return result;
  }

  FILE *f = platform_fopen("file_stream", path, "wb");
  if (!f) {
    return SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                         "Failed to create cache file: %s", path);
  }
  size_t len = strlen(content);
  size_t written = fwrite(content, 1, len, f);
  fclose(f);
  if (written != len) {
    return SET_ERRNO_SYS(ERROR_FILE_OPERATION, "Failed to write cache file: %s",
                         path);
  }
  return ASCIICHAT_OK;
}

static asciichat_error_t fetch_and_cache_key_url(const char *url,
                                                 const char *cache_path,
                                                 public_key_t *key_out,
                                                 bool *cached_out) {
  if (cached_out) {
    *cached_out = false;
  }
  url_parts_t url_parts = {0};
  asciichat_error_t parse_result = url_parse(url, &url_parts);
  if (parse_result != ASCIICHAT_OK) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to parse HTTPS URL: %s", url);
  }
  char *response = https_get(url_parts.host, url_parts.path);
  url_parts_destroy(&url_parts);
  if (!response) {
    return SET_ERRNO(ERROR_NETWORK, "Failed to download ACDS key from %s", url);
  }

  asciichat_error_t result = parse_public_key(response, key_out);
  if (result == ASCIICHAT_OK && cache_path) {
    asciichat_error_t cache_result = save_raw_cache_file(cache_path, response);
    if (cache_result == ASCIICHAT_OK) {
      if (cached_out) {
        *cached_out = true;
      }
      log_debug("Cached ACDS keyfile at: %s", cache_path);
    } else {
      log_warn("Failed to cache ACDS keyfile at %s", cache_path);
    }
  }
  SAFE_FREE(response);
  return result;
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
  result = ensure_parent_dir(cache_path);
  if (result != ASCIICHAT_OK) {
    return result;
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

  char gpg_cache_path[PLATFORM_MAX_PATH_LENGTH];
  result = discovery_keys_get_gpg_cache_path(acds_server, gpg_cache_path,
                                             sizeof(gpg_cache_path));
  if (result != ASCIICHAT_OK) {
    return result;
  }

  if (platform_is_regular_file(gpg_cache_path)) {
    if (remove(gpg_cache_path) != 0) {
      return SET_ERRNO_SYS(ERROR_FILE_OPERATION,
                           "Failed to delete cached GPG key: %s",
                           gpg_cache_path);
    }
    log_debug("Cleared cached ACDS GPG key for server: %s", acds_server);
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
    // Automatic trust for official server: check cached key first, otherwise
    // download and cache BOTH SSH and GPG keyfiles from the official site.
    char ssh_cache_path[PLATFORM_MAX_PATH_LENGTH];
    char gpg_cache_path[PLATFORM_MAX_PATH_LENGTH];
    bool have_ssh_path =
        discovery_keys_get_cache_path(acds_server, ssh_cache_path,
                                      sizeof(ssh_cache_path)) == ASCIICHAT_OK;
    bool have_gpg_path = discovery_keys_get_gpg_cache_path(
                             acds_server, gpg_cache_path,
                             sizeof(gpg_cache_path)) == ASCIICHAT_OK;

    bool have_ssh_cached =
        have_ssh_path && platform_is_regular_file(ssh_cache_path);
    bool have_gpg_cached =
        have_gpg_path && platform_is_regular_file(gpg_cache_path);
    bool have_cached = false;
    uint8_t cached_key[ED25519_PUBLIC_KEY_SIZE];
    if (have_ssh_cached &&
        discovery_keys_load_file(ssh_cache_path, cached_key) == ASCIICHAT_OK) {
      have_cached = true;
    } else if (have_gpg_cached &&
               discovery_keys_load_file(gpg_cache_path, cached_key) ==
                   ASCIICHAT_OK) {
      have_cached = true;
    }

    log_info("Attempting automatic HTTPS key trust for official ACDS server "
             "(fetching SSH and GPG keyfiles)");

    public_key_t ssh_key = {0};
    public_key_t gpg_key = {0};
    bool ssh_cached = false;
    bool gpg_cached = false;
    const char *ssh_save_path =
        (!have_ssh_cached && have_ssh_path) ? ssh_cache_path : NULL;
    const char *gpg_save_path =
        (!have_gpg_cached && have_gpg_path) ? gpg_cache_path : NULL;
    // Backfill whichever cache file is missing only after confirming it matches
    // any existing cached key below.
    asciichat_error_t ssh_result = fetch_and_cache_key_url(
        ACDS_OFFICIAL_KEY_SSH_URL, have_cached ? NULL : ssh_save_path, &ssh_key,
        &ssh_cached);
    asciichat_error_t gpg_result = fetch_and_cache_key_url(
        ACDS_OFFICIAL_KEY_GPG_URL, have_cached ? NULL : gpg_save_path, &gpg_key,
        &gpg_cached);

    if (ssh_result == ASCIICHAT_OK && gpg_result == ASCIICHAT_OK &&
        sodium_memcmp(ssh_key.key, gpg_key.key, ED25519_PUBLIC_KEY_SIZE) != 0) {
      NOTICE(DANGER, "ACDS KEY MISMATCH",
             "The SSH and GPG public keys published for %s do not match.\n"
             "Delete the cached public keys and try again:\n  %s\n  %s",
             acds_server, have_ssh_path ? ssh_cache_path : "(unavailable)",
             have_gpg_path ? gpg_cache_path : "(unavailable)");
      return SET_ERRNO(ERROR_CRYPTO_VERIFICATION,
                       "Published SSH and GPG keys for %s do not match",
                       acds_server);
    }

    if (ssh_result == ASCIICHAT_OK) {
      memcpy(new_pubkey, ssh_key.key, ED25519_PUBLIC_KEY_SIZE);
      if (gpg_result != ASCIICHAT_OK) {
        log_warn("Downloaded SSH key but failed to download/parse GPG key from "
                 "%s",
                 ACDS_OFFICIAL_KEY_GPG_URL);
      }
    } else if (gpg_result == ASCIICHAT_OK) {
      log_warn("Downloaded GPG key but failed to download/parse SSH key from "
               "%s",
               ACDS_OFFICIAL_KEY_SSH_URL);
      memcpy(new_pubkey, gpg_key.key, ED25519_PUBLIC_KEY_SIZE);
    } else if (have_cached) {
      // Offline fallback: verify using previously cached official key.
      log_warn("Could not reach official key server; using cached ACDS key for "
               "%s",
               acds_server);
      memcpy(new_pubkey, cached_key, ED25519_PUBLIC_KEY_SIZE);
    } else {
      return SET_ERRNO(ERROR_NETWORK,
                       "Failed to download SSH or GPG key from official ACDS "
                       "server (%s, %s)",
                       ACDS_OFFICIAL_KEY_SSH_URL, ACDS_OFFICIAL_KEY_GPG_URL);
    }

    if (have_cached &&
        sodium_memcmp(cached_key, new_pubkey, ED25519_PUBLIC_KEY_SIZE) != 0) {
      NOTICE(DANGER, "ACDS SERVER KEY MISMATCH",
             "The public key for %s does not match the cached key.\n"
             "Delete the cached public keys from your app data directory and "
             "try again:\n  %s\n  %s",
             acds_server, have_ssh_path ? ssh_cache_path : "(unavailable)",
             have_gpg_path ? gpg_cache_path : "(unavailable)");
      return SET_ERRNO(
          ERROR_CRYPTO_VERIFICATION,
          "ACDS server key mismatch for %s; delete cached keys at %s and %s "
          "and try again",
          acds_server, have_ssh_path ? ssh_cache_path : "(unavailable)",
          have_gpg_path ? gpg_cache_path : "(unavailable)");
    }

    if (have_cached) {
      if (ssh_save_path && ssh_result == ASCIICHAT_OK) {
        (void)discovery_keys_save_cached(acds_server, ssh_key.key);
      }
      if (gpg_save_path && gpg_result == ASCIICHAT_OK) {
        (void)fetch_and_cache_key_url(ACDS_OFFICIAL_KEY_GPG_URL, gpg_save_path,
                                      &gpg_key, &gpg_cached);
      }
    } else if (!ssh_cached && ssh_result == ASCIICHAT_OK) {
      (void)discovery_keys_save_cached(acds_server, new_pubkey);
    }
    memcpy(pubkey_out, new_pubkey, ED25519_PUBLIC_KEY_SIZE);
    log_debug("ACDS key verification successful for: %s", acds_server);
    return ASCIICHAT_OK;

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
  result = discovery_keys_load_cached(acds_server, cached_pubkey);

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
