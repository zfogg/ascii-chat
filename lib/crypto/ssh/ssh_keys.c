/**
 * @file
 * @ingroup keys
 * @brief SSH key parsing and decryption backed by libssh
 */

/**
 * @weakgroup keys
 * @{
 */

#define SSH_PASSWORD_INPUT_BUFFER_SIZE 1024

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common.h>
#include <ascii-chat/crypto/crypto.h> // Includes <sodium.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/crypto/ssh/ssh_agent.h>
#include <ascii-chat/crypto/ssh/ssh_keys.h>
#include <ascii-chat/tui/notice.h>
#include <ascii-chat/util/bytes.h>
#include <ascii-chat/util/password.h>
#include <ascii-chat/util/path.h>
#include <ascii-chat/util/string.h>
#include <libplatform/filesystem.h>
#include <recast/defer.h>

#ifndef EMSCRIPTEN_BUILD
#include <ascii-chat-deps/bearssl/inc/bearssl.h>
#include <ascii-chat-deps/libsodium-bcrypt-pbkdf/include/sodium_bcrypt_pbkdf.h>
#include <libssh/libssh.h>
#endif

#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef _WIN32
#include <unistd.h>
#endif

// =============================================================================
// Internal OpenSSH Binary & PEM Helpers
// =============================================================================

static bool ssh_field_fits(size_t offset, size_t length, size_t end) {
  size_t field_end;
  return !ckd_add(&field_end, offset, length) && field_end <= end;
}

static asciichat_error_t base64_decode_ssh_key(const char *base64,
                                               size_t base64_len,
                                               uint8_t **blob_out,
                                               size_t *blob_len) {
  if (!base64 || base64_len == 0 || !blob_out || !blob_len) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid base64 decode parameters");
  }

  size_t max_decoded_len = (base64_len * 3) / 4 + 4;
  SAFE_MALLOC_DEFER_FREE(blob, max_decoded_len, uint8_t *);
  if (!blob) {
    return SET_ERRNO(ERROR_MEMORY,
                     "Failed to allocate memory for base64 decode");
  }

  size_t decoded_len = 0;
  if (sodium_base642bin(blob, max_decoded_len, base64, base64_len, " \t\r\n",
                        &decoded_len, NULL,
                        sodium_base64_VARIANT_ORIGINAL) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to decode base64 SSH key");
  }

  *blob_out = blob;
  blob = NULL;
  *blob_len = decoded_len;
  return ASCIICHAT_OK;
}

static asciichat_error_t decode_openssh_pem_blob(const char *pem_text,
                                                 const char *label,
                                                 uint8_t **blob_out,
                                                 size_t *blob_len_out) {
  const char *start = strstr(pem_text, "-----BEGIN OPENSSH PRIVATE KEY-----");
  const char *end = strstr(pem_text, "-----END OPENSSH PRIVATE KEY-----");
  if (!start || !end || end <= start) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Invalid OpenSSH private key PEM markers: %s", label);
  }
  start += strlen("-----BEGIN OPENSSH PRIVATE KEY-----");
  while (start < end && (*start == '\r' || *start == '\n')) {
    start++;
  }
  if (start >= end) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Empty OpenSSH private key body: %s",
                     label);
  }
  return base64_decode_ssh_key(start, (size_t)(end - start), blob_out,
                               blob_len_out);
}

/**
 * Parse an OpenSSH openssh-key-v1 binary blob header (and optionally the
 * unencrypted private section) to extract the Ed25519 public key and seed.
 */
