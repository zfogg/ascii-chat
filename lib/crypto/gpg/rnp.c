#include "rnp.h"

#include <ascii-chat/crypto/gpg/openpgp.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/password.h>
#include <ascii-chat/util/string.h>
#include <libplatform/filesystem.h>
#include <libplatform/question.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <recast/defer.h>
#include <rnp/rnp_err.h>
#include <sodium.h>
#include <sqlite3.h>
#ifndef EMSCRIPTEN_BUILD
#include <openssl/err.h>
#include <openssl/opensslv.h>
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
#include <openssl/provider.h>
#endif
#endif

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>

static bool openpgp_store_file_exists(const char *path) {
  wchar_t wide[PLATFORM_MAX_PATH_LENGTH];
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide,
                           PLATFORM_MAX_PATH_LENGTH))
    return false;
  DWORD attrs = GetFileAttributesW(wide);
  return attrs != INVALID_FILE_ATTRIBUTES &&
         !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}
#else
static bool openpgp_store_file_exists(const char *path) {
  return platform_is_regular_file(path);
}
#endif

asciichat_error_t openpgp_gnupg_home(char *path, size_t capacity) {
  if (!path || !capacity)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing OpenPGP home path buffer");

  const char *home = SAFE_GETENV("GNUPGHOME");
  const char *suffix = "";
  if (!home || !*home) {
#ifdef _WIN32
    wchar_t registry_home[PLATFORM_MAX_PATH_LENGTH] = {0};
    DWORD bytes = sizeof(registry_home);
    LSTATUS status = RegGetValueW(
        HKEY_CURRENT_USER, L"Software\\GNU\\GnuPG", L"HomeDir",
        RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, registry_home, &bytes);
    if (status == ERROR_MORE_DATA)
      return SET_ERRNO(ERROR_BUFFER, "GnuPG registry home path is too long");
    if (status == ERROR_SUCCESS && registry_home[0]) {
      int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                       registry_home, -1, NULL, 0, NULL, NULL);
      if (!length)
        return SET_ERRNO(ERROR_CONFIG, "Invalid GnuPG registry home path");
      if ((size_t)length > capacity)
        return SET_ERRNO(ERROR_BUFFER,
                         "GnuPG home path exceeds the output buffer");
      WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, registry_home, -1,
                          path, length, NULL, NULL);
      return ASCIICHAT_OK;
    }
    home = SAFE_GETENV("APPDATA");
    suffix = "/gnupg";
#else
    home = platform_get_home_dir();
    suffix = "/.gnupg";
#endif
  }
  if (!home || !*home)
    return SET_ERRNO(ERROR_CONFIG, "Cannot locate the GnuPG home directory");

  int length = safe_snprintf(path, capacity, "%s%s", home, suffix);
  if (length < 0 || (size_t)length >= capacity)
    return SET_ERRNO(ERROR_BUFFER, "GnuPG home path exceeds the output buffer");
  return ASCIICHAT_OK;
}

bool openpgp_password(rnp_ffi_t ffi, void *context, rnp_key_handle_t key,
                      const char *purpose, char *output, size_t capacity) {
  (void)ffi;
  char *key_id = NULL;
#ifdef CMAKE_BUILD_TYPE_DEBUG
  if (key)
    rnp_key_get_keyid(key, &key_id);
#else
  (void)key;
#endif
  log_as(LOG_DEBUG, "OpenPGP passphrase requested: %s%s%s",
         purpose ? purpose : "unknown", key_id ? ", key ID " : "",
         key_id ? key_id : "");
#ifdef CMAKE_BUILD_TYPE_DEBUG
  rnp_buffer_destroy(key_id);
#endif
  if (!output || !capacity) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Missing OpenPGP passphrase buffer");
    return false;
  }

  if (!context) {
    const char *environment = SAFE_GETENV("ASCII_CHAT_KEY_PASSWORD");
    if (environment && environment[0])
      return secret_resolve_value(environment, output, capacity, true) ==
             ASCIICHAT_OK;
  }
  const char *password = context ? *(const char *const *)context : NULL;
  if (password) {
    size_t length = strlen(password);
    if (length >= capacity) {
      SET_ERRNO(ERROR_INVALID_PARAM,
                "OpenPGP passphrase exceeds the supported length");
      return false;
    }
    memcpy(output, password, length + 1);
    return true;
  }
  if (platform_is_interactive())
    return platform_prompt_question("Enter passphrase for OpenPGP key", output,
                                    capacity, PROMPT_OPTS_PASSWORD) == 0;
  return false;
}

