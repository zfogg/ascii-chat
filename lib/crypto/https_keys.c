/**
 * @file
 * @ingroup keys
 * @brief 🌐 HTTPS public key fetching from GitHub/GitLab with URL parsing and
 * caching
 */

/**
 * @weakgroup keys
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define CRYPTO_HTTPS_KEYS_IMPORT_OUTPUT_BUFFER_SIZE 2048
#define CRYPTO_HTTPS_KEYS_KEY_IDS_COUNT 16
#define CRYPTO_HTTPS_KEYS_LIST_OUTPUT_BUFFER_SIZE 4096

#include "gpg/rnp.h"
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common.h>
#include <ascii-chat/crypto/https_keys.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/network/http/client/client.h>
#include <ascii-chat/util/string.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/util/url.h> // For url_parse()
#include <libplatform/filesystem.h>
#include <libplatform/lifecycle.h>
#include <libplatform/mutex.h>
#include <libplatform/process.h>
#include <recast/defer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#include <fcntl.h>

// =============================================================================
// Helper Functions
// =============================================================================

// =============================================================================
// In-Memory HTTPS Key Fetch Cache (deduplicates repeated handshake lookups)
// =============================================================================

#define HTTPS_KEY_CACHE_SLOTS 16
#define HTTPS_KEY_CACHE_TTL_NS (60ULL * 1000000000ULL)

typedef struct {
  char *url;
  char *body;
  size_t body_len;
  uint64_t fetched_ns;
} https_key_cache_entry_t;

static mutex_t g_https_key_cache_mutex;
static lifecycle_t g_https_key_cache_lc = LIFECYCLE_INIT;
static https_key_cache_entry_t g_https_key_cache[HTTPS_KEY_CACHE_SLOTS];

static void https_key_cache_cleanup(void) {
  if (!lifecycle_shutdown_forever(&g_https_key_cache_lc))
    return;
  mutex_lock(&g_https_key_cache_mutex);
  for (size_t i = 0; i < HTTPS_KEY_CACHE_SLOTS; i++) {
    free(g_https_key_cache[i].url);
    free(g_https_key_cache[i].body);
    g_https_key_cache[i].url = NULL;
    g_https_key_cache[i].body = NULL;
    g_https_key_cache[i].body_len = 0;
    g_https_key_cache[i].fetched_ns = 0;
  }
  mutex_unlock(&g_https_key_cache_mutex);
  mutex_destroy(&g_https_key_cache_mutex);
}

static bool https_key_cache_ensure_init(void) {
  if (lifecycle_is_initialized(&g_https_key_cache_lc))
    return true;
  if (lifecycle_init_once(&g_https_key_cache_lc)) {
    mutex_init(&g_https_key_cache_mutex, "https_key_cache");
    atexit(https_key_cache_cleanup);
    lifecycle_init_commit(&g_https_key_cache_lc);
    return true;
  }
  while (!lifecycle_is_initialized(&g_https_key_cache_lc)) {
    if (lifecycle_is_dead(&g_https_key_cache_lc))
      return false;
    platform_sleep_us(100);
  }
  return true;
}

static bool https_key_cache_get(const char *url, char **response_text,
                                size_t *response_len) {
  if (!https_key_cache_ensure_init())
    return false;
  uint64_t now = time_get_ns();
  mutex_lock(&g_https_key_cache_mutex);
  defer(mutex_unlock(&g_https_key_cache_mutex));
  for (size_t i = 0; i < HTTPS_KEY_CACHE_SLOTS; i++) {
    https_key_cache_entry_t *e = &g_https_key_cache[i];
    if (!e->url || !e->body)
      continue;
    if (strcmp(e->url, url) != 0)
      continue;
    if (now >= e->fetched_ns &&
        (now - e->fetched_ns) <= HTTPS_KEY_CACHE_TTL_NS) {
      char *copy = SAFE_MALLOC(e->body_len + 1, char *);
      if (!copy)
        return false;
      memcpy(copy, e->body, e->body_len + 1);
      *response_text = copy;
      *response_len = e->body_len;
      log_debug("HTTPS key cache hit for %s (%zu bytes)", url, e->body_len);
      return true;
    }
  }
  return false;
}

static void https_key_cache_put(const char *url, const char *body,
                                size_t body_len) {
  if (!url || !body || body_len == 0)
    return;
  if (!https_key_cache_ensure_init())
    return;
  uint64_t now = time_get_ns();
  mutex_lock(&g_https_key_cache_mutex);
  defer(mutex_unlock(&g_https_key_cache_mutex));

  size_t slot = 0;
  uint64_t oldest = UINT64_MAX;
  for (size_t i = 0; i < HTTPS_KEY_CACHE_SLOTS; i++) {
    if (g_https_key_cache[i].url &&
        strcmp(g_https_key_cache[i].url, url) == 0) {
      slot = i;
      break;
    }
    if (!g_https_key_cache[i].url) {
      slot = i;
      oldest = 0;
      break;
    }
    if (g_https_key_cache[i].fetched_ns < oldest) {
      oldest = g_https_key_cache[i].fetched_ns;
      slot = i;
    }
  }

  size_t url_len = strlen(url);
  char *url_copy = malloc(url_len + 1);
  char *body_copy = malloc(body_len + 1);
  if (!url_copy || !body_copy) {
    free(url_copy);
    free(body_copy);
    return;
  }
  memcpy(url_copy, url, url_len + 1);
  memcpy(body_copy, body, body_len + 1);

  free(g_https_key_cache[slot].url);
  free(g_https_key_cache[slot].body);
  g_https_key_cache[slot].url = url_copy;
  g_https_key_cache[slot].body = body_copy;
  g_https_key_cache[slot].body_len = body_len;
  g_https_key_cache[slot].fetched_ns = now;
}

/**
 * Internal helper to fetch keys via HTTPS
 * Parses URL to extract hostname and path, then calls https_get
 */