static asciichat_error_t
parse_openssh_v1_blob(const uint8_t *blob, size_t blob_len, const char *label,
                      bool *is_encrypted, char *ciphername_out,
                      size_t ciphername_cap,
                      uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE],
                      uint8_t seed_out[ED25519_SEED_SIZE]) {
  static const char magic[] = "openssh-key-v1";
  size_t off = 0;
  if (blob_len < sizeof(magic) || memcmp(blob, magic, sizeof(magic)) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Invalid OpenSSH private key magic header: %s", label);
  }
  off += sizeof(magic);

  // ciphername
  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated ciphername: %s", label);
  uint32_t cipher_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, cipher_len, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated ciphername data: %s", label);
  bool encrypted = !(cipher_len == 4 && memcmp(blob + off, "none", 4) == 0);
  if (is_encrypted)
    *is_encrypted = encrypted;
  if (ciphername_out && ciphername_cap > 0) {
    size_t copy_len =
        cipher_len < ciphername_cap - 1 ? cipher_len : ciphername_cap - 1;
    memcpy(ciphername_out, blob + off, copy_len);
    ciphername_out[copy_len] = '\0';
  }
  off += cipher_len;

  // kdfname
  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated kdfname: %s", label);
  uint32_t kdf_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, kdf_len, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated kdfname data: %s", label);
  const uint8_t *kdf_ptr = blob + off;
  off += kdf_len;

  // kdfoptions
  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated kdfoptions: %s", label);
  uint32_t kdfopt_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, kdfopt_len, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated kdfoptions data: %s", label);
  if (kdf_len == 6 && memcmp(kdf_ptr, "bcrypt", 6) == 0) {
    if (kdfopt_len < 8)
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated bcrypt kdfoptions: %s",
                       label);
    const uint8_t *kdfopt_ptr = blob + off;
    uint32_t salt_len = read_u32_be(kdfopt_ptr);
    if (salt_len < 16 || salt_len > kdfopt_len - 8 ||
        (size_t)4 + salt_len + 4 != kdfopt_len) {
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid bcrypt salt length: %s",
                       label);
    }
    uint32_t rounds = read_u32_be(kdfopt_ptr + 4 + salt_len);
    if (rounds == 0 || rounds > 65536) {
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid bcrypt rounds (%u): %s",
                       rounds, label);
    }
  }
  off += kdfopt_len;

  // num_keys
  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated num_keys: %s", label);
  uint32_t num_keys = read_u32_be(blob + off);
  off += 4;
  if (num_keys != 1)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Unsupported OpenSSH key count (%u): %s",
                     num_keys, label);

  // public key blob: [len][keytype][pubkey_bytes]
  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated pubkey length: %s", label);
  uint32_t pub_blob_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, pub_blob_len, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated pubkey blob: %s", label);
  size_t pub_end = off + pub_blob_len;

  if (!ssh_field_fits(off, 4, pub_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated pubkey type length: %s",
                     label);
  uint32_t kt_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, kt_len, pub_end) || kt_len != 11 ||
      memcmp(blob + off, "ssh-ed25519", 11) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "OpenSSH key is not Ed25519 (only ssh-ed25519 supported): "
                     "%s",
                     label);
  }
  off += kt_len;

  if (!ssh_field_fits(off, 4, pub_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated Ed25519 pubkey length: %s",
                     label);
  uint32_t pk_len = read_u32_be(blob + off);
  off += 4;
  if (pk_len != ED25519_PUBLIC_KEY_SIZE ||
      !ssh_field_fits(off, pk_len, pub_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid Ed25519 pubkey size (%u): %s",
                     pk_len, label);

  uint8_t header_pk[ED25519_PUBLIC_KEY_SIZE];
  memcpy(header_pk, blob + off, ED25519_PUBLIC_KEY_SIZE);
  if (pubkey_out)
    memcpy(pubkey_out, header_pk, ED25519_PUBLIC_KEY_SIZE);
  off = pub_end;

  // private section: [len][check1:4][check2:4][keytype][pub][priv(64)][comment]
  // Validate the declared private section bounds even when only checking the
  // header or when the private payload is encrypted.
  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated privkey length: %s", label);
  uint32_t priv_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, priv_len, blob_len) || priv_len < 8)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated privkey section: %s", label);

  if (!seed_out) {
    return ASCIICHAT_OK;
  }
  if (encrypted) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Expected unencrypted OpenSSH private section: %s", label);
  }
  size_t priv_end = off + priv_len;

  uint32_t check1 = read_u32_be(blob + off);
  uint32_t check2 = read_u32_be(blob + off + 4);
  off += 8;
  if (check1 != check2) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "OpenSSH private key checkints mismatch: %s", label);
  }

  // keytype
  if (!ssh_field_fits(off, 4, priv_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated private keytype: %s", label);
  uint32_t p_kt_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, p_kt_len, priv_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated private keytype data: %s",
                     label);
  off += p_kt_len;

  // public key copy
  if (!ssh_field_fits(off, 4, priv_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated private pubkey: %s", label);
  uint32_t p_pk_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, p_pk_len, priv_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated private pubkey data: %s",
                     label);
  off += p_pk_len;

  // private key bytes: [32-byte seed][32-byte pubkey]
  if (!ssh_field_fits(off, 4, priv_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated Ed25519 secret length: %s",
                     label);
  uint32_t sk_len = read_u32_be(blob + off);
  off += 4;
  if (sk_len != ED25519_PRIVATE_KEY_SIZE ||
      !ssh_field_fits(off, sk_len, priv_end)) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid Ed25519 secret length (%u): %s",
                     sk_len, label);
  }

  if (sodium_memcmp(blob + off + ED25519_SEED_SIZE, header_pk,
                    ED25519_PUBLIC_KEY_SIZE) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "OpenSSH private key public key mismatch: %s", label);
  }
  memcpy(seed_out, blob + off, ED25519_SEED_SIZE);
  return ASCIICHAT_OK;
}