asciichat_error_t openpgp_import(rnp_ffi_t ffi, const void *data, size_t size,
                                 uint32_t flags) {
  if (!ffi || !data || !size || size > OPENPGP_KEY_INPUT_LIMIT)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid OpenPGP input or key context");

  rnp_input_t input = NULL;
  defer(rnp_input_destroy(input));
  rnp_result_t rc = rnp_input_from_memory(&input, data, size, false);
  if (!rc)
    rc = rnp_import_keys(ffi, input, flags, NULL);
  if (rc)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot import OpenPGP key: %s",
                     rnp_result_to_string(rc));
  return ASCIICHAT_OK;
}

bool openpgp_signing_key(rnp_key_handle_t key) {
  char *curve = NULL;
  defer(rnp_buffer_destroy(curve));
  bool allowed = false;
  bool valid = false;
  return key && !rnp_key_get_curve(key, &curve) && curve &&
         strcmp(curve, "Ed25519") == 0 &&
         !rnp_key_allows_usage(key, "sign", &allowed) && allowed &&
         !rnp_key_is_valid(key, &valid) && valid;
}

static bool matches_key_id(const char *fingerprint, const char *id,
                           size_t id_length) {
  size_t length = strlen(fingerprint);
  if (length < id_length || (id_length > 16 && length != id_length))
    return false;
  const char *suffix = fingerprint + length - id_length;
  for (size_t n = 0; n < id_length; n++) {
    if (toupper((unsigned char)suffix[n]) != toupper((unsigned char)id[n]))
      return false;
  }
  return true;
}

static bool valid_key_id(const char *id, size_t length) {
  if (length != 8 && length != 16 && length != 40 && length != 64)
    return false;
  for (size_t n = 0; n < length; n++) {
    if (!isxdigit((unsigned char)id[n]))
      return false;
  }
  return true;
}

asciichat_error_t openpgp_lookup_key(rnp_ffi_t ffi, const char *id,
                                     rnp_key_handle_t *key_out) {
  if (!ffi || !id || !key_out)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP context, key ID, or output");
  *key_out = NULL;
  if (id[0] == '0' && (id[1] == 'x' || id[1] == 'X'))
    id += 2;
  size_t length = strlen(id);
  if (!valid_key_id(id, length))
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "OpenPGP key ID must be 8, 16, 40, or 64 hexadecimal digits");

  rnp_identifier_iterator_t iterator = NULL;
  defer(rnp_identifier_iterator_destroy(iterator));
  if (rnp_identifier_iterator_create(ffi, &iterator, "fingerprint"))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot enumerate OpenPGP fingerprints");

  const char *fingerprint = NULL;
  rnp_key_handle_t selected = NULL;
  defer(rnp_key_handle_destroy(selected));
  rnp_result_t rc;
  while (!(rc = rnp_identifier_iterator_next(iterator, &fingerprint)) &&
         fingerprint) {
    if (!matches_key_id(fingerprint, id, length))
      continue;
    if (selected)
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Ambiguous OpenPGP key ID; use the full fingerprint");
    rc = rnp_locate_key(ffi, "fingerprint", fingerprint, &selected);
    if (rc || !selected)
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot resolve OpenPGP fingerprint");
  }
  if ((rc && rc != RNP_ERROR_EOF) || !selected)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "OpenPGP key not found");

  *key_out = selected;
  selected = NULL;
  return ASCIICHAT_OK;
}