static asciichat_error_t https_fetch_keys(const char *url, char **response_text,
                                          size_t *response_len) {
  if (!url || !response_text || !response_len) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
    return ERROR_INVALID_PARAM;
  }

  if (https_key_cache_get(url, response_text, response_len)) {
    return ASCIICHAT_OK;
  }

  // Parse URL to extract hostname and path
  url_parts_t url_parts = {0};
  asciichat_error_t parse_result = url_parse(url, &url_parts);
  if (parse_result != ASCIICHAT_OK) {
    return parse_result;
  }

  // Use https_get from http_client
  char *response = https_get(url_parts.host, url_parts.path);
  url_parts_destroy(&url_parts);

  if (!response) {
    SET_ERRNO(ERROR_NETWORK, "Failed to fetch from %s", url);
    return ERROR_NETWORK;
  }

  size_t len = strlen(response);
  https_key_cache_put(url, response, len);
  *response_text = response;
  *response_len = len;
  return ASCIICHAT_OK;
}

// =============================================================================
// URL Construction
// =============================================================================

asciichat_error_t build_github_ssh_url(const char *username, char *url_out,
                                       size_t url_size) {
  if (!username || !url_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: username=%p, url_out=%p", username, url_out);
    return ERROR_INVALID_PARAM;
  }

  if (url_size < 64) {
    SET_ERRNO(ERROR_INVALID_PARAM, "URL buffer too small: %zu (minimum 64)",
              url_size);
    return ERROR_INVALID_PARAM;
  }

  // Construct GitHub SSH keys URL: https://github.com/username.keys
  int result =
      safe_snprintf(url_out, url_size, "https://github.com/%s.keys", username);
  if (result < 0 || result >= (int)url_size) {
    SET_ERRNO(ERROR_STRING, "Failed to construct GitHub SSH URL");
    return ERROR_STRING;
  }

  return ASCIICHAT_OK;
}

