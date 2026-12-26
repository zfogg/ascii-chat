/**
 * @file
 * @ingroup acds_identity
 * @brief Identity key management implementation
 */

/**
 * @weakgroup acds_identity
 * @{
 */

#include <ascii-chat/crypto/crypto.h>
#include <ascii-chat/crypto/key_identity/keymask.h>
#include <ascii-chat/crypto/keys.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/crypto/ssh/ssh_keys.h>
#include <ascii-chat/discovery/identity.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/path.h>
#include <errno.h>
#include <libplatform/compiler.h>
#include <libplatform/filesystem.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <sodium.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

asciichat_error_t
acds_identity_generate(uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                       uint8_t secret_key[ED25519_PRIVATE_KEY_SIZE]) {
  if (!public_key || !secret_key) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "public_key and secret_key cannot be NULL");
  }

  // Generate Ed25519 keypair using libsodium
  if (crypto_sign_keypair(public_key, secret_key) != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "Failed to generate Ed25519 keypair");
  }

  log_debug("Generated new Ed25519 identity keypair");
  return ASCIICHAT_OK;
}

static asciichat_error_t
load_identity(const char *path, uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
              uint8_t secret_key[ED25519_PRIVATE_KEY_SIZE],
              bool validate_only) {
  if (!path || !public_key || !secret_key) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "path, public_key, and secret_key cannot be NULL");
  }

  if (private_key_is_inline(path))
    goto armored;

  struct stat info;
  FILE *fp = stat(path, &info) == 0 && S_ISREG(info.st_mode)
                 ? platform_fopen("file_stream", path, "rb")
                 : NULL;
  if (!fp) {
    if (errno == ENOENT) {
      return SET_ERRNO(ERROR_CONFIG, "Identity file does not exist: %s", path);
    }
    return SET_ERRNO_SYS(ERROR_CONFIG, "Failed to open identity file: %s",
                         path);
  }

  // Preserve the original raw libsodium identity format while accepting the
  // OpenSSH Ed25519 private keys used by the rest of ascii-chat.
  uint8_t raw_secret[crypto_sign_SECRETKEYBYTES];
  const size_t raw_bytes = fread(raw_secret, 1, sizeof(raw_secret), fp);
  const int trailing_byte = fgetc(fp);
  fclose(fp);
  if (raw_bytes == sizeof(raw_secret) && trailing_byte == EOF) {
    uint8_t derived_public[crypto_sign_PUBLICKEYBYTES];
    if (crypto_sign_ed25519_sk_to_pk(derived_public, raw_secret) != 0) {
      sodium_memzero(raw_secret, sizeof(raw_secret));
      return SET_ERRNO(
          ERROR_CONFIG,
          "Identity file contains an invalid Ed25519 secret key: %s", path);
    }
    memcpy(secret_key, raw_secret, sizeof(raw_secret));
    memcpy(public_key, derived_public, sizeof(derived_public));
    sodium_memzero(raw_secret, sizeof(raw_secret));
    log_info("Loaded raw Ed25519 identity from %s", path);
    return ASCIICHAT_OK;
  }
  sodium_memzero(raw_secret, sizeof(raw_secret));

armored:
  if (validate_only)
    return validate_private_key_input(path);
  private_key_t parsed_key = {0};
  asciichat_error_t parse_result = parse_private_key(path, &parsed_key);
  if (parse_result != ASCIICHAT_OK) {
    sodium_memzero(&parsed_key, sizeof(parsed_key));
    return parse_result;
  }
  if (parsed_key.type != KEY_TYPE_ED25519 || parsed_key.use_ssh_agent ||
      parsed_key.use_gpg_agent) {
    sodium_memzero(&parsed_key, sizeof(parsed_key));
    return SET_ERRNO(ERROR_CONFIG,
                     "Discovery identity requires an Ed25519 private key");
  }

  memcpy(secret_key, parsed_key.key.ed25519, crypto_sign_SECRETKEYBYTES);
  memcpy(public_key, parsed_key.public_key, crypto_sign_PUBLICKEYBYTES);
  sodium_memzero(&parsed_key, sizeof(parsed_key));
  log_info("Loaded Ed25519 discovery identity");
  return ASCIICHAT_OK;
}