asciichat_error_t openpgp_find_key(rnp_ffi_t ffi, const char *id, bool secret,
                                   rnp_key_handle_t *key_out) {
  if (!key_out)
    return SET_ERRNO(ERROR_INVALID_PARAM, "OpenPGP key output is required");
  *key_out = NULL;

  rnp_key_handle_t selected = NULL;
  defer(rnp_key_handle_destroy(selected));
  asciichat_error_t result = openpgp_lookup_key(ffi, id, &selected);
  if (result != ASCIICHAT_OK)
    return result;

  bool primary = false;
  bool has_secret = false;
  if (rnp_key_is_primary(selected, &primary) ||
      rnp_key_have_secret(selected, &has_secret))
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Cannot read OpenPGP signing key attributes");
  if (!openpgp_signing_key(selected) || (secret && !has_secret)) {
    if (!primary)
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Selected subkey is not a usable Ed25519 signing key");
    size_t count = 0;
    if (rnp_key_get_subkey_count(selected, &count))
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Cannot enumerate OpenPGP signing subkeys");
    for (size_t n = 0; n < count; n++) {
      rnp_key_handle_t subkey = NULL;
      defer(rnp_key_handle_destroy(subkey));
      if (!rnp_key_get_subkey_at(selected, n, &subkey) &&
          openpgp_signing_key(subkey) &&
          (!secret ||
           (!rnp_key_have_secret(subkey, &has_secret) && has_secret))) {
        *key_out = subkey;
        subkey = NULL;
        return ASCIICHAT_OK;
      }
    }
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "No usable Ed25519 signing key in OpenPGP certificate");
  }

  *key_out = selected;
  selected = NULL;
  return ASCIICHAT_OK;
}

static rnp_result_t load_store(rnp_ffi_t ffi, const char *path,
                               const char *format, uint32_t flags) {
  rnp_input_t input = NULL;
  defer(rnp_input_destroy(input));
  rnp_result_t rc = rnp_input_from_path(&input, path);
  return rc ? rc : rnp_load_keys(ffi, format, input, flags);
}

/* GnuPG keyboxd stores OpenPGP certificates as binary blobs. Use a read-only
 * SQLite connection so lookups work without starting keyboxd or modifying it.
 */
static asciichat_error_t load_keybox_database(rnp_ffi_t ffi, const char *path) {
  sqlite3 *db = NULL;
  defer(sqlite3_close(db));
  if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot open GnuPG keybox database");

  sqlite3_stmt *statement = NULL;
  defer(sqlite3_finalize(statement));
  if (sqlite3_prepare_v2(db, "SELECT keyblob FROM pubkey WHERE type = 1", -1,
                         &statement, NULL) != SQLITE_OK)
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Unsupported GnuPG keybox database schema");

  int rc;
  while ((rc = sqlite3_step(statement)) == SQLITE_ROW) {
    int size = sqlite3_column_bytes(statement, 0);
    if (size <= 0 || (size_t)size > OPENPGP_KEY_INPUT_LIMIT)
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Invalid certificate size in GnuPG keybox database");
    asciichat_error_t result =
        openpgp_import(ffi, sqlite3_column_blob(statement, 0), (size_t)size,
                       RNP_LOAD_SAVE_PUBLIC_KEYS);
    if (result != ASCIICHAT_OK)
      return result;
  }
  if (rc != SQLITE_DONE)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot read GnuPG keybox database");
  return ASCIICHAT_OK;
}