asciichat_error_t build_gitlab_ssh_url(const char *username, char *url_out,
                                       size_t url_size) {
  if (!username || !url_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: username=%p, url_out=%p", username, url_out);
    return ERROR_INVALID_PARAM;
  }

  if (url_size < 64) {
    SET_ERRNO(ERROR_INVALID_PARAM, "URL buffer too small: %zu (minimum 64)",
              url_size);
    return ERROR_INVALID_PARAM;
  }

  // Construct GitLab SSH keys URL: https://gitlab.com/username.keys
  int result =
      safe_snprintf(url_out, url_size, "https://gitlab.com/%s.keys", username);
  if (result < 0 || result >= (int)url_size) {
    SET_ERRNO(ERROR_STRING, "Failed to construct GitLab SSH URL");
    return ERROR_STRING;
  }

  return ASCIICHAT_OK;
}

asciichat_error_t build_github_gpg_url(const char *username, char *url_out,
                                       size_t url_size) {
  if (!username || !url_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: username=%p, url_out=%p", username, url_out);
    return ERROR_INVALID_PARAM;
  }

  if (url_size < 64) {
    SET_ERRNO(ERROR_INVALID_PARAM, "URL buffer too small: %zu (minimum 64)",
              url_size);
    return ERROR_INVALID_PARAM;
  }

  // Strip .gpg suffix if user already included it (e.g., "github:zfogg.gpg")
  char clean_username[BUFFER_SIZE_SMALL];
  SAFE_STRNCPY(clean_username, username, sizeof(clean_username) - 1);
  size_t len = strlen(clean_username);
  if (len > 4 && strcmp(clean_username + len - 4, ".gpg") == 0) {
    clean_username[len - 4] = '\0'; // Remove .gpg suffix
  }

  // Construct GitHub GPG keys URL: https://github.com/username.gpg
  int result = safe_snprintf(url_out, url_size, "https://github.com/%s.gpg",
                             clean_username);
  if (result < 0 || result >= (int)url_size) {
    SET_ERRNO(ERROR_STRING, "Failed to construct GitHub GPG URL");
    return ERROR_STRING;
  }

  return ASCIICHAT_OK;
}

asciichat_error_t build_gitlab_gpg_url(const char *username, char *url_out,
                                       size_t url_size) {
  if (!username || !url_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: username=%p, url_out=%p", username, url_out);
    return ERROR_INVALID_PARAM;
  }

  if (url_size < 64) {
    SET_ERRNO(ERROR_INVALID_PARAM, "URL buffer too small: %zu (minimum 64)",
              url_size);
    return ERROR_INVALID_PARAM;
  }

  // Strip .gpg suffix if user already included it (e.g., "gitlab:zfogg.gpg")
  char clean_username[BUFFER_SIZE_SMALL];
  SAFE_STRNCPY(clean_username, username, sizeof(clean_username) - 1);
  size_t len = strlen(clean_username);
  if (len > 4 && strcmp(clean_username + len - 4, ".gpg") == 0) {
    clean_username[len - 4] = '\0'; // Remove .gpg suffix
  }

  // Construct GitLab GPG keys URL: https://gitlab.com/username.gpg
  int result = safe_snprintf(url_out, url_size, "https://gitlab.com/%s.gpg",
                             clean_username);
  if (result < 0 || result >= (int)url_size) {
    SET_ERRNO(ERROR_STRING, "Failed to construct GitLab GPG URL");
    return ERROR_STRING;
  }

  return ASCIICHAT_OK;
}

// =============================================================================
// HTTPS Key Fetching Implementation
// =============================================================================