static asciichat_error_t read_ssh_key_file(const char *key_path,
                                           char **content_out) {
  char *normalized = NULL;
  defer(SAFE_FREE(normalized));
  const char *validated_path = key_path;
#ifndef EMSCRIPTEN_BUILD
  asciichat_error_t path_rc =
      path_validate_user_path(key_path, PATH_ROLE_KEY_PRIVATE, &normalized);
  if (path_rc != ASCIICHAT_OK)
    return path_rc;
  validated_path = normalized;
#endif

  FILE *f = platform_fopen("file_stream", validated_path, "rb");
  if (!f) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Failed to open SSH private key file: %s", key_path);
  }
  defer(SAFE_FCLOSE(f));

  if (fseek(f, 0, SEEK_END) != 0)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot seek SSH key file: %s",
                     key_path);
  long file_size = ftell(f);
  if (file_size <= 0 || file_size > 1024 * 1024) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid SSH key file size (%ld): %s",
                     file_size, key_path);
  }
  if (fseek(f, 0, SEEK_SET) != 0)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot rewind SSH key file: %s",
                     key_path);

  size_t len = (size_t)file_size;
  char *buf = SAFE_MALLOC(len + 1, char *);
  if (!buf)
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate SSH key buffer");
  if (fread(buf, 1, len, f) != len) {
    sodium_memzero(buf, len + 1);
    SAFE_FREE(buf);
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to read SSH key file: %s",
                     key_path);
  }
  buf[len] = '\0';
  *content_out = buf;
  return ASCIICHAT_OK;
}

#ifndef EMSCRIPTEN_BUILD
static bool ssh_private_key_from_agent(const char *key_path,
                                       private_key_t *key_out) {
  uint8_t pk[ED25519_PUBLIC_KEY_SIZE] = {0};
  asciichat_errno_scope_t probe = errno_scope_begin();
  asciichat_error_t rc =
      ssh_extract_ed25519_pubkey_from_private_file(key_path, pk);
  errno_scope_end(probe, ASCIICHAT_ERRNO_DISMISSED);
  if (rc != ASCIICHAT_OK) {
    return false;
  }

  public_key_t pub_key = {0};
  pub_key.type = KEY_TYPE_ED25519;
  memcpy(pub_key.key, pk, ED25519_PUBLIC_KEY_SIZE);
  if (!ssh_agent_has_key(&pub_key)) {
    return false;
  }

  memset(key_out, 0, sizeof(*key_out));
  key_out->type = KEY_TYPE_ED25519;
  key_out->use_ssh_agent = true;
  memcpy(key_out->public_key, pk, ED25519_PUBLIC_KEY_SIZE);
  memcpy(key_out->key.ed25519 + ED25519_SEED_SIZE, pk, ED25519_PUBLIC_KEY_SIZE);
  SAFE_STRNCPY(key_out->key_comment, "ssh-ed25519",
               sizeof(key_out->key_comment) - 1);
  log_debug("Using ssh-agent for key %s (password-free)", key_path);
  return true;
}

static void ssh_private_key_cache_in_agent(const char *key_path,
                                           const private_key_t *key_out) {
  asciichat_error_t agent_result = ssh_agent_add_key(key_out, key_path);
  if (agent_result == ASCIICHAT_OK) {
    log_debug("Added decrypted SSH key %s to ssh-agent", key_path);
  } else {
    log_debug("Could not cache SSH key in ssh-agent (non-fatal): %s",
              asciichat_error_format(NULL, agent_result));
  }
}

static int ssh_no_prompt_auth_cb(const char *prompt, char *buf, size_t len,
                                 int echo, int verify, void *userdata) {
  (void)prompt;
  (void)buf;
  (void)len;
  (void)echo;
  (void)verify;
  (void)userdata;
  return -1;
}

static asciichat_error_t read_ssh_passphrase(const char *key_path,
                                             char **password_out) {
  const char *env_password = platform_getenv("ASCII_CHAT_KEY_PASSWORD");
  if (env_password && env_password[0] != '\0') {
    char *pw = SAFE_CALLOC(PASSWORD_MAX_LEN, 1, char *);
    if (!pw)
      return SET_ERRNO(ERROR_MEMORY, "Failed to allocate passphrase buffer");
    asciichat_error_t rc =
        secret_resolve_value(env_password, pw, PASSWORD_MAX_LEN, true);
    if (rc != ASCIICHAT_OK) {
      sodium_memzero(pw, PASSWORD_MAX_LEN);
      SAFE_FREE(pw);
      return rc;
    }
    *password_out = pw;
    return ASCIICHAT_OK;
  }

  char *pw = SAFE_CALLOC(SSH_PASSWORD_INPUT_BUFFER_SIZE, 1, char *);
  if (!pw)
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate passphrase buffer");
  if (prompt_password_simple_kind("Encrypted SSH key - enter passphrase", pw,
                                  SSH_PASSWORD_INPUT_BUFFER_SIZE,
                                  UI_PROMPT_SSH_PASSPHRASE) != 0) {
    sodium_memzero(pw, SSH_PASSWORD_INPUT_BUFFER_SIZE);
    SAFE_FREE(pw);
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Failed to read passphrase for encrypted key: %s",
                     key_path);
  }
  *password_out = pw;
  return ASCIICHAT_OK;
}

