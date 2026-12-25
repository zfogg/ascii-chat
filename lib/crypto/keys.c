/**
 * @file
 * @ingroup keys
 * @brief 🔑 High-level key management interface with SSH, GPG, and HTTPS key
 * support
 */

/**
 * @weakgroup keys
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define CRYPTO_KEYS_HEADER_BUFFER_SIZE 50

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common.h>
#include <ascii-chat/crypto/gpg/agent.h>
#include <ascii-chat/crypto/gpg/export.h> // For gpg_get_public_key()
#include <ascii-chat/crypto/gpg/gpg_keys.h>
#include <ascii-chat/crypto/gpg/openpgp.h>
#include <ascii-chat/crypto/https_keys.h>
#include <ascii-chat/crypto/key_types.h>
#include <ascii-chat/crypto/keys.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/crypto/ssh/ssh_agent.h>
#include <ascii-chat/crypto/ssh/ssh_keys.h>
#include <ascii-chat/network/http/client/client.h> // For https_get()
#include <ascii-chat/util/path.h>
#include <ascii-chat/util/string.h>
#include <ascii-chat/util/url.h> // For url_is_valid(), url_parse()
#include <ctype.h>
#include <libplatform/filesystem.h>
#include <recast/defer.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <util/string.h>

// =============================================================================
// High-Level Key Parsing Functions
// =============================================================================

asciichat_error_t parse_public_key(const char *input, public_key_t *key_out) {
  if (!input || !key_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters for public key parsing");
  }

  // Clear output structure
  memset(key_out, 0, sizeof(public_key_t));

  // Try SSH key parsing first (full format with prefix)
  if (strncmp(input, "ssh-ed25519", 11) == 0) {
    key_out->type = KEY_TYPE_ED25519;
    asciichat_error_t result = parse_ssh_ed25519_line(input, key_out->key);
    if (result == ASCIICHAT_OK) {
      platform_strncpy(key_out->comment, sizeof(key_out->comment),
                       "ssh-ed25519", sizeof(key_out->comment) - 1);
    }
    return result;
  }

  // Try raw base64 SSH public key (without "ssh-ed25519" prefix)
  // SSH Ed25519 public keys in base64 are typically ~68 characters
  size_t input_len = strlen(input);
  if (input_len >= 50 && input_len <= 80) {
    // Check if it looks like base64 (only contains valid base64 chars)
    bool looks_like_base64 = true;
    for (size_t i = 0; i < input_len; i++) {
      char c = input[i];
      if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=')) {
        looks_like_base64 = false;
        break;
      }
    }

    if (looks_like_base64) {
      // Try to decode as SSH public key blob
      SAFE_MALLOC_DEFER_FREE(blob, input_len, uint8_t *);
      size_t blob_len = 0;

      const char *end = NULL;
      int decode_result =
          sodium_base642bin(blob, input_len, input, input_len,
                            NULL, // ignore chars
                            &blob_len, &end, sodium_base64_VARIANT_ORIGINAL);

      if (decode_result == 0 &&
          blob_len >= 47) { // Minimum size: 4+11+4+32 = 51 bytes
        // Validate SSH key blob structure
        // Format: [4 bytes: length][11 bytes: "ssh-ed25519"][4 bytes:
        // length][32 bytes: key]
        if (blob_len >= 4) {
          uint32_t key_type_len = ((uint32_t)blob[0] << 24) |
                                  ((uint32_t)blob[1] << 16) |
                                  ((uint32_t)blob[2] << 8) | blob[3];
          if (key_type_len == 11 && blob_len >= 15 &&
              memcmp(blob + 4, "ssh-ed25519", 11) == 0) {
            // Valid ssh-ed25519 blob, extract the 32-byte public key
            if (blob_len >= 19) {
              uint32_t pubkey_len = ((uint32_t)blob[15] << 24) |
                                    ((uint32_t)blob[16] << 16) |
                                    ((uint32_t)blob[17] << 8) | blob[18];
              if (pubkey_len == 32 && blob_len >= 51) {
                // Extract Ed25519 public key
                key_out->type = KEY_TYPE_ED25519;
                memcpy(key_out->key, blob + 19, CRYPTO_PUBLIC_KEY_SIZE);
                platform_strncpy(key_out->comment, sizeof(key_out->comment),
                                 "raw-base64", sizeof(key_out->comment) - 1);
                return ASCIICHAT_OK;
              }
            }
          }
        }
      }
    }
  }

  // Try GPG key parsing
  if (strncmp(input, "gpg:", 4) == 0) {
    return parse_gpg_key(input + 4, key_out);
  }

  // Try HTTPS URLs (validated via production-grade URL regex)
  if (url_is_valid(input)) {
    // Parse HTTPS URL to extract hostname and path
    url_parts_t url_parts = {0};
    asciichat_error_t parse_result = url_parse(input, &url_parts);
    if (parse_result != ASCIICHAT_OK) {
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to parse HTTPS URL: %s",
                       input);
    }

    // Fetch the key via HTTPS
    char *response = https_get(url_parts.host, url_parts.path);
    url_parts_destroy(&url_parts);

    if (!response) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Failed to fetch key from HTTPS URL: %s", input);
    }

    // Parse the fetched content as a public key
    asciichat_error_t result = parse_public_key(response, key_out);
    SAFE_FREE(response);
    return result;
  }

  // Try HTTPS key fetching (GitHub/GitLab) - delegate to parse_public_keys and
  // return first
  if (strncmp(input, "github:", 7) == 0 || strncmp(input, "gitlab:", 7) == 0) {
    public_key_t keys[1];
    size_t num_keys = 0;
    asciichat_error_t result = parse_public_keys(input, keys, &num_keys, 1);
    if (result == ASCIICHAT_OK && num_keys > 0) {
      *key_out = keys[0];
    }
    return result;
  }

  // Try raw hex key (64 hex chars = 32 bytes)
  if (strlen(input) == 64) {
    // Check if it's valid hex
    bool is_valid_hex = true;
    for (int i = 0; i < 64; i++) {
      if (!((input[i] >= '0' && input[i] <= '9') ||
            (input[i] >= 'a' && input[i] <= 'f') ||
            (input[i] >= 'A' && input[i] <= 'F'))) {
        is_valid_hex = false;
        break;
      }
    }

    if (is_valid_hex) {
      // Assume it's a raw X25519 public key in hex (default for raw hex)
      key_out->type = KEY_TYPE_X25519;
      // Use hex_decode utility to safely decode hex string to binary
      if (hex_decode(input, key_out->key, 32) != ASCIICHAT_OK) {
        return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to decode hex key");
      }
      platform_strncpy(key_out->comment, sizeof(key_out->comment), "raw-hex",
                       sizeof(key_out->comment) - 1);
      return ASCIICHAT_OK;
    }
  }

  // Try PGP armored format (-----BEGIN PGP PUBLIC KEY BLOCK-----)
  if (strstr(input, "-----BEGIN PGP PUBLIC KEY BLOCK-----") != NULL) {
    return parse_gpg_key_binary((const uint8_t *)input, strlen(input), key_out);
  }

  if (path_looks_like_path(input)) {
    char *normalized_path = NULL;
    defer(SAFE_FREE(normalized_path));
    asciichat_error_t path_result =
        path_validate_user_path(input, PATH_ROLE_KEY_PUBLIC, &normalized_path);
    if (path_result != ASCIICHAT_OK) {
      return path_result;
    }

    FILE *f = platform_fopen("file_stream", normalized_path, "rb");
    if (f) {
      defer(SAFE_FCLOSE(f));
      char line[BUFFER_SIZE_LARGE];
      if (fgets(line, sizeof(line), f)) {
        uint8_t first_packet = (uint8_t)line[0];
        unsigned int packet_tag =
            (first_packet & 0x80u)
                ? ((first_packet & 0x40u) ? (first_packet & 0x3fu)
                                          : ((first_packet >> 2) & 0x0fu))
                : 0u;
        bool armored_gpg =
            strstr(line, "-----BEGIN PGP PUBLIC KEY BLOCK-----") != NULL;
        if (armored_gpg || packet_tag == 6u) {
          if (fseek(f, 0, SEEK_END) != 0) {
            return SET_ERRNO(ERROR_CRYPTO_KEY,
                             "Failed to seek OpenPGP public key file: %s",
                             input);
          }
          long file_size = ftell(f);
          if (file_size <= 0 || file_size > 1024 * 1024 ||
              fseek(f, 0, SEEK_SET) != 0) {
            return SET_ERRNO(ERROR_CRYPTO_KEY,
                             "Invalid OpenPGP public key file size: %ld bytes",
                             file_size);
          }
          SAFE_MALLOC_DEFER_FREE(file_content, (size_t)file_size, uint8_t *);
          size_t content_read = fread(file_content, 1, (size_t)file_size, f);
          SAFE_FCLOSE(f);
          if (content_read != (size_t)file_size) {
            return SET_ERRNO(ERROR_CRYPTO_KEY,
                             "Failed to read OpenPGP public key file: %s",
                             input);
          }
          asciichat_error_t result =
              parse_gpg_key_binary(file_content, content_read, key_out);
          return result;
        }
        SAFE_FCLOSE(f);
        // Remove newline
        line[strcspn(line, "\r\n")] = 0;
        return parse_public_key(line, key_out);
      }
    }
  }

  return SET_ERRNO(ERROR_CRYPTO_KEY, "Unsupported key format: %s", input);
}

static const char *private_key_text(const char *source) {
  return source + strspn(source, " \t\r\n");
}

bool private_key_is_inline(const char *source) {
  return source && strncmp(private_key_text(source), "-----BEGIN ",
                           sizeof("-----BEGIN ") - 1) == 0;
}

static bool openpgp_private_key_is_armored(const char *text) {
  return strncmp(text, "-----BEGIN PGP PRIVATE KEY",
                 sizeof("-----BEGIN PGP PRIVATE KEY") - 1) == 0 ||
         strncmp(text, "-----BEGIN PGP SECRET KEY",
                 sizeof("-----BEGIN PGP SECRET KEY") - 1) == 0;
}

static asciichat_error_t parse_openpgp_private_key(const void *data,
                                                   size_t size, bool armored,
                                                   bool validate_only,
                                                   private_key_t *key) {
  if (validate_only)
    return openpgp_validate_seckey(data, size, armored);
  uint8_t seed[ED25519_SEED_SIZE] = {0};
  defer(sodium_memzero(seed, sizeof(seed)));
  asciichat_error_t result =
      armored ? openpgp_parse_armored_seckey(data, key->public_key, seed)
              : openpgp_parse_binary_seckey(data, size, key->public_key, seed);
  if (result != ASCIICHAT_OK)
    return result;
  key->type = KEY_TYPE_ED25519;
  memcpy(key->key.ed25519, seed, sizeof(seed));
  memcpy(key->key.ed25519 + ED25519_SEED_SIZE, key->public_key,
         ED25519_PUBLIC_KEY_SIZE);
  safe_snprintf(key->key_comment, sizeof(key->key_comment),
                "OpenPGP Ed25519 key");
  return ASCIICHAT_OK;
}

static asciichat_error_t load_openpgp_private_key(const char *path,
                                                  bool armored,
                                                  bool validate_only,
                                                  private_key_t *key) {
  asciichat_error_t result = validate_ssh_key_file(path);
  if (result != ASCIICHAT_OK)
    return result;
  FILE *file = platform_fopen("file_stream", path, "rb");
  if (!file)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot open OpenPGP private key file");
  defer(SAFE_FCLOSE(file));
  if (fseek(file, 0, SEEK_END) != 0)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot seek OpenPGP private key file");
  const long file_size = ftell(file);
  if (file_size <= 0 || file_size > 1024 * 1024 ||
      fseek(file, 0, SEEK_SET) != 0)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid OpenPGP private key file size");
  const size_t size = (size_t)file_size;
  SAFE_MALLOC_DEFER_FREE(data, size + 1, char *);
  defer(sodium_memzero(data, size + 1));
  if (fread(data, 1, size, file) != size)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot read OpenPGP private key file");
  data[size] = '\0';
  return parse_openpgp_private_key(data, size, armored, validate_only, key);
}

typedef struct {
  const char *ssh_dir;
  const public_key_t *targets;
  size_t target_count;
  char matched_path[PLATFORM_MAX_PATH_LENGTH];
  bool found;
} ssh_dir_match_ctx_t;

static bool match_ssh_dir_entry(const platform_dir_entry_t *entry,
                                void *user_data) {
  ssh_dir_match_ctx_t *ctx = user_data;
  if (!entry || entry->is_dir || !entry->name)
    return true;
  size_t name_len = strlen(entry->name);
  if (name_len == 0)
    return true;

  public_key_t local_pub = {0};
  char priv_path[PLATFORM_MAX_PATH_LENGTH];

  if (name_len > 4 && strcmp(entry->name + name_len - 4, ".pub") == 0) {
    char pub_path[PLATFORM_MAX_PATH_LENGTH];
    int pub_len = safe_snprintf(pub_path, sizeof(pub_path), "%s%c%s",
                                ctx->ssh_dir, PATH_DELIM, entry->name);
    if (pub_len < 0 || (size_t)pub_len >= sizeof(pub_path))
      return true;

    int priv_len =
        safe_snprintf(priv_path, sizeof(priv_path), "%s%c%.*s", ctx->ssh_dir,
                      PATH_DELIM, (int)(name_len - 4), entry->name);
    if (priv_len < 0 || (size_t)priv_len >= sizeof(priv_path) ||
        !platform_is_regular_file(priv_path))
      return true;

    FILE *f = platform_fopen("ssh_pub_match", pub_path, "r");
    if (!f)
      return true;
    defer(SAFE_FCLOSE(f));

    char line[BUFFER_SIZE_LARGE];
    if (!fgets(line, sizeof(line), f))
      return true;

    if (parse_public_key(line, &local_pub) != ASCIICHAT_OK ||
        local_pub.type != KEY_TYPE_ED25519)
      return true;
  } else {
    // Also inspect OpenSSH private key files directly (no .pub required) by
    // reading the unencrypted public key from the openssh-key-v1 header.
    if (strcmp(entry->name, "config") == 0 ||
        strncmp(entry->name, "config.", 7) == 0 ||
        strcmp(entry->name, "known_hosts") == 0 ||
        strncmp(entry->name, "known_hosts.", 12) == 0 ||
        strcmp(entry->name, "authorized_keys") == 0 ||
        strncmp(entry->name, "authorized_keys.", 16) == 0)
      return true;

    int priv_len = safe_snprintf(priv_path, sizeof(priv_path), "%s%c%s",
                                 ctx->ssh_dir, PATH_DELIM, entry->name);
    if (priv_len < 0 || (size_t)priv_len >= sizeof(priv_path) ||
        !platform_is_regular_file(priv_path))
      return true;

    asciichat_errno_scope_t probe = errno_scope_begin();
    asciichat_error_t rc =
        ssh_extract_ed25519_pubkey_from_private_file(priv_path, local_pub.key);
    errno_scope_end(probe, ASCIICHAT_ERRNO_DISMISSED);
    if (rc != ASCIICHAT_OK)
      return true;
    local_pub.type = KEY_TYPE_ED25519;
  }

  for (size_t i = 0; i < ctx->target_count; i++) {
    if (memcmp(local_pub.key, ctx->targets[i].key, ED25519_PUBLIC_KEY_SIZE) ==
        0) {
      SAFE_STRNCPY(ctx->matched_path, priv_path, sizeof(ctx->matched_path));
      ctx->found = true;
      return false; // Stop iterating once the matching key is found
    }
  }
  return true;
}

static bool find_matching_ssh_private_key_in_home(const public_key_t *targets,
                                                  size_t target_count,
                                                  char *matched_path_out,
                                                  size_t matched_path_size) {
  const char *home = platform_get_home_dir();
  if (!home || !*home || !targets || target_count == 0)
    return false;
  char ssh_dir[PLATFORM_MAX_PATH_LENGTH];
  int len =
      safe_snprintf(ssh_dir, sizeof(ssh_dir), "%s%c.ssh", home, PATH_DELIM);
  if (len < 0 || (size_t)len >= sizeof(ssh_dir) ||
      !platform_is_directory(ssh_dir))
    return false;

  ssh_dir_match_ctx_t ctx = {
      .ssh_dir = ssh_dir,
      .targets = targets,
      .target_count = target_count,
      .found = false,
  };
  (void)platform_dir_foreach(ssh_dir, match_ssh_dir_entry, &ctx);
  if (!ctx.found)
    return false;
  SAFE_STRNCPY(matched_path_out, ctx.matched_path, matched_path_size);
  return true;
}

static void free_fetched_keys(char ***keys_ptr, size_t count) {
  if (!keys_ptr || !*keys_ptr)
    return;
  char **keys = *keys_ptr;
  for (size_t i = 0; i < count; i++) {
    SAFE_FREE(keys[i]);
  }
  SAFE_FREE(keys);
  *keys_ptr = NULL;
}

static asciichat_error_t parse_private_key_impl(const char *key_path,
                                                private_key_t *key_out,
                                                bool validate_only) {
  if (!key_path || !*key_path || !key_out)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing private key input or output");
  memset(key_out, 0, sizeof(*key_out));

  if (private_key_is_inline(key_path)) {
    const char *text = private_key_text(key_path);
    if (openpgp_private_key_is_armored(text))
      return parse_openpgp_private_key(text, strlen(text), true, validate_only,
                                       key_out);
    if (strncmp(text, "-----BEGIN OPENSSH PRIVATE KEY-----",
                sizeof("-----BEGIN OPENSSH PRIVATE KEY-----") - 1) == 0)
      return validate_only ? validate_ssh_private_key(text)
                           : parse_ssh_private_key(text, key_out);
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Unsupported inline private key format");
  }

  // Check for remote GitHub/GitLab identity references:
  //   - github:<user> / gitlab:<user>         -> fetch SSH keys, match in
  //   ssh-agent
  //   - github:<user>.gpg / gitlab:<user>.gpg -> fetch GPG keys, match in
  //   gpg-agent
  if (strncmp(key_path, "github:", 7) == 0 ||
      strncmp(key_path, "gitlab:", 7) == 0) {
    const char *username = key_path + 7;
    if (!*username) {
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Empty username in key specification");
    }
    if (validate_only) {
      return ASCIICHAT_OK;
    }

    const bool is_github = (strncmp(key_path, "github:", 7) == 0);
    const size_t user_len = strlen(username);
    const bool is_gpg =
        (user_len > 4 && strcmp(username + user_len - 4, ".gpg") == 0);

    char **keys = NULL;
    size_t num_fetched_keys = 0;
    asciichat_error_t fetch_result;
    if (is_github) {
      fetch_result =
          is_gpg ? fetch_github_gpg_keys(username, &keys, &num_fetched_keys)
                 : fetch_github_ssh_keys(username, &keys, &num_fetched_keys);
    } else {
      fetch_result =
          is_gpg ? fetch_gitlab_gpg_keys(username, &keys, &num_fetched_keys)
                 : fetch_gitlab_ssh_keys(username, &keys, &num_fetched_keys);
    }
    if (fetch_result != ASCIICHAT_OK || num_fetched_keys == 0) {
      return SET_ERRNO(
          ERROR_CRYPTO_KEY, "Failed to fetch %s keys from %s for user: %s",
          is_gpg ? "GPG" : "SSH", is_github ? "GitHub" : "GitLab", username);
    }
    defer(free_fetched_keys(&keys, num_fetched_keys));

    if (is_gpg) {
      uint8_t public_key[ED25519_PUBLIC_KEY_SIZE];
      char keygrip[MAX_GPG_KEYGRIP_LEN] = {0};
      char matched_local_grip[MAX_GPG_KEYGRIP_LEN] = {0};
      bool found_in_local_db = false;
      for (size_t i = 0; i < num_fetched_keys; i++) {
        if (!keys[i])
          continue;
        bool local_hit = false;
        if (gpg_find_agent_key_in_armored(keys[i], strlen(keys[i]), public_key,
                                          keygrip,
                                          &local_hit) == ASCIICHAT_OK) {
          key_out->type = KEY_TYPE_ED25519;
          key_out->use_gpg_agent = true;
          key_out->use_ssh_agent = false;
          memcpy(key_out->public_key, public_key, ED25519_PUBLIC_KEY_SIZE);
          memset(key_out->key.ed25519, 0, ED25519_PRIVATE_KEY_SIZE);
          memcpy(key_out->key.ed25519 + ED25519_SEED_SIZE, public_key,
                 ED25519_PUBLIC_KEY_SIZE);
          platform_strncpy(key_out->gpg_keygrip, sizeof(key_out->gpg_keygrip),
                           keygrip, sizeof(key_out->gpg_keygrip) - 1);
          safe_snprintf(key_out->key_comment, sizeof(key_out->key_comment),
                        "%s", key_path);
          log_debug("Matched GPG key from %s in gpg-agent (keygrip: %.40s)",
                    key_path, keygrip);
          return ASCIICHAT_OK;
        }
        if (local_hit && !found_in_local_db) {
          found_in_local_db = true;
          platform_strncpy(matched_local_grip, sizeof(matched_local_grip),
                           keygrip, sizeof(matched_local_grip) - 1);
        }
      }
      if (found_in_local_db) {
        return SET_ERRNO(
            ERROR_CRYPTO_KEY,
            "Matched GPG key (keygrip %.40s) for %s in your local GnuPG "
            "database, but gpg-agent does not have it unlocked. Start "
            "gpg-agent and unlock this key via pinentry.",
            matched_local_grip, key_path);
      }
      return SET_ERRNO(
          ERROR_CRYPTO_KEY,
          "No Ed25519 GPG key from %s was found in gpg-agent or your local "
          "GnuPG database",
          key_path);
    }

    public_key_t ed25519_keys[64];
    size_t ed25519_count = 0;
    for (size_t i = 0; i < num_fetched_keys; i++) {
      public_key_t pub_key = {0};
      if (!keys[i] || parse_public_key(keys[i], &pub_key) != ASCIICHAT_OK ||
          pub_key.type != KEY_TYPE_ED25519) {
        continue;
      }
      if (ssh_agent_has_key(&pub_key)) {
        key_out->type = KEY_TYPE_ED25519;
        key_out->use_ssh_agent = true;
        key_out->use_gpg_agent = false;
        memcpy(key_out->public_key, pub_key.key, ED25519_PUBLIC_KEY_SIZE);
        memset(key_out->key.ed25519, 0, ED25519_PRIVATE_KEY_SIZE);
        memcpy(key_out->key.ed25519 + ED25519_SEED_SIZE, pub_key.key,
               ED25519_PUBLIC_KEY_SIZE);
        safe_snprintf(key_out->key_comment, sizeof(key_out->key_comment), "%s",
                      key_path);
        log_debug("Matched SSH key from %s in ssh-agent", key_path);
        return ASCIICHAT_OK;
      }
      if (ed25519_count < sizeof(ed25519_keys) / sizeof(ed25519_keys[0])) {
        ed25519_keys[ed25519_count++] = pub_key;
      }
    }

    char matched_ssh_path[PLATFORM_MAX_PATH_LENGTH];
    if (ed25519_count > 0 && find_matching_ssh_private_key_in_home(
                                 ed25519_keys, ed25519_count, matched_ssh_path,
                                 sizeof(matched_ssh_path))) {
      log_debug("Found matching local SSH key %s for %s; loading",
                matched_ssh_path, key_path);
      asciichat_error_t load_err =
          parse_ssh_private_key(matched_ssh_path, key_out);
      if (load_err != ASCIICHAT_OK) {
        return SET_ERRNO(
            ERROR_CRYPTO_KEY,
            "Matched SSH key '%s' for %s, but could not unlock or load it into "
            "ssh-agent. Run 'ssh-add %s' to unlock it via your agent's "
            "pinentry/askpass.",
            matched_ssh_path, key_path, matched_ssh_path);
      }
      if (!key_out->use_ssh_agent && ssh_agent_is_available()) {
        (void)ssh_agent_add_key(key_out, matched_ssh_path);
      }
      return ASCIICHAT_OK;
    }

    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "No Ed25519 SSH key from %s was found in ssh-agent or ~/.ssh",
        key_path);
  }

  // Check for GPG key format: "gpg:KEYID" where KEYID is 8, 16, or 40 hex chars
  // - 8 chars: short key ID (last 8 chars of fingerprint)
  // - 16 chars: long key ID (last 16 chars of fingerprint)
  // - 40 chars: full fingerprint
  if (strncmp(key_path, "gpg:", 4) == 0) {
    const char *key_id = key_path + 4; // Skip "gpg:" prefix

    // Validate key ID format (must be 8, 16, or 40 hex characters)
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

    // Get public key and keygrip from GPG keyring
    uint8_t public_key[ED25519_PUBLIC_KEY_SIZE];
    char keygrip[MAX_GPG_KEYGRIP_LEN];
    if (gpg_get_public_key(key_id, public_key, keygrip) != 0) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Failed to get public key from GPG for key ID: %s",
                       key_id);
    }

    // Populate private_key_t structure for GPG agent use
    key_out->type = KEY_TYPE_ED25519;
    key_out->use_gpg_agent = true;
    key_out->use_ssh_agent = false;

    // Store public key (for handshake and verification)
    memcpy(key_out->public_key, public_key, ED25519_PUBLIC_KEY_SIZE);

    // Store keygrip (for GPG agent signing operations)
    platform_strncpy(key_out->gpg_keygrip, sizeof(key_out->gpg_keygrip),
                     keygrip, sizeof(key_out->gpg_keygrip) - 1);

    // Store comment for display
    safe_snprintf(key_out->key_comment, sizeof(key_out->key_comment),
                  "GPG key %s", key_id);

    // Clear the key.ed25519 field (we don't have the private key in memory)
    // The private key stays protected in GPG agent
    memset(key_out->key.ed25519, 0, ED25519_PRIVATE_KEY_SIZE);

    // Set the public key in the second half of ed25519 key (standard Ed25519
    // format) This is for compatibility with code that expects the public key
    // at offset 32
    memcpy(key_out->key.ed25519 + ED25519_SEED_SIZE, public_key,
           ED25519_PUBLIC_KEY_SIZE);

    log_debug("Loaded GPG key %s (keygrip: %.40s) for agent signing", key_id,
              keygrip);
    return ASCIICHAT_OK;
  }

  char *normalized_path = NULL;
  defer(SAFE_FREE(normalized_path));
  asciichat_error_t result = path_validate_user_path(
      key_path, PATH_ROLE_KEY_PRIVATE, &normalized_path);
  if (result != ASCIICHAT_OK)
    return result;
  FILE *file = platform_fopen("file_stream", normalized_path, "rb");
  if (!file)
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Cannot open identity key file for reading");
  char header[CRYPTO_KEYS_HEADER_BUFFER_SIZE];
  const size_t size = fread(header, 1, sizeof(header) - 1, file);
  SAFE_FCLOSE(file);
  header[size] = '\0';

  const bool armored = openpgp_private_key_is_armored(private_key_text(header));
  const uint8_t first_packet = (uint8_t)header[0];
  const unsigned int tag =
      (first_packet & 0x80u)
          ? ((first_packet & 0x40u) ? (first_packet & 0x3fu)
                                    : ((first_packet >> 2) & 0x0fu))
          : 0u;
  if (armored || tag == 5u)
    return load_openpgp_private_key(normalized_path, armored, validate_only,
                                    key_out);
  return validate_only ? validate_ssh_private_key(normalized_path)
                       : parse_ssh_private_key(normalized_path, key_out);
}

asciichat_error_t parse_private_key(const char *source, private_key_t *key) {
  return parse_private_key_impl(source, key, false);
}

asciichat_error_t validate_private_key_input(const char *source) {
  private_key_t key = {0};
  asciichat_error_t result = parse_private_key_impl(source, &key, true);
  sodium_memzero(&key, sizeof(key));
  return result;
}

// =============================================================================
// Multi-Key Public Key Parsing
// =============================================================================

asciichat_error_t parse_public_keys(const char *input, public_key_t *keys_out,
                                    size_t *num_keys, size_t max_keys) {
  if (!input || !keys_out || !num_keys || max_keys == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters for multi-key parsing");
  }

  *num_keys = 0;

  // Handle comma-separated key specifiers
  if (strchr(input, ',') != NULL) {
    size_t input_len = strlen(input);
    char *input_copy = SAFE_MALLOC(input_len + 1, char *);
    memcpy(input_copy, input, input_len + 1);

    char *saveptr = NULL;
    char *specifier = platform_strtok_r(input_copy, ",", &saveptr);

    while (specifier != NULL && *num_keys < max_keys) {
      // Trim leading/trailing whitespace
      while (*specifier && isspace((unsigned char)*specifier)) {
        specifier++;
      }
      char *end = specifier + strlen(specifier) - 1;
      while (end > specifier && isspace((unsigned char)*end)) {
        *end-- = '\0';
      }

      // Skip empty specifiers
      if (strlen(specifier) > 0) {
        // Recursively parse this single specifier (will not re-enter comma
        // handling)
        size_t current_num = 0;
        asciichat_error_t result =
            parse_public_keys(specifier, &keys_out[*num_keys], &current_num,
                              max_keys - *num_keys);
        if (result == ASCIICHAT_OK && current_num > 0) {
          *num_keys += current_num;
        } else {
          log_warn("Failed to parse key specifier: %s", specifier);
          // Continue parsing remaining specifiers even if one fails
        }
      }

      specifier = platform_strtok_r(NULL, ",", &saveptr);
    }

    SAFE_FREE(input_copy);

    if (*num_keys == 0) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "No valid keys found in comma-separated list: %s",
                       input);
    }
    return ASCIICHAT_OK;
  }

  // Check for direct SSH Ed25519 key format BEFORE checking for file paths
  // (SSH keys can contain '/' in base64, which would match
  // path_looks_like_path)
  if (strncmp(input, "ssh-ed25519", 11) == 0) {
    asciichat_error_t result = parse_public_key(input, &keys_out[0]);
    if (result == ASCIICHAT_OK) {
      *num_keys = 1;
    }
    return result;
  }

  // Check if this is a GitHub/GitLab reference - these support multiple keys
  if (strncmp(input, "github:", 7) == 0 || strncmp(input, "gitlab:", 7) == 0) {
    const char *username = input + 7; // Skip "github:" or "gitlab:"
    bool is_github = (strncmp(input, "github:", 7) == 0);
    bool is_gpg = (strstr(username, ".gpg") != NULL);

    char **keys = NULL;
    size_t num_fetched_keys = 0;
    asciichat_error_t result;

    if (is_github) {
      if (is_gpg) {
        result = fetch_github_gpg_keys(username, &keys, &num_fetched_keys);
      } else {
        result = fetch_github_ssh_keys(username, &keys, &num_fetched_keys);
      }
    } else {
      if (is_gpg) {
        result = fetch_gitlab_gpg_keys(username, &keys, &num_fetched_keys);
      } else {
        result = fetch_gitlab_ssh_keys(username, &keys, &num_fetched_keys);
      }
    }

    if (result != ASCIICHAT_OK || num_fetched_keys == 0) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Failed to fetch keys from %s for user: %s",
                       is_github ? "GitHub" : "GitLab", username);
    }

    // Parse each fetched key (only Ed25519 keys will succeed)
    for (size_t i = 0; i < num_fetched_keys && *num_keys < max_keys; i++) {
      if (parse_public_key(keys[i], &keys_out[*num_keys]) == ASCIICHAT_OK) {
        (*num_keys)++;
      }
      // Non-Ed25519 keys are silently skipped
    }

    // Free the keys array
    for (size_t i = 0; i < num_fetched_keys; i++) {
      SAFE_FREE(keys[i]);
    }
    SAFE_FREE(keys);

    if (*num_keys == 0) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "No valid Ed25519 keys found for %s user: %s",
                       is_github ? "GitHub" : "GitLab", username);
    }

    log_debug("Parsed %zu Ed25519 key(s) from %s user: %s", *num_keys,
              is_github ? "GitHub" : "GitLab", username);
    return ASCIICHAT_OK;
  }

  // For file paths, delegate to parse_keys_from_file
  if (path_looks_like_path(input)) {
    return parse_keys_from_file(input, keys_out, num_keys, max_keys);
  }

  // For all other formats, use single-key parsing
  asciichat_error_t result = parse_public_key(input, &keys_out[0]);
  if (result == ASCIICHAT_OK) {
    *num_keys = 1;
  }
  return result;
}

// =============================================================================
// Key Conversion Functions
// =============================================================================

asciichat_error_t public_key_to_x25519(const public_key_t *key,
                                       uint8_t x25519_pk[X25519_KEY_SIZE]) {
  if (!key || !x25519_pk) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  if (key->type == KEY_TYPE_X25519) {
    // Passthrough for X25519 keys
    memcpy(x25519_pk, key->key, X25519_KEY_SIZE);
    return ASCIICHAT_OK;
  }

  if (key->type == KEY_TYPE_ED25519) {
    // Convert Ed25519 to X25519
    return ed25519_to_x25519_public(key->key, x25519_pk);
  }

  return SET_ERRNO(ERROR_CRYPTO_KEY,
                   "Unsupported key type for X25519 conversion: %d", key->type);
}

asciichat_error_t private_key_to_x25519(const private_key_t *key,
                                        uint8_t x25519_sk[X25519_KEY_SIZE]) {
  if (!key || !x25519_sk) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  if (key->type == KEY_TYPE_X25519) {
    // Passthrough for X25519 keys
    memcpy(x25519_sk, key->key.x25519, X25519_KEY_SIZE);
    return ASCIICHAT_OK;
  }

  if (key->type == KEY_TYPE_ED25519) {
    // Convert Ed25519 to X25519 (Ed25519 private key is 64 bytes: seed +
    // public)
    return ed25519_to_x25519_private(key->key.ed25519, x25519_sk);
  }

  return SET_ERRNO(ERROR_CRYPTO_KEY,
                   "Unsupported key type for X25519 conversion: %d", key->type);
}

// =============================================================================
// HTTPS Key Fetching Wrapper Functions
// =============================================================================

asciichat_error_t fetch_github_keys(const char *username, char ***keys_out,
                                    size_t *num_keys, bool use_gpg) {
  if (!username || !keys_out || !num_keys) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  if (use_gpg) {
    return fetch_github_gpg_keys(username, keys_out, num_keys);
  } else {
    return fetch_github_ssh_keys(username, keys_out, num_keys);
  }
}

asciichat_error_t fetch_gitlab_keys(const char *username, char ***keys_out,
                                    size_t *num_keys, bool use_gpg) {
  if (!username || !keys_out || !num_keys) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  if (use_gpg) {
    return fetch_gitlab_gpg_keys(username, keys_out, num_keys);
  } else {
    return fetch_gitlab_ssh_keys(username, keys_out, num_keys);
  }
}

// =============================================================================
// Key Formatting Functions
// =============================================================================

asciichat_error_t parse_keys_from_file(const char *path, public_key_t *keys,
                                       size_t *num_keys, size_t max_keys) {
  if (!path || !keys || !num_keys || max_keys == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters for key file parsing");
  }

  *num_keys = 0;

  if (!path_looks_like_path(path)) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid keys file path: %s", path);
  }

  char *normalized_path = NULL;
  defer(SAFE_FREE(normalized_path));
  asciichat_error_t path_result =
      path_validate_user_path(path, PATH_ROLE_CLIENT_KEYS, &normalized_path);
  if (path_result != ASCIICHAT_OK) {
    return path_result;
  }

  FILE *f = platform_fopen("file_stream", normalized_path, "rb");
  if (!f) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to open keys file: %s", path);
  }

  defer(SAFE_FCLOSE(f));

  char line[BUFFER_SIZE_LARGE];
  bool has_first_line = fgets(line, sizeof(line), f) != NULL;
  uint8_t first_packet = has_first_line ? (uint8_t)line[0] : 0;
  unsigned int first_packet_tag =
      (first_packet & 0x80u)
          ? ((first_packet & 0x40u) ? (first_packet & 0x3fu)
                                    : ((first_packet >> 2) & 0x0fu))
          : 0u;
  if (has_first_line &&
      (strstr(line, "-----BEGIN PGP PUBLIC KEY BLOCK-----") != NULL ||
       first_packet_tag == 6u)) {
    if (fseek(f, 0, SEEK_END) != 0) {
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to seek OpenPGP key file: %s",
                       path);
    }
    long file_size = ftell(f);
    if (file_size <= 0 || file_size > 1024 * 1024 ||
        fseek(f, 0, SEEK_SET) != 0) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Invalid OpenPGP key file size: %ld bytes", file_size);
    }
    SAFE_MALLOC_DEFER_FREE(armored_key, (size_t)file_size + 1, char *);
    size_t bytes_read = fread(armored_key, 1, (size_t)file_size, f);

    if (bytes_read != (size_t)file_size) {
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to read OpenPGP key file: %s",
                       path);
    }
    asciichat_error_t result;
    if (first_packet_tag == 6u) {
      result = parse_gpg_key_binary((const uint8_t *)armored_key, bytes_read,
                                    &keys[0]);
    } else {
      armored_key[bytes_read] = '\0';
      result = parse_public_key(armored_key, &keys[0]);
    }

    if (result == ASCIICHAT_OK)
      *num_keys = 1;
    return result;
  }
  rewind(f);
  while (fgets(line, sizeof(line), f) && *num_keys < max_keys) {
    // Remove newline
    line[strcspn(line, "\r\n")] = 0;

    // Skip empty lines and comments
    if (strlen(line) == 0 || line[0] == '#') {
      continue;
    }

    if (parse_public_key(line, &keys[*num_keys]) == ASCIICHAT_OK) {
      (*num_keys)++;
    }
  }

  return ASCIICHAT_OK;
}

void format_public_key(const public_key_t *key, char *output,
                       size_t output_size) {
  if (!key || !output || output_size == 0) {
    return;
  }

  if (key->type == KEY_TYPE_ED25519) {
    // Format as SSH Ed25519 public key
    // Simple base64 encoding for 32 bytes = 43 chars + padding
    // For now, just use hex encoding
    char hex_key[HEX_STRING_SIZE_32];
    for (size_t i = 0; i < 32; i++) {
      char hex_byte[3];
      safe_snprintf(hex_byte, sizeof(hex_byte), "%02x", key->key[i]);
      hex_key[i * 2] = hex_byte[0];
      hex_key[i * 2 + 1] = hex_byte[1];
    }
    hex_key[64] = '\0';
    safe_snprintf(output, output_size, "ssh-ed25519 %s %s", hex_key,
                  key->comment);
  } else if (key->type == KEY_TYPE_X25519) {
    // Format as hex X25519 key
    char hex_key[HEX_STRING_SIZE_32];
    for (size_t i = 0; i < 32; i++) {
      char hex_byte[3];
      safe_snprintf(hex_byte, sizeof(hex_byte), "%02x", key->key[i]);
      hex_key[i * 2] = hex_byte[0];
      hex_key[i * 2 + 1] = hex_byte[1];
    }
    hex_key[64] = '\0';
    safe_snprintf(output, output_size, "x25519 %s", hex_key);
  } else {
    safe_snprintf(output, output_size, "unknown key type: %d", key->type);
  }
}

// =============================================================================
// Hex Encoding/Decoding Utilities
// =============================================================================

asciichat_error_t hex_decode(const char *hex, uint8_t *output,
                             size_t output_len) {
  if (!hex || !output) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  size_t hex_len = strlen(hex);
  size_t expected_hex_len = output_len * 2;

  if (hex_len != expected_hex_len) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Hex string length (%zu) doesn't match expected output "
                     "length (%zu * 2 = %zu)",
                     hex_len, output_len, expected_hex_len);
  }

  // Decode hex string to binary
  for (size_t i = 0; i < output_len; i++) {
    char hex_byte[3] = {hex[i * 2], hex[i * 2 + 1], '\0'};
    char *endptr;
    unsigned long byte = strtoul(hex_byte, &endptr, 16);

    // Validate hex character
    if (*endptr != '\0' || byte > 255) {
      return SET_ERRNO(ERROR_INVALID_PARAM,
                       "Invalid hex character at position %zu: '%c%c'", i * 2,
                       hex[i * 2], hex[i * 2 + 1]);
    }

    output[i] = (uint8_t)byte;
  }

  return ASCIICHAT_OK;
}

/** @} */