asciichat_error_t fetch_github_ssh_keys(const char *username, char ***keys_out,
                                        size_t *num_keys) {
  if (!username || !keys_out || !num_keys) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: username=%p, keys_out=%p, num_keys=%p",
              username, keys_out, num_keys);
    return ERROR_INVALID_PARAM;
  }

  // Build the GitHub SSH keys URL
  char url[BUFFER_SIZE_SMALL];
  asciichat_error_t url_result =
      build_github_ssh_url(username, url, sizeof(url));
  if (url_result != ASCIICHAT_OK) {
    return url_result;
  }

  // Fetch the keys using HTTPS
  char *response_text = NULL;
  size_t response_len = 0;
  asciichat_error_t fetch_result =
      https_fetch_keys(url, &response_text, &response_len);
  if (fetch_result != ASCIICHAT_OK) {
    return fetch_result;
  }

  // Parse SSH keys from the response
  asciichat_error_t parse_result = parse_ssh_keys_from_response(
      response_text, response_len, keys_out, num_keys, MAX_CLIENTS);

  // Clean up response text
  SAFE_FREE(response_text);

  return parse_result;
}

asciichat_error_t fetch_gitlab_ssh_keys(const char *username, char ***keys_out,
                                        size_t *num_keys) {
  if (!username || !keys_out || !num_keys) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: username=%p, keys_out=%p, num_keys=%p",
              username, keys_out, num_keys);
    return ERROR_INVALID_PARAM;
  }

  // Build the GitLab SSH keys URL
  char url[BUFFER_SIZE_SMALL];
  asciichat_error_t url_result =
      build_gitlab_ssh_url(username, url, sizeof(url));
  if (url_result != ASCIICHAT_OK) {
    return url_result;
  }

  // Fetch the keys using HTTPS
  char *response_text = NULL;
  size_t response_len = 0;
  asciichat_error_t fetch_result =
      https_fetch_keys(url, &response_text, &response_len);
  if (fetch_result != ASCIICHAT_OK) {
    return fetch_result;
  }

  // Parse SSH keys from the response
  asciichat_error_t parse_result = parse_ssh_keys_from_response(
      response_text, response_len, keys_out, num_keys, MAX_CLIENTS);

  // Clean up response text
  SAFE_FREE(response_text);

  return parse_result;
}

asciichat_error_t fetch_github_gpg_keys(const char *username, char ***keys_out,
                                        size_t *num_keys) {
  if (!username || !keys_out || !num_keys) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: username=%p, keys_out=%p, num_keys=%p",
              username, keys_out, num_keys);
    return ERROR_INVALID_PARAM;
  }

  // Build the GitHub GPG keys URL
  char url[BUFFER_SIZE_SMALL];
  asciichat_error_t url_result =
      build_github_gpg_url(username, url, sizeof(url));
  if (url_result != ASCIICHAT_OK) {
    return url_result;
  }

  // Fetch the keys using HTTPS
  char *response_text = NULL;
  size_t response_len = 0;
  asciichat_error_t fetch_result =
      https_fetch_keys(url, &response_text, &response_len);
  if (fetch_result != ASCIICHAT_OK) {
    return fetch_result;
  }

  // Parse GPG keys from the response
  asciichat_error_t parse_result = parse_gpg_keys_from_response(
      response_text, response_len, keys_out, num_keys, MAX_CLIENTS);

  // Clean up response text
  SAFE_FREE(response_text);

  return parse_result;
}

asciichat_error_t fetch_gitlab_gpg_keys(const char *username, char ***keys_out,
                                        size_t *num_keys) {
  if (!username || !keys_out || !num_keys) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: username=%p, keys_out=%p, num_keys=%p",
              username, keys_out, num_keys);
    return ERROR_INVALID_PARAM;
  }

  // Build the GitLab GPG keys URL
  char url[BUFFER_SIZE_SMALL];
  asciichat_error_t url_result =
      build_gitlab_gpg_url(username, url, sizeof(url));
  if (url_result != ASCIICHAT_OK) {
    return url_result;
  }

  // Fetch the keys using HTTPS
  char *response_text = NULL;
  size_t response_len = 0;
  asciichat_error_t fetch_result =
      https_fetch_keys(url, &response_text, &response_len);
  if (fetch_result != ASCIICHAT_OK) {
    return fetch_result;
  }

  // Parse GPG keys from the response
  asciichat_error_t parse_result = parse_gpg_keys_from_response(
      response_text, response_len, keys_out, num_keys, MAX_CLIENTS);

  // Clean up response text
  SAFE_FREE(response_text);

  return parse_result;
}