asciichat_error_t openpgp_local_store(bool secret, rnp_ffi_t *ffi_out) {
  if (!ffi_out)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing OpenPGP key store output");
  *ffi_out = NULL;
  char home[PLATFORM_MAX_PATH_LENGTH];
  asciichat_error_t result = openpgp_gnupg_home(home, sizeof(home));
  if (result != ASCIICHAT_OK)
    return result;

  rnp_ffi_t ffi = NULL;
  defer(openpgp_ffi_destroy(ffi));
  if (rnp_ffi_create(&ffi, "KBX", "G10") ||
      rnp_ffi_set_pass_provider(ffi, openpgp_password, NULL))
    return SET_ERRNO(ERROR_CRYPTO_INIT, "Cannot initialize OpenPGP key store");

  char path[PLATFORM_MAX_PATH_LENGTH];
  if (strlen(home) + sizeof("/public-keys.d/pubring.db") > sizeof(path))
    return SET_ERRNO(ERROR_BUFFER, "GnuPG key store path is too long");
  safe_snprintf(path, sizeof(path), "%s/public-keys.d/pubring.db", home);
  if (openpgp_store_file_exists(path)) {
    result = load_keybox_database(ffi, path);
    if (result != ASCIICHAT_OK)
      return result;
  } else {
    safe_snprintf(path, sizeof(path), "%s/pubring.kbx", home);
    if (openpgp_store_file_exists(path)) {
      if (load_store(ffi, path, "KBX", RNP_LOAD_SAVE_PUBLIC_KEYS))
        return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot read GnuPG KBX public keys");
    } else {
      safe_snprintf(path, sizeof(path), "%s/pubring.gpg", home);
      if (load_store(ffi, path, "GPG", RNP_LOAD_SAVE_PUBLIC_KEYS))
        return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot read GnuPG public keyring");
    }
  }

  if (secret) {
    safe_snprintf(path, sizeof(path), "%s/private-keys-v1.d", home);
    if (load_store(ffi, path, "G10", RNP_LOAD_SAVE_SECRET_KEYS))
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Cannot read GnuPG software private keys");
  }

  *ffi_out = ffi;
  ffi = NULL;
  return ASCIICHAT_OK;
}

asciichat_error_t openpgp_local_key(const char *id, bool secret,
                                    rnp_ffi_t *ffi_out,
                                    rnp_key_handle_t *key_out) {
  if (!id || !ffi_out || !key_out)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP key ID or key output");
  *ffi_out = NULL;
  *key_out = NULL;
  rnp_ffi_t ffi = NULL;
  defer(openpgp_ffi_destroy(ffi));
  asciichat_error_t result = openpgp_local_store(secret, &ffi);
  if (result != ASCIICHAT_OK)
    return result;
  result = openpgp_find_key(ffi, id, secret, key_out);
  if (result != ASCIICHAT_OK)
    return result;
  *ffi_out = ffi;
  ffi = NULL;
  return ASCIICHAT_OK;
}

asciichat_error_t
openpgp_public_bytes(rnp_key_handle_t key,
                     uint8_t public_key[ED25519_PUBLIC_KEY_SIZE]) {
  if (!key || !public_key)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP key or public key output");
  uint8_t *packet = NULL;
  size_t length = 0;
  defer(rnp_buffer_destroy(packet));
  if (rnp_get_public_key_data(key, &packet, &length))
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Cannot export OpenPGP public key packet");
  openpgp_packet_header_t header;
  asciichat_error_t result =
      openpgp_parse_packet_header(packet, length, &header);
  if (result != ASCIICHAT_OK)
    return result;
  if (header.header_len > length ||
      header.length > length - header.header_len ||
      (header.tag != OPENPGP_TAG_PUBLIC_KEY && header.tag != 14))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid OpenPGP public key packet");

  openpgp_public_key_t parsed;
  result = openpgp_parse_public_key_packet(packet + header.header_len,
                                           header.length, &parsed);
  if (result == ASCIICHAT_OK)
    memcpy(public_key, parsed.pubkey, ED25519_PUBLIC_KEY_SIZE);
  return result;
}

/* Implemented in the pinned RNP source to avoid serializing secret MPIs. */
extern RNP_API rnp_result_t rnp_asciichat_ed25519_seed(rnp_key_handle_t key,
                                                       uint8_t *seed,
                                                       size_t size);