asciichat_error_t
acds_identity_load(const char *path,
                   uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                   uint8_t secret_key[ED25519_PRIVATE_KEY_SIZE]) {
  return load_identity(path, public_key, secret_key, false);
}

asciichat_error_t acds_identity_validate(const char *source) {
  uint8_t public_key[ED25519_PUBLIC_KEY_SIZE];
  uint8_t secret_key[ED25519_PRIVATE_KEY_SIZE];
  asciichat_error_t result =
      load_identity(source, public_key, secret_key, true);
  sodium_memzero(secret_key, sizeof(secret_key));
  return result;
}

asciichat_error_t
acds_identity_save(const char *path,
                   const uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                   const uint8_t secret_key[ED25519_PRIVATE_KEY_SIZE]) {
  if (!path || !public_key || !secret_key) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "path, public_key, and secret_key cannot be NULL");
  }

  // Extract directory path and create all parent directories
  char dir_path[PLATFORM_MAX_PATH_LENGTH];
  SAFE_STRNCPY(dir_path, path, sizeof(dir_path));

  // Find last directory separator
  char *last_sep = strrchr(dir_path, '/');
  if (!last_sep) {
    last_sep = strrchr(dir_path, '\\');
  }

  if (last_sep) {
    *last_sep = '\0';

    // Create directory recursively (mkdir -p equivalent)
    asciichat_error_t result = platform_mkdir_recursive(dir_path, 0700);
    if (result != ASCIICHAT_OK) {
      return result;
    }
  }

  // Open file for writing (mode 0600 = owner read/write only)
  int fd =
      platform_open("identity_file", path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) {
    return SET_ERRNO_SYS(ERROR_CONFIG, "Failed to create identity file: %s",
                         path);
  }

  // Write secret key (64 bytes)
  ssize_t written = write(fd, secret_key, 64);
  close(fd);

  if (written != 64) {
    return SET_ERRNO(ERROR_CONFIG,
                     "Failed to write identity file (wrote %zd/64 bytes): %s",
                     written, path);
  }

  log_info("Saved identity to %s", path);
  return ASCIICHAT_OK;
}

void acds_identity_fingerprint(
    const uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
    char fingerprint[HEX_STRING_SIZE_32]) {
  if (!public_key || !fingerprint) {
    log_error("NULL parameters");
    return;
  }

  // Compute SHA256 hash of public key
  uint8_t hash[crypto_hash_sha256_BYTES];
  if (key_fingerprint_digest(public_key, hash) != ASCIICHAT_OK) {
    fingerprint[0] = '\0';
    return;
  }

  // Convert to hex string
  for (int i = 0; i < 32; i++) {
    safe_snprintf(&fingerprint[i * 2], 3, "%02x", hash[i]);
  }
  fingerprint[64] = '\0';
}

asciichat_error_t acds_identity_default_path(char *path_out, size_t path_size) {
  if (!path_out || path_size == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "path_out cannot be NULL and path_size must be > 0");
  }

  // Get platform-specific config directory (~/.config/ascii-chat/ or
  // %APPDATA%\ascii-chat\)
  char *config_dir = get_config_dir();
  if (!config_dir) {
    return SET_ERRNO(ERROR_CONFIG, "Failed to get config directory");
  }

  // Append "acds_identity" to config directory
  int written =
      safe_snprintf(path_out, path_size, "%sacds_identity", config_dir);
  free(config_dir);

  if (written < 0 || (size_t)written >= path_size) {
    return SET_ERRNO(ERROR_CONFIG, "Path buffer too small");
  }

  return ASCIICHAT_OK;
}

/** @} */