static asciichat_error_t libssh_extract_ed25519(ssh_key skey, const char *label,
                                                private_key_t *key_out) {
  if (ssh_key_type(skey) != SSH_KEYTYPE_ED25519) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Unsupported SSH key type '%s' in %s (only ssh-ed25519 "
                     "is supported)",
                     ssh_key_type_to_char(ssh_key_type(skey)), label);
  }

  char *unenc_pem = NULL;
  if (ssh_pki_export_privkey_base64(skey, NULL, NULL, NULL, &unenc_pem) !=
          SSH_OK ||
      !unenc_pem) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "libssh failed to export decrypted Ed25519 key: %s",
                     label);
  }
  defer({
    sodium_memzero(unenc_pem, strlen(unenc_pem));
    ssh_string_free_char(unenc_pem);
  });

  uint8_t *blob = NULL;
  size_t blob_len = 0;
  asciichat_error_t rc =
      decode_openssh_pem_blob(unenc_pem, label, &blob, &blob_len);
  if (rc != ASCIICHAT_OK)
    return rc;
  defer({
    sodium_memzero(blob, blob_len);
    SAFE_FREE(blob);
  });

  uint8_t pk[ED25519_PUBLIC_KEY_SIZE] = {0};
  uint8_t seed[ED25519_SEED_SIZE] = {0};
  defer(sodium_memzero(seed, sizeof(seed)));
  rc = parse_openssh_v1_blob(blob, blob_len, label, NULL, NULL, 0, pk, seed);
  if (rc != ASCIICHAT_OK)
    return rc;

  memset(key_out, 0, sizeof(*key_out));
  key_out->type = KEY_TYPE_ED25519;
  memcpy(key_out->key.ed25519, seed, ED25519_SEED_SIZE);
  memcpy(key_out->key.ed25519 + ED25519_SEED_SIZE, pk, ED25519_PUBLIC_KEY_SIZE);
  memcpy(key_out->public_key, pk, ED25519_PUBLIC_KEY_SIZE);
  SAFE_STRNCPY(key_out->key_comment, "ssh-ed25519",
               sizeof(key_out->key_comment) - 1);
  return ASCIICHAT_OK;
}

/**
 * Decrypt OpenSSH AEAD-encrypted Ed25519 private keys (aes256-gcm@openssh.com
 * and chacha20-poly1305@openssh.com).
 *
 * TODO(libssh): Check upstream libssh (0.11.4 currently) for AEAD private-key
 * container support in src/pki_container_openssh.c:pki_private_key_decrypt().
 * In libssh 0.11.4, ssh_ciphertab entries for aes256-gcm@openssh.com and
 * chacha20-poly1305@openssh.com only populate .aead_decrypt (leaving .decrypt
 * NULL), and pki_private_key_decrypt() neither reads the trailing 16-byte AEAD
 * tag nor checks cipher.decrypt != NULL before calling cipher.decrypt().
 * Once upstream libssh fixes this, bump the libssh version in
 * cmake/deps/Libssh.cmake, route AEAD ciphers through
 * ssh_pki_import_privkey_base64(), and deprecate/remove this custom binary
 * AEAD implementation (along with the libsodium-bcrypt-pbkdf / BearSSL
 * includes here).
 */