enum { OPENPGP_PASSPHRASE_ATTEMPTS = 3 };

typedef struct {
  rnp_key_handle_t key;
  const char *passphrase;
  rnp_result_t result;
} openpgp_unlock_attempt_t;

static platform_prompt_validation_t
try_openpgp_passphrase(const char *passphrase, void *context) {
  openpgp_unlock_attempt_t *attempt = context;
  attempt->passphrase = passphrase;
  attempt->result = rnp_key_unlock(attempt->key, NULL);
  attempt->passphrase = NULL;
  if (attempt->result == RNP_SUCCESS)
    return PLATFORM_PROMPT_ACCEPT;
  if (attempt->result == RNP_ERROR_BAD_PASSWORD)
    return PLATFORM_PROMPT_RETRY;
  return PLATFORM_PROMPT_ABORT;
}

static asciichat_error_t unlock_openpgp_key(rnp_ffi_t ffi,
                                            rnp_key_handle_t key) {
  const char *environment = SAFE_GETENV("ASCII_CHAT_KEY_PASSWORD");
  if ((environment && environment[0]) || !platform_is_interactive()) {
    if (rnp_key_unlock(key, NULL) == RNP_SUCCESS)
      return ASCIICHAT_OK;
    return SET_ERRNO(
        ERROR_INVALID_PASSWORD,
        "Cannot unlock OpenPGP key; check ASCII_CHAT_KEY_PASSWORD");
  }

  char passphrase[PASSWORD_BUFFER_SIZE] = {0};
  prompt_opts_t options = PROMPT_OPTS_PASSWORD;
  options.kind = UI_PROMPT_GPG_PASSPHRASE;
  openpgp_unlock_attempt_t attempt = {.key = key};
  if (rnp_ffi_set_pass_provider(ffi, openpgp_password, &attempt.passphrase))
    return SET_ERRNO(ERROR_CRYPTO_INIT,
                     "Cannot configure OpenPGP passphrase input");
  defer(rnp_ffi_set_pass_provider(ffi, openpgp_password, NULL));
  switch (platform_prompt_question_with_retry(
      "Enter passphrase for OpenPGP key", passphrase, sizeof(passphrase),
      options, OPENPGP_PASSPHRASE_ATTEMPTS, try_openpgp_passphrase, &attempt)) {
  case PLATFORM_PROMPT_VALIDATED:
    return ASCIICHAT_OK;
  case PLATFORM_PROMPT_INPUT_FAILED:
    return SET_ERRNO(ERROR_INVALID_PASSWORD,
                     "OpenPGP passphrase entry canceled or unavailable");
  case PLATFORM_PROMPT_ATTEMPTS_EXHAUSTED:
    return SET_ERRNO(ERROR_INVALID_PASSWORD,
                     "Incorrect OpenPGP passphrase after %d attempts",
                     OPENPGP_PASSPHRASE_ATTEMPTS);
  default:
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot unlock OpenPGP key: %s",
                     rnp_result_to_string(attempt.result));
  }
}

asciichat_error_t
openpgp_secret_bytes(rnp_ffi_t ffi, rnp_key_handle_t key,
                     uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                     uint8_t seed[ED25519_SEED_SIZE]) {
  if (!ffi || !key || !public_key || !seed)
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Missing OpenPGP context, key, public key, or seed output");

  bool locked = false;
  defer({
    if (locked)
      rnp_key_lock(key);
  });
  rnp_result_t rc = rnp_key_is_locked(key, &locked);
  if (rc)
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Cannot read OpenPGP secret key protection");
  if (locked) {
    asciichat_error_t unlock_result = unlock_openpgp_key(ffi, key);
    if (unlock_result != ASCIICHAT_OK)
      return unlock_result;
  }

  uint8_t extracted[ED25519_SEED_SIZE] = {0};
  uint8_t derived_public[ED25519_PUBLIC_KEY_SIZE];
  uint8_t expanded[ED25519_PRIVATE_KEY_SIZE] = {0};
  defer(sodium_memzero(extracted, sizeof(extracted)));
  defer(sodium_memzero(expanded, sizeof(expanded)));
  if (rnp_asciichat_ed25519_seed(key, extracted, sizeof(extracted)))
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Cannot read Ed25519 software key from OpenPGP store");
  asciichat_error_t result = openpgp_public_bytes(key, public_key);
  if (result != ASCIICHAT_OK)
    return result;
  if (crypto_sign_seed_keypair(derived_public, expanded, extracted) ||
      sodium_memcmp(public_key, derived_public, sizeof(derived_public)))
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "OpenPGP seed does not match its public key");

  memcpy(seed, extracted, sizeof(extracted));
  return ASCIICHAT_OK;
}

