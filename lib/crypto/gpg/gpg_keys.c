/**
 * @file
 * @ingroup keys
 * @brief 🔑 GPG public key extraction and validation from GPG keyrings
 */

/**
 * @weakgroup keys
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define CRYPTO_GPG_GPG_KEYS_HEX_KEY_ID_BUFFER_SIZE 17

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common.h>
#include <ascii-chat/crypto/gpg/export.h> // For gpg_get_public_key()
#include <ascii-chat/crypto/gpg/gpg_keys.h>
#include <ascii-chat/crypto/gpg/openpgp.h> // For openpgp_parse_armored_pubkey()
#include <ascii-chat/crypto/keys_validation.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/util/string.h>
#include <recast/defer.h>
#if !defined(__EMSCRIPTEN__)
#include "rnp.h"
#include <rnp/rnp_err.h>
#endif
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// =============================================================================
// GPG Key Parsing Implementation
// =============================================================================

asciichat_error_t parse_gpg_key(const char *gpg_key_id, public_key_t *key_out) {
  if (!gpg_key_id || !key_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: gpg_key_id=%p, key_out=%p", gpg_key_id,
              key_out);
    return ERROR_INVALID_PARAM;
  }

  // Validate key ID format (must be 8, 16, or 40 hex characters, optionally
  // with 0x prefix)
  // - 8 chars: short key ID (last 8 chars of fingerprint)
  // - 16 chars: long key ID (last 16 chars of fingerprint)
  // - 40 chars: full fingerprint
  const char *key_id = gpg_key_id;
  if (strncmp(key_id, "0x", 2) == 0 || strncmp(key_id, "0X", 2) == 0) {
    key_id += 2; // Skip 0x prefix
  }

  size_t key_id_len = strlen(key_id);
  if (key_id_len != 8 && key_id_len != 16 && key_id_len != 40) {
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Invalid GPG key ID length: %zu (expected 8, 16, or 40 hex chars)",
        key_id_len);
  }

  // Validate hex characters
  for (size_t i = 0; i < key_id_len; i++) {
    char c = key_id[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
          (c >= 'A' && c <= 'F'))) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Invalid GPG key ID: contains non-hex character '%c'",
                       c);
    }
  }

  // Resolve the Ed25519 signing key in the local OpenPGP key store
  uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE];
  asciichat_error_t extract_result =
      extract_ed25519_from_gpg(key_id, ed25519_pk);
  if (extract_result != ASCIICHAT_OK) {
    return extract_result;
  }

  // Initialize the public key structure
  memset(key_out, 0, sizeof(public_key_t));
  key_out->type = KEY_TYPE_GPG;
  memcpy(key_out->key, ed25519_pk, ED25519_PUBLIC_KEY_SIZE);

  // Set comment for display
  safe_snprintf(key_out->comment, sizeof(key_out->comment), "GPG key %s",
                key_id);

  return ASCIICHAT_OK;
}

asciichat_error_t parse_gpg_key_binary(const uint8_t *gpg_key_binary,
                                       size_t key_size, public_key_t *key_out) {
  if (!gpg_key_binary || !key_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: gpg_key_binary=%p, key_out=%p",
              gpg_key_binary, key_out);
    return ERROR_INVALID_PARAM;
  }

  if (key_size == 0) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid key size: %zu", key_size);
    return ERROR_INVALID_PARAM;
  }

  uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE];
#if !defined(__EMSCRIPTEN__)
  asciichat_error_t result =
      openpgp_import_public(gpg_key_binary, key_size, ed25519_pk);
#else
  asciichat_error_t result;
  static const char armor_header[] = "-----BEGIN PGP PUBLIC KEY BLOCK-----";
  if (key_size >= sizeof(armor_header) - 1 &&
      memcmp(gpg_key_binary, armor_header, sizeof(armor_header) - 1) == 0) {
    if (key_size == SIZE_MAX)
      return SET_ERRNO(ERROR_INVALID_PARAM,
                       "OpenPGP key exceeds the input limit");
    char *armored_text = SAFE_MALLOC(key_size + 1, char *);
    if (!armored_text)
      return SET_ERRNO(ERROR_MEMORY, "Cannot allocate OpenPGP key buffer");
    memcpy(armored_text, gpg_key_binary, key_size);
    armored_text[key_size] = '\0';
    result = openpgp_parse_armored_pubkey(armored_text, ed25519_pk);
    SAFE_FREE(armored_text);
  } else {
    result = openpgp_parse_binary_pubkey(gpg_key_binary, key_size, ed25519_pk);
  }
#endif

  if (result != ASCIICHAT_OK) {
    return result;
  }

  // Initialize the public key structure
  memset(key_out, 0, sizeof(public_key_t));
  key_out->type = KEY_TYPE_GPG;
  memcpy(key_out->key, ed25519_pk, ED25519_PUBLIC_KEY_SIZE);

  // Set comment for display
  safe_snprintf(key_out->comment, sizeof(key_out->comment), "GPG Ed25519 key");

  return ASCIICHAT_OK;
}

asciichat_error_t
extract_ed25519_from_gpg(const char *gpg_key_id,
                         uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]) {
  if (!gpg_key_id || !ed25519_pk) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: gpg_key_id=%p, ed25519_pk=%p", gpg_key_id,
              ed25519_pk);
    return ERROR_INVALID_PARAM;
  }

#ifdef __EMSCRIPTEN__
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Local GnuPG key lookup is unavailable in the browser");
#else
  // Use gpg_get_public_key() to extract Ed25519 public key from GPG keyring
  // Note: gpg_key_id should be the key ID (e.g., "7FE90A79F2E80ED3")
  char keygrip[MAX_GPG_KEYGRIP_LEN];
  if (gpg_get_public_key(gpg_key_id, ed25519_pk, keygrip) != 0) {
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Failed to extract Ed25519 public key from GPG for key ID: %s",
        gpg_key_id);
  }

  return ASCIICHAT_OK;
#endif
}

asciichat_error_t gpg_to_x25519_public(const char *gpg_key_text,
                                       uint8_t x25519_pk[X25519_KEY_SIZE]) {
  if (!gpg_key_text || !x25519_pk) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: gpg_key_text=%p, x25519_pk=%p", gpg_key_text,
              x25519_pk);
    return ERROR_INVALID_PARAM;
  }

  // First extract the Ed25519 public key from the GPG key
  uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE];
  asciichat_error_t extract_result =
      extract_ed25519_from_gpg(gpg_key_text, ed25519_pk);
  if (extract_result != ASCIICHAT_OK) {
    return extract_result;
  }

  // Convert Ed25519 to X25519
  if (crypto_sign_ed25519_pk_to_curve25519(x25519_pk, ed25519_pk) != 0) {
    SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to convert Ed25519 to X25519");
    return ERROR_CRYPTO_KEY;
  }

  return ASCIICHAT_OK;
}

// =============================================================================
// GPG Key Operations
// =============================================================================

#if !defined(__EMSCRIPTEN__)
static asciichat_error_t load_metadata_key(const char *text, rnp_ffi_t *ffi,
                                           rnp_key_handle_t *key) {
  static const char marker[] = "-----BEGIN PGP ";
  if (strncmp(text, marker, sizeof(marker) - 1) != 0) {
    asciichat_error_t result = openpgp_local_store(false, ffi);
    return result == ASCIICHAT_OK ? openpgp_lookup_key(*ffi, text, key)
                                  : result;
  }

  if (rnp_ffi_create(ffi, "GPG", "GPG"))
    return SET_ERRNO(ERROR_CRYPTO_INIT,
                     "Cannot initialize OpenPGP metadata import");
  asciichat_error_t result =
      openpgp_import(*ffi, text, strlen(text), RNP_LOAD_SAVE_PUBLIC_KEYS);
  if (result != ASCIICHAT_OK)
    return result;

  rnp_identifier_iterator_t iterator = NULL;
  defer(rnp_identifier_iterator_destroy(iterator));
  if (rnp_identifier_iterator_create(*ffi, &iterator, "fingerprint"))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot enumerate OpenPGP certificates");

  const char *fingerprint = NULL;
  rnp_result_t rc;
  while (!(rc = rnp_identifier_iterator_next(iterator, &fingerprint)) &&
         fingerprint) {
    rnp_key_handle_t candidate = NULL;
    defer(rnp_key_handle_destroy(candidate));
    bool primary = false;
    if (rnp_locate_key(*ffi, "fingerprint", fingerprint, &candidate) ||
        !candidate || rnp_key_is_primary(candidate, &primary))
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot identify OpenPGP primary key");
    if (!primary)
      continue;
    if (*key)
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "OpenPGP metadata requires a single certificate");
    *key = candidate;
    candidate = NULL;
  }
  if (!*key || (rc && rc != RNP_ERROR_EOF))
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "OpenPGP certificate has no primary key");
  return ASCIICHAT_OK;
}

static asciichat_error_t
read_metadata_hex(const char *text, uint8_t *output, size_t size,
                  rnp_result_t (*get_hex)(rnp_key_handle_t, char **)) {
  rnp_ffi_t ffi = NULL;
  rnp_key_handle_t key = NULL;
  char *hex = NULL;
  defer(openpgp_ffi_destroy(ffi));
  defer(rnp_key_handle_destroy(key));
  defer(rnp_buffer_destroy(hex));
  asciichat_error_t result = load_metadata_key(text, &ffi, &key);
  if (result != ASCIICHAT_OK)
    return result;
  size_t output_size = 0;
  if (get_hex(key, &hex) || !hex || strlen(hex) != size * 2 ||
      sodium_hex2bin(output, size, hex, size * 2, NULL, &output_size, NULL) ||
      output_size != size)
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "OpenPGP key metadata does not fit the requested format");
  return ASCIICHAT_OK;
}
#else
static asciichat_error_t
browser_key_metadata(const char *text,
                     uint8_t fingerprint[GPG_FINGERPRINT_SIZE], char *uid,
                     size_t uid_capacity) {
  if (!strstr(text, "-----BEGIN PGP PUBLIC KEY BLOCK-----"))
    return SET_ERRNO(ERROR_NOT_SUPPORTED,
                     "Browser OpenPGP metadata requires a public key export");
  uint8_t *packets = NULL;
  size_t length = 0;
  defer(SAFE_FREE(packets));
  asciichat_error_t rc = openpgp_decode_public_armor(text, &packets, &length);
  return rc == ASCIICHAT_OK
             ? openpgp_read_public_metadata(packets, length, fingerprint, uid,
                                            uid_capacity)
             : rc;
}
#endif

asciichat_error_t
get_gpg_fingerprint(const char *gpg_key_text,
                    uint8_t fingerprint_out[GPG_FINGERPRINT_SIZE]) {
  if (!gpg_key_text || !fingerprint_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: gpg_key_text=%p, fingerprint_out=%p",
              gpg_key_text, fingerprint_out);
    return ERROR_INVALID_PARAM;
  }

#if !defined(__EMSCRIPTEN__)
  return read_metadata_hex(gpg_key_text, fingerprint_out, GPG_FINGERPRINT_SIZE,
                           rnp_key_get_fprint);
#else
  return browser_key_metadata(gpg_key_text, fingerprint_out, NULL, 0);
#endif
}

asciichat_error_t get_gpg_key_id(const char *gpg_key_text,
                                 uint8_t key_id_out[GPG_KEY_ID_SIZE]) {
  if (!gpg_key_text || !key_id_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: gpg_key_text=%p, key_id_out=%p",
              gpg_key_text, key_id_out);
    return ERROR_INVALID_PARAM;
  }

#if !defined(__EMSCRIPTEN__)
  return read_metadata_hex(gpg_key_text, key_id_out, GPG_KEY_ID_SIZE,
                           rnp_key_get_keyid);
#else
  uint8_t fingerprint[GPG_FINGERPRINT_SIZE];
  asciichat_error_t rc = get_gpg_fingerprint(gpg_key_text, fingerprint);
  if (rc == ASCIICHAT_OK)
    memcpy(key_id_out, fingerprint + GPG_FINGERPRINT_SIZE - GPG_KEY_ID_SIZE,
           GPG_KEY_ID_SIZE);
  return rc;
#endif
}

asciichat_error_t check_gpg_key_expiry(const char *gpg_key_text,
                                       bool *is_expired) {
  if (!gpg_key_text || !is_expired) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: gpg_key_text=%p, is_expired=%p",
              gpg_key_text, is_expired);
    return ERROR_INVALID_PARAM;
  }

#if defined(__EMSCRIPTEN__)
  *is_expired = false;
  return SET_ERRNO(
      ERROR_NOT_SUPPORTED,
      "Browser OpenPGP parsing does not verify expiration self-signatures");
#else
  *is_expired = false;
  rnp_ffi_t ffi = NULL;
  rnp_key_handle_t key = NULL;
  defer(openpgp_ffi_destroy(ffi));
  defer(rnp_key_handle_destroy(key));
  asciichat_errno_scope_t lookup = errno_scope_begin();
  asciichat_error_t result = load_metadata_key(gpg_key_text, &ffi, &key);
  errno_scope_end(lookup, ASCIICHAT_ERRNO_DISMISSED);
  if (result != ASCIICHAT_OK)
    return ASCIICHAT_OK;
  rnp_result_t rc = rnp_key_is_expired(key, is_expired);
  if (rc)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot read OpenPGP key expiry: %s",
                     rnp_result_to_string(rc));
  return ASCIICHAT_OK;
#endif
}
// =============================================================================
// GPG Key Formatting
// =============================================================================

asciichat_error_t format_gpg_key_display(const char *gpg_key_text, char *output,
                                         size_t output_size) {
  if (!gpg_key_text || !output) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: gpg_key_text=%p, output=%p", gpg_key_text,
              output);
    return ERROR_INVALID_PARAM;
  }

  if (output_size < 64) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Output buffer too small: %zu (minimum 64)",
              output_size);
    return ERROR_INVALID_PARAM;
  }

  // Extract key ID for display
  uint8_t key_id[GPG_KEY_ID_SIZE];
  asciichat_error_t key_id_result = get_gpg_key_id(gpg_key_text, key_id);
  if (key_id_result != ASCIICHAT_OK) {
    // Fallback to generic GPG key display
    SAFE_STRNCPY(output, "GPG key (key ID extraction failed)", output_size - 1);
    return ASCIICHAT_OK;
  }

  // Format as hex key ID
  char hex_key_id[CRYPTO_GPG_GPG_KEYS_HEX_KEY_ID_BUFFER_SIZE];
  for (int i = 0; i < 8; i++) {
    safe_snprintf(hex_key_id + i * 2, 3, "%02x", key_id[i]);
  }
  hex_key_id[16] = '\0';

  // Create display string
  int result = safe_snprintf(output, output_size, "GPG key ID: %s", hex_key_id);
  if (result < 0 || result >= (int)output_size) {
    SET_ERRNO(ERROR_STRING, "Failed to format GPG key display");
    return ERROR_STRING;
  }

  return ASCIICHAT_OK;
}

asciichat_error_t extract_gpg_key_comment(const char *gpg_key_text,
                                          char *comment_out,
                                          size_t comment_size) {
  if (!gpg_key_text || !comment_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid parameters: gpg_key_text=%p, comment_out=%p",
              gpg_key_text, comment_out);
    return ERROR_INVALID_PARAM;
  }

  if (comment_size == 0) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid comment size: %zu", comment_size);
    return ERROR_INVALID_PARAM;
  }

#if !defined(__EMSCRIPTEN__)
  rnp_ffi_t ffi = NULL;
  rnp_key_handle_t key = NULL;
  char *uid = NULL;
  defer(openpgp_ffi_destroy(ffi));
  defer(rnp_key_handle_destroy(key));
  defer(rnp_buffer_destroy(uid));
  asciichat_error_t result = load_metadata_key(gpg_key_text, &ffi, &key);
  if (result != ASCIICHAT_OK)
    return result;
  if (rnp_key_get_primary_uid(key, &uid) || !uid)
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "OpenPGP certificate has no primary user ID");
  if (strlen(uid) >= comment_size)
    return SET_ERRNO(ERROR_BUFFER,
                     "OpenPGP user ID does not fit the comment buffer");
  memcpy(comment_out, uid, strlen(uid) + 1);
  return ASCIICHAT_OK;
#else
  uint8_t fingerprint[GPG_FINGERPRINT_SIZE];
  return browser_key_metadata(gpg_key_text, fingerprint, comment_out,
                              comment_size);
#endif
}

/** @} */