static asciichat_error_t
decrypt_openssh_aead_ed25519(const uint8_t *blob, size_t blob_len,
                             const char *ciphername, const char *password,
                             const char *label, private_key_t *key_out) {
  static const char magic[] = "openssh-key-v1";
  size_t off = sizeof(magic);

  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated ciphername: %s", label);
  uint32_t clen = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, clen, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated ciphername data: %s", label);
  off += clen;

  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated kdfname: %s", label);
  uint32_t klen = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, klen, blob_len) || klen != 6 ||
      memcmp(blob + off, "bcrypt", 6) != 0)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Unsupported KDF in %s", label);
  off += klen;

  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated kdfoptions: %s", label);
  uint32_t opt_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, opt_len, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated kdfoptions data: %s", label);
  size_t opt_end = off + opt_len;
  if (!ssh_field_fits(off, 4, opt_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated bcrypt salt len: %s", label);
  uint32_t salt_len = read_u32_be(blob + off);
  off += 4;
  if (salt_len == 0 || !ssh_field_fits(off, salt_len, opt_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated bcrypt salt: %s", label);
  const uint8_t *salt = blob + off;
  off += salt_len;
  if (!ssh_field_fits(off, 4, opt_end))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated bcrypt rounds: %s", label);
  uint32_t rounds = read_u32_be(blob + off);
  off = opt_end;

  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated num_keys: %s", label);
  uint32_t num_keys = read_u32_be(blob + off);
  off += 4;
  if (num_keys != 1)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Unsupported key count: %s", label);
  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated pubkey len: %s", label);
  uint32_t pub_len = read_u32_be(blob + off);
  off += 4;
  if (!ssh_field_fits(off, pub_len, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated pubkey: %s", label);
  off += pub_len;

  if (!ssh_field_fits(off, 4, blob_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated encrypted len: %s", label);
  uint32_t enc_len = read_u32_be(blob + off);
  off += 4;
  if (enc_len < 16 || !ssh_field_fits(off, enc_len, blob_len) ||
      blob_len - (off + enc_len) < 16)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated AEAD payload/tag: %s", label);
  const uint8_t *enc = blob + off;
  const uint8_t *tag = blob + off + enc_len;

  const bool is_chacha =
      strcmp(ciphername, "chacha20-poly1305@openssh.com") == 0;
  const size_t derived_len = is_chacha ? 64 : 44;
  uint8_t derived[64] = {0};
  defer(sodium_memzero(derived, sizeof(derived)));
  if (sodium_bcrypt_pbkdf(password, strlen(password), salt, salt_len, derived,
                          derived_len, rounds) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "bcrypt_pbkdf failed: %s", label);
  }

  SAFE_MALLOC_DEFER_FREE(dec, enc_len, uint8_t *);
  if (!dec)
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate decrypted buffer");
  defer(sodium_memzero(dec, enc_len));

  if (is_chacha) {
    const uint8_t nonce8[crypto_stream_chacha20_NONCEBYTES] = {0};
    uint8_t poly_key[crypto_onetimeauth_poly1305_KEYBYTES] = {0};
    defer(sodium_memzero(poly_key, sizeof(poly_key)));
    crypto_stream_chacha20(poly_key, sizeof(poly_key), nonce8, derived);
    if (crypto_onetimeauth_poly1305_verify(tag, enc, enc_len, poly_key) != 0) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Incorrect passphrase or corrupted SSH key "
                       "(Poly1305 authentication failed): %s",
                       label);
    }
    crypto_stream_chacha20_xor_ic(dec, enc, enc_len, nonce8, 1, derived);
  } else {
    br_aes_ct_ctr_keys aes_ctx;
    br_aes_ct_ctr_init(&aes_ctx, derived, 32);
    br_gcm_context gcm;
    br_gcm_init(&gcm, &aes_ctx.vtable, br_ghash_ctmul);
    br_gcm_reset(&gcm, derived + 32, 12);
    br_gcm_flip(&gcm);
    memcpy(dec, enc, enc_len);
    br_gcm_run(&gcm, 0, dec, enc_len);
    if (br_gcm_check_tag(&gcm, tag) != 1) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Incorrect passphrase or corrupted SSH key "
                       "(GCM authentication failed): %s",
                       label);
    }
  }

  size_t doff = 0;
  if (enc_len < 8 || read_u32_be(dec) != read_u32_be(dec + 4))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Decrypted checkints mismatch: %s",
                     label);
  doff += 8;
  if (!ssh_field_fits(doff, 4, enc_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated decrypted keytype: %s",
                     label);
  uint32_t dkt = read_u32_be(dec + doff);
  doff += 4;
  if (!ssh_field_fits(doff, dkt, enc_len) || dkt != 11 ||
      memcmp(dec + doff, "ssh-ed25519", 11) != 0)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Decrypted key is not ssh-ed25519: %s",
                     label);
  doff += dkt;
  if (!ssh_field_fits(doff, 4, enc_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated decrypted pubkey: %s", label);
  uint32_t dpk = read_u32_be(dec + doff);
  doff += 4;
  if (dpk != ED25519_PUBLIC_KEY_SIZE || !ssh_field_fits(doff, dpk, enc_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid decrypted pubkey len: %s",
                     label);
  const uint8_t *pk_bytes = dec + doff;
  doff += dpk;
  if (!ssh_field_fits(doff, 4, enc_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated decrypted privkey: %s",
                     label);
  uint32_t dsk = read_u32_be(dec + doff);
  doff += 4;
  if (dsk != ED25519_PRIVATE_KEY_SIZE || !ssh_field_fits(doff, dsk, enc_len))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid decrypted privkey len: %s",
                     label);

  memset(key_out, 0, sizeof(*key_out));
  key_out->type = KEY_TYPE_ED25519;
  memcpy(key_out->key.ed25519, dec + doff, ED25519_PRIVATE_KEY_SIZE);
  memcpy(key_out->public_key, pk_bytes, ED25519_PUBLIC_KEY_SIZE);
  SAFE_STRNCPY(key_out->key_comment, "ssh-ed25519",
               sizeof(key_out->key_comment) - 1);
  return ASCIICHAT_OK;
}
#endif // !EMSCRIPTEN_BUILD

// =============================================================================
// Public API
// =============================================================================

asciichat_error_t
parse_ssh_ed25519_line(const char *line,
                       uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]) {
  if (!line || !ed25519_pk) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  while (*line == ' ' || *line == '\t')
    line++;

  if (strncmp(line, "ssh-ed25519 ", 12) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Invalid SSH public key: must start with 'ssh-ed25519 '");
  }

  const char *b64_start = line + 12;
  while (*b64_start == ' ' || *b64_start == '\t')
    b64_start++;

  const char *b64_end = b64_start;
  while (*b64_end != '\0' && *b64_end != ' ' && *b64_end != '\t' &&
         *b64_end != '\r' && *b64_end != '\n') {
    b64_end++;
  }
  size_t b64_len = (size_t)(b64_end - b64_start);
  if (b64_len == 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Empty base64 in SSH public key");
  }

#ifndef EMSCRIPTEN_BUILD
  (void)ssh_init();
  char *b64_copy = SAFE_MALLOC(b64_len + 1, char *);
  if (!b64_copy)
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate base64 copy");
  defer(SAFE_FREE(b64_copy));
  memcpy(b64_copy, b64_start, b64_len);
  b64_copy[b64_len] = '\0';

  ssh_key pubkey = NULL;
  if (ssh_pki_import_pubkey_base64(b64_copy, SSH_KEYTYPE_ED25519, &pubkey) !=
          SSH_OK ||
      !pubkey) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "libssh failed to parse ssh-ed25519 public key");
  }
  defer(ssh_key_free(pubkey));

  char *canon_b64 = NULL;
  if (ssh_pki_export_pubkey_base64(pubkey, &canon_b64) != SSH_OK ||
      !canon_b64) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "libssh failed to export ssh-ed25519 public key");
  }
  defer(ssh_string_free_char(canon_b64));

  uint8_t *wire_blob = NULL;
  size_t wire_len = 0;
  asciichat_error_t rc = base64_decode_ssh_key(canon_b64, strlen(canon_b64),
                                               &wire_blob, &wire_len);
  if (rc != ASCIICHAT_OK)
    return rc;
  defer(SAFE_FREE(wire_blob));

  if (wire_len != 4 + 11 + 4 + ED25519_PUBLIC_KEY_SIZE) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Unexpected ssh-ed25519 public key blob length: %zu",
                     wire_len);
  }
  memcpy(ed25519_pk, wire_blob + wire_len - ED25519_PUBLIC_KEY_SIZE,
         ED25519_PUBLIC_KEY_SIZE);
  return ASCIICHAT_OK;