// =============================================================================
// Key Parsing from HTTPS Responses
// =============================================================================

asciichat_error_t parse_ssh_keys_from_response(const char *response_text,
                                               size_t response_len,
                                               char ***keys_out,
                                               size_t *num_keys,
                                               size_t max_keys) {
  if (!response_text || !keys_out || !num_keys) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters for SSH key parsing");
    return ERROR_INVALID_PARAM;
  }

  *num_keys = 0;
  *keys_out = NULL;

  // Count the number of SSH keys in the response
  size_t key_count = 0;
  const char *line_start = response_text;
  const char *line_end;

  while ((line_end = strchr(line_start, '\n')) != NULL) {
    size_t line_len = line_end - line_start;
    if (line_len > 0 && line_start[0] != '\r' && line_start[0] != '\n') {
      key_count++;
    }
    line_start = line_end + 1;
  }

  // Handle last line if it doesn't end with newline
  if (line_start < response_text + response_len) {
    key_count++;
  }

  if (key_count == 0) {
    SET_ERRNO(ERROR_CRYPTO_KEY, "No SSH keys found in response");
    return ERROR_CRYPTO_KEY;
  }

  if (key_count > max_keys) {
    key_count = max_keys;
  }

  // Allocate array for key strings
  *keys_out = SAFE_MALLOC(sizeof(char *) * key_count, char **);
  if (!*keys_out) {
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate SSH keys array");
  }

  // Parse each SSH key line
  line_start = response_text;
  size_t parsed_keys = 0;
  defer_named(release_keys, {
    for (size_t i = 0; i < parsed_keys; i++) {
      SAFE_FREE((*keys_out)[i]);
    }
    SAFE_FREE(*keys_out);
    *keys_out = NULL;
  });

  while (parsed_keys < key_count &&
         (line_end = strchr(line_start, '\n')) != NULL) {
    size_t line_len = line_end - line_start;

    // Skip empty lines
    if (line_len > 0 && line_start[0] != '\r' && line_start[0] != '\n') {
      // Allocate space for this key line
      (*keys_out)[parsed_keys] = SAFE_MALLOC(line_len + 1, char *);
      if (!(*keys_out)[parsed_keys]) {
        return SET_ERRNO(ERROR_MEMORY, "Failed to allocate SSH key string");
      }

      // Copy the key line
      memcpy((*keys_out)[parsed_keys], line_start, line_len);
      (*keys_out)[parsed_keys][line_len] = '\0';

      parsed_keys++;
    }

    line_start = line_end + 1;
  }

  // Handle last line if it doesn't end with newline
  if (parsed_keys < key_count && line_start < response_text + response_len) {
    size_t line_len = (response_text + response_len) - line_start;
    if (line_len > 0) {
      (*keys_out)[parsed_keys] = SAFE_MALLOC(line_len + 1, char *);
      if (!(*keys_out)[parsed_keys]) {
        return SET_ERRNO(ERROR_MEMORY, "Failed to allocate SSH key string");
      }
      memcpy((*keys_out)[parsed_keys], line_start, line_len);
      (*keys_out)[parsed_keys][line_len] = '\0';
      parsed_keys++;
    }
  }

  *num_keys = parsed_keys;
  defer_cancel(release_keys);
  return ASCIICHAT_OK;
}