static asciichat_error_t imported_signing_key(const void *data, size_t size,
                                              uint8_t *public_key,
                                              uint8_t *seed) {
  if (!data || !size || size > OPENPGP_KEY_INPUT_LIMIT || !public_key)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid OpenPGP key input or output");

  rnp_ffi_t ffi = NULL;
  defer(openpgp_ffi_destroy(ffi));
  if (rnp_ffi_create(&ffi, "GPG", "GPG") ||
      rnp_ffi_set_pass_provider(ffi, openpgp_password, NULL))
    return SET_ERRNO(ERROR_CRYPTO_INIT, "Cannot initialize OpenPGP import");
  uint32_t flags = RNP_LOAD_SAVE_PUBLIC_KEYS;
  if (seed)
    flags |= RNP_LOAD_SAVE_SECRET_KEYS;
  asciichat_error_t rc = openpgp_import(ffi, data, size, flags);
  if (rc != ASCIICHAT_OK)
    return rc;

  rnp_identifier_iterator_t iterator = NULL;
  defer(rnp_identifier_iterator_destroy(iterator));
  if (rnp_identifier_iterator_create(ffi, &iterator, "fingerprint"))
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Cannot enumerate imported OpenPGP keys");
  const char *fingerprint = NULL;
  while (!rnp_identifier_iterator_next(iterator, &fingerprint) && fingerprint) {
    rnp_key_handle_t key = NULL;
    defer(rnp_key_handle_destroy(key));
    bool has_secret = false;
    if (rnp_locate_key(ffi, "fingerprint", fingerprint, &key) ||
        !openpgp_signing_key(key) ||
        (seed && (rnp_key_have_secret(key, &has_secret) || !has_secret)))
      continue;
    return seed ? openpgp_secret_bytes(ffi, key, public_key, seed)
                : openpgp_public_bytes(key, public_key);
  }
  return SET_ERRNO(ERROR_CRYPTO_KEY,
                   "No usable Ed25519 signing key in OpenPGP input");
}

asciichat_error_t
openpgp_import_secret(const void *data, size_t size,
                      uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                      uint8_t seed[ED25519_SEED_SIZE]) {
  if (!seed)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing OpenPGP secret key output");
  return imported_signing_key(data, size, public_key, seed);
}

asciichat_error_t
openpgp_import_public(const void *data, size_t size,
                      uint8_t public_key[ED25519_PUBLIC_KEY_SIZE]) {
  return imported_signing_key(data, size, public_key, NULL);
}

void openpgp_ffi_destroy(rnp_ffi_t ffi) {
  if (!ffi)
    return;
  rnp_ffi_destroy(ffi);
#if !defined(EMSCRIPTEN_BUILD) && OPENSSL_VERSION_NUMBER >= 0x30000000L
  // RNP's OpenSSL 3/4 backend explicitly loads and unloads the process-global
  // "default" provider, which disables automatic fallback loading for later
  // OpenSSL callers (libwebsockets, QUIC/ngtcp2, TLS).
  if (!OSSL_PROVIDER_available(NULL, "default")) {
    (void)OSSL_PROVIDER_load(NULL, "default");
  }
  ERR_clear_error();
#endif
}