#else
  uint8_t *blob = NULL;
  size_t blob_len = 0;
  asciichat_error_t rc =
      base64_decode_ssh_key(b64_start, b64_len, &blob, &blob_len);
  if (rc != ASCIICHAT_OK)
    return rc;
  defer(SAFE_FREE(blob));

  if (blob_len < 4 + 11 + 4 + ED25519_PUBLIC_KEY_SIZE) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "SSH public key blob too small: %zu",
                     blob_len);
  }
  uint32_t kt_len = read_u32_be(blob);
  if (kt_len != 11 || memcmp(blob + 4, "ssh-ed25519", 11) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "SSH public key is not ssh-ed25519");
  }
  uint32_t pk_len = read_u32_be(blob + 15);
  if (pk_len != ED25519_PUBLIC_KEY_SIZE || blob_len < 19 + pk_len) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid Ed25519 public key size: %u",
                     pk_len);
  }
  memcpy(ed25519_pk, blob + 19, ED25519_PUBLIC_KEY_SIZE);
  return ASCIICHAT_OK;
#endif
}

static asciichat_error_t parse_ssh_private_key_impl(const char *source,
                                                    private_key_t *key_out,
                                                    bool validate_only) {
  if (!source || !key_out)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing OpenSSH private key input");

  const char *text = source + strspn(source, " \t\r\n");
  const bool inline_key =
      strncmp(text, "-----BEGIN OPENSSH PRIVATE KEY-----",
              sizeof("-----BEGIN OPENSSH PRIVATE KEY-----") - 1) == 0;
  const char *key_path = inline_key ? "inline OpenSSH private key" : source;

  char *file_content = NULL;
  const char *pem_text = text;
  if (!inline_key) {
    asciichat_error_t rc = read_ssh_key_file(key_path, &file_content);
    if (rc != ASCIICHAT_OK)
      return rc;
    pem_text = file_content;
  }
  defer({
    if (file_content) {
      sodium_memzero(file_content, strlen(file_content));
      SAFE_FREE(file_content);
    }
  });

  // Validate OpenSSH header & detect whether the key is encrypted.
  uint8_t *raw_blob = NULL;
  size_t raw_blob_len = 0;
  asciichat_error_t hdr_rc =
      decode_openssh_pem_blob(pem_text, key_path, &raw_blob, &raw_blob_len);
  if (hdr_rc != ASCIICHAT_OK)
    return hdr_rc;
  defer({
    sodium_memzero(raw_blob, raw_blob_len);
    SAFE_FREE(raw_blob);
  });

  bool is_encrypted = false;
  char ciphername[64] = {0};
  uint8_t header_pk[ED25519_PUBLIC_KEY_SIZE] = {0};
  hdr_rc =
      parse_openssh_v1_blob(raw_blob, raw_blob_len, key_path, &is_encrypted,
                            ciphername, sizeof(ciphername), header_pk, NULL);
  if (hdr_rc != ASCIICHAT_OK)
    return hdr_rc;
  if (!is_encrypted) {
    uint8_t unenc_seed[ED25519_SEED_SIZE] = {0};
    defer(sodium_memzero(unenc_seed, sizeof(unenc_seed)));
    hdr_rc = parse_openssh_v1_blob(raw_blob, raw_blob_len, key_path, NULL, NULL,
                                   0, header_pk, unenc_seed);
    if (hdr_rc != ASCIICHAT_OK)
      return hdr_rc;
  }

#ifndef EMSCRIPTEN_BUILD
  if (!inline_key && !validate_only &&
      ssh_private_key_from_agent(key_path, key_out)) {
    return ASCIICHAT_OK;
  }
#endif

#ifdef EMSCRIPTEN_BUILD
  if (is_encrypted) {
    return SET_ERRNO(
        ERROR_NOT_SUPPORTED,
        "Passphrase-protected SSH keys are not supported in the browser");
  }
  uint8_t seed[ED25519_SEED_SIZE] = {0};
  defer(sodium_memzero(seed, sizeof(seed)));
  asciichat_error_t rc = parse_openssh_v1_blob(raw_blob, raw_blob_len, key_path,
                                               NULL, NULL, 0, header_pk, seed);
  if (rc != ASCIICHAT_OK)
    return rc;
  memset(key_out, 0, sizeof(*key_out));
  key_out->type = KEY_TYPE_ED25519;
  memcpy(key_out->key.ed25519, seed, ED25519_SEED_SIZE);
  memcpy(key_out->key.ed25519 + ED25519_SEED_SIZE, header_pk,
         ED25519_PUBLIC_KEY_SIZE);
  memcpy(key_out->public_key, header_pk, ED25519_PUBLIC_KEY_SIZE);
  SAFE_STRNCPY(key_out->key_comment, "ssh-ed25519",
               sizeof(key_out->key_comment) - 1);
  return ASCIICHAT_OK;
#else
  (void)ssh_init();

  if (is_encrypted) {
    const char *env_pw = platform_getenv("ASCII_CHAT_KEY_PASSWORD");
    if (validate_only && (!env_pw || env_pw[0] == '\0')) {
      return ASCIICHAT_OK;
    }

    char *password = NULL;
    asciichat_error_t pw_rc = read_ssh_passphrase(key_path, &password);
    if (pw_rc != ASCIICHAT_OK)
      return pw_rc;
    defer({
      sodium_memzero(password, strlen(password));
      SAFE_FREE(password);
    });

    asciichat_error_t rc = ASCIICHAT_OK;
    if (strcmp(ciphername, "aes256-gcm@openssh.com") == 0 ||
        strcmp(ciphername, "chacha20-poly1305@openssh.com") == 0) {
      rc = decrypt_openssh_aead_ed25519(raw_blob, raw_blob_len, ciphername,
                                        password, key_path, key_out);
    } else {
      ssh_key skey = NULL;
      if (ssh_pki_import_privkey_base64(pem_text, password,
                                        ssh_no_prompt_auth_cb, NULL,
                                        &skey) != SSH_OK ||
          !skey) {
        return SET_ERRNO(
            ERROR_CRYPTO_KEY,
            "Failed to decrypt SSH private key with libssh (wrong passphrase "
            "or corrupted key): %s",
            key_path);
      }
      defer(ssh_key_free(skey));
      rc = libssh_extract_ed25519(skey, key_path, key_out);
    }
    if (rc != ASCIICHAT_OK)
      return rc;

    if (!inline_key && !validate_only && ssh_agent_ensure_running()) {
      ssh_private_key_cache_in_agent(key_path, key_out);
    }
    return ASCIICHAT_OK;
  }

  ssh_key skey = NULL;
  if (ssh_pki_import_privkey_base64(pem_text, NULL, ssh_no_prompt_auth_cb, NULL,
                                    &skey) != SSH_OK ||
      !skey) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "libssh failed to parse OpenSSH private key: %s",
                     key_path);
  }
  defer(ssh_key_free(skey));

  asciichat_error_t rc = libssh_extract_ed25519(skey, key_path, key_out);
  if (rc != ASCIICHAT_OK)
    return rc;

  if (!inline_key && !validate_only && ssh_agent_is_available()) {
    ssh_private_key_cache_in_agent(key_path, key_out);
  }
  return ASCIICHAT_OK;