asciichat_error_t parse_gpg_keys_from_response(const char *response_text,
                                               size_t response_len,
                                               char ***keys_out,
                                               size_t *num_keys,
                                               size_t max_keys) {
  if (!response_text || !response_len || !keys_out || !num_keys || !max_keys ||
      max_keys > SIZE_MAX / sizeof(char *))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid remote OpenPGP key data or output");

  *num_keys = 0;
  *keys_out = NULL;
  rnp_ffi_t ffi = NULL;
  rnp_identifier_iterator_t iterator = NULL;
  defer(openpgp_ffi_destroy(ffi));
  defer(rnp_identifier_iterator_destroy(iterator));
  if (rnp_ffi_create(&ffi, "GPG", "GPG"))
    return SET_ERRNO(ERROR_CRYPTO_INIT,
                     "Cannot initialize remote OpenPGP import");
  asciichat_error_t rc = openpgp_import(ffi, response_text, response_len,
                                        RNP_LOAD_SAVE_PUBLIC_KEYS);
  if (rc != ASCIICHAT_OK)
    return rc;
  if (rnp_identifier_iterator_create(ffi, &iterator, "fingerprint"))
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Cannot enumerate remote OpenPGP certificates");

  size_t certificate_count = 0;
  if (rnp_get_public_key_count(ffi, &certificate_count))
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Cannot count remote OpenPGP certificates");
  size_t capacity = certificate_count < max_keys ? certificate_count : max_keys;
  if (!capacity)
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Response contains no OpenPGP certificates");
  char **keys = SAFE_CALLOC(capacity, sizeof(*keys), char **);
  if (!keys)
    return SET_ERRNO(ERROR_MEMORY, "Cannot allocate remote OpenPGP key list");

  size_t count = 0;
  defer({
    if (keys) {
      for (size_t index = 0; index < count; index++)
        SAFE_FREE(keys[index]);
      SAFE_FREE(keys);
    }
  });
  const char *fingerprint = NULL;
  while (count < capacity &&
         !rnp_identifier_iterator_next(iterator, &fingerprint) && fingerprint) {
    rnp_key_handle_t primary = NULL;
    rnp_key_handle_t signer = NULL;
    rnp_output_t output = NULL;
    defer(rnp_key_handle_destroy(primary));
    defer(rnp_key_handle_destroy(signer));
    defer(rnp_output_destroy(output));
    bool is_primary = false;
    if (rnp_locate_key(ffi, "fingerprint", fingerprint, &primary) || !primary ||
        rnp_key_is_primary(primary, &is_primary) || !is_primary)
      continue;
    // RNP's default signing-key lookup requires secret material. Remote
    // certificates only carry public keys, including their signing subkeys.
    asciichat_errno_scope_t selection = errno_scope_begin();
    rc = openpgp_find_key(ffi, fingerprint, false, &signer);
    errno_scope_end(selection, ASCIICHAT_ERRNO_DISMISSED);
    if (rc != ASCIICHAT_OK)
      continue;

    uint8_t *encoded = NULL;
    size_t encoded_len = 0;
    if (rnp_output_to_memory(&output, OPENPGP_KEY_INPUT_LIMIT) ||
        rnp_key_export(primary, output,
                       RNP_KEY_EXPORT_PUBLIC | RNP_KEY_EXPORT_ARMORED |
                           RNP_KEY_EXPORT_SUBKEYS) ||
        rnp_output_memory_get_buf(output, &encoded, &encoded_len, false) ||
        !encoded || !encoded_len)
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Cannot export remote OpenPGP certificate");
    char *copy = SAFE_MALLOC(encoded_len + 1, char *);
    if (!copy)
      return SET_ERRNO(ERROR_MEMORY,
                       "Cannot allocate remote OpenPGP certificate");
    memcpy(copy, encoded, encoded_len);
    copy[encoded_len] = '\0';
    keys[count++] = copy;
  }
  if (!count)
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Response contains no usable Ed25519 OpenPGP certificates");

  *keys_out = keys;
  *num_keys = count;
  keys = NULL;
  return ASCIICHAT_OK;
}

/** @} */