#endif
}

asciichat_error_t parse_ssh_private_key(const char *source,
                                        private_key_t *key_out) {
  return parse_ssh_private_key_impl(source, key_out, false);
}

asciichat_error_t validate_ssh_private_key(const char *source) {
  private_key_t key = {0};
  asciichat_error_t result = parse_ssh_private_key_impl(source, &key, true);
  sodium_memzero(&key, sizeof(key));
  return result;
}

asciichat_error_t ssh_extract_ed25519_pubkey_from_private_file(
    const char *key_path, uint8_t pubkey_out[ED25519_PUBLIC_KEY_SIZE]) {
  if (!key_path || !pubkey_out)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing SSH key path or output");

  char *file_content = NULL;
  asciichat_error_t rc = read_ssh_key_file(key_path, &file_content);
  if (rc != ASCIICHAT_OK)
    return rc;
  defer({
    sodium_memzero(file_content, strlen(file_content));
    SAFE_FREE(file_content);
  });

  uint8_t *blob = NULL;
  size_t blob_len = 0;
  rc = decode_openssh_pem_blob(file_content, key_path, &blob, &blob_len);
  if (rc != ASCIICHAT_OK)
    return rc;
  defer({
    sodium_memzero(blob, blob_len);
    SAFE_FREE(blob);
  });

  return parse_openssh_v1_blob(blob, blob_len, key_path, NULL, NULL, 0,
                               pubkey_out, NULL);
}

asciichat_error_t validate_ssh_key_file(const char *key_path) {
  if (!key_path) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters: key_path=%p",
                     key_path);
  }

  char *normalized_path = NULL;
  defer(SAFE_FREE(normalized_path));
#ifdef EMSCRIPTEN_BUILD
  static const char wasm_key_prefix[] = "/tmp/ascii-chat-key-";
  if (strncmp(key_path, wasm_key_prefix, sizeof(wasm_key_prefix) - 1) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid browser SSH key path");
  }
  const char *validated_path = key_path;
#else
  asciichat_error_t path_result = path_validate_user_path(
      key_path, PATH_ROLE_KEY_PRIVATE, &normalized_path);
  if (path_result != ASCIICHAT_OK) {
    return path_result;
  }
  const char *validated_path = normalized_path;
#endif

  FILE *test_file = platform_fopen("file_stream", validated_path, "rb");
  if (test_file == NULL) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot read key file: %s", key_path);
  }
  defer(SAFE_FCLOSE(test_file));

  char header[BUFFER_SIZE_SMALL];
  bool is_valid_key_file = false;
  size_t header_len = fread(header, 1, sizeof(header) - 1, test_file);
  if (header_len > 0) {
    header[header_len] = '\0';
    if (strstr(header, "BEGIN OPENSSH PRIVATE KEY") != NULL ||
        strstr(header, "BEGIN RSA PRIVATE KEY") != NULL ||
        strstr(header, "BEGIN EC PRIVATE KEY") != NULL ||
        strstr(header, "BEGIN PGP PRIVATE KEY") != NULL ||
        strstr(header, "BEGIN PGP SECRET KEY") != NULL) {
      is_valid_key_file = true;
    } else {
      uint8_t first_packet = (uint8_t)header[0];
      unsigned int packet_tag =
          (first_packet & 0x80u)
              ? ((first_packet & 0x40u) ? (first_packet & 0x3fu)
                                        : ((first_packet >> 2) & 0x0fu))
              : 0u;
      is_valid_key_file = packet_tag == 5u;
    }
  }

  if (!is_valid_key_file) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "File is not a valid SSH or GPG key: %s",
                     key_path);
  }

#ifndef _WIN32
  struct stat st;
  if (stat(validated_path, &st) == 0) {
    if ((st.st_mode & SSH_KEY_PERMISSIONS_MASK) != 0) {
      NOTICE(DANGER, "UNSAFE PRIVATE KEY PERMISSIONS",
             "SSH key file %s has overly permissive permissions: %o.\nRun "
             "chmod 600 on this key file before retrying.",
             key_path, st.st_mode & 0777);
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "SSH key file has overly permissive permissions: %s",
                       key_path);
    }
  }
#endif

  return ASCIICHAT_OK;
}

// =============================================================================
// Key Conversion Functions
// =============================================================================

asciichat_error_t
ed25519_to_x25519_public(const uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE],
                         uint8_t x25519_pk[X25519_KEY_SIZE]) {
  if (!ed25519_pk || !x25519_pk) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters: ed25519_pk=%p, x25519_pk=%p",
                     ed25519_pk, x25519_pk);
  }
  if (crypto_sign_ed25519_pk_to_curve25519(x25519_pk, ed25519_pk) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Failed to convert Ed25519 public key to X25519");
  }
  return ASCIICHAT_OK;
}

asciichat_error_t
ed25519_to_x25519_private(const uint8_t ed25519_sk[ED25519_PRIVATE_KEY_SIZE],
                          uint8_t x25519_sk[X25519_KEY_SIZE]) {
  if (!ed25519_sk || !x25519_sk) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters: ed25519_sk=%p, x25519_sk=%p",
                     ed25519_sk, x25519_sk);
  }
  if (crypto_sign_ed25519_sk_to_curve25519(x25519_sk, ed25519_sk) != 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Failed to convert Ed25519 private key to X25519");
  }
  return ASCIICHAT_OK;
}

/** @} */
