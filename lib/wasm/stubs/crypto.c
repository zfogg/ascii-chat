/**
 * @file
 * @ingroup wasm_platform
 * @brief Stub implementations for crypto-related functions in WASM build
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/common.h>
#include <ascii-chat/crypto/crypto.h>
#include <ascii-chat/crypto/key_identity/display.h>
#include <ascii-chat/crypto/keys.h>
#include <ascii-chat/crypto/known_hosts.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/network/packet/packet.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// Public-key list parsing and TOFU prompts are unavailable in browser builds;
// browser-configured key material uses the shared SSH parser and raw-key
// pinning.
asciichat_error_t parse_public_key(const char *input, public_key_t *key_out) {
  (void)input;
  (void)key_out;
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Public key reference parsing not supported in WASM");
}

asciichat_error_t parse_public_keys(const char *input, public_key_t *keys_out,
                                    size_t *num_keys, size_t max_keys) {
  // Key file parsing not supported in WASM
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Public key file parsing not supported in WASM");
}

// Known hosts stubs (no filesystem in WASM)
asciichat_error_t
check_known_host(const char *server_ip, uint16_t port,
                 const uint8_t server_key[ED25519_PUBLIC_KEY_SIZE]) {
  // Known hosts checking not supported in WASM
  return ASCIICHAT_OK;
}

asciichat_error_t check_known_host_no_identity(const char *server_ip,
                                               uint16_t port) {
  // Known hosts checking not supported in WASM
  return ASCIICHAT_OK;
}

bool display_mitm_warning(const char *server_ip, uint16_t port,
                          const uint8_t expected_key[ED25519_PUBLIC_KEY_SIZE],
                          const uint8_t received_key[ED25519_PUBLIC_KEY_SIZE]) {
  // MITM warnings not displayed in WASM (browser console log instead)
  return false;
}

bool prompt_unknown_host(const char *server_ip, uint16_t port,
                         const uint8_t server_key[ED25519_PUBLIC_KEY_SIZE]) {
  // No interactive prompts in WASM - auto-accept
  return true;
}

bool prompt_unknown_host_no_identity(const char *server_ip, uint16_t port) {
  // No interactive prompts in WASM - auto-accept
  return true;
}

asciichat_error_t
add_known_host(const char *server_ip, uint16_t port,
               const uint8_t server_key[ED25519_PUBLIC_KEY_SIZE]) {
  // Known hosts file updates not supported in WASM
  return ASCIICHAT_OK;
}

const char *get_known_hosts_path(void) {
  // No filesystem in WASM
  return NULL;
}

// Password prompt stub
asciichat_error_t prompt_password(const char *prompt_text, char *password_out,
                                  size_t password_max_len) {
  // Password prompts not supported in WASM
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Password prompts not supported in WASM");
}

// Preserve the browser's existing raw-key pinning path; there is no native
// known_hosts file or terminal identity card in the browser.
asciichat_error_t
check_known_host_with_key(const char *server_ip, uint16_t port,
                          const uint8_t server_key[ED25519_PUBLIC_KEY_SIZE],
                          uint8_t stored_key[ED25519_PUBLIC_KEY_SIZE],
                          bool *has_stored_key) {
  if (has_stored_key)
    *has_stored_key = false;
  if (stored_key)
    memset(stored_key, 0, sizeof(stored_key));
  return check_known_host(server_ip, port, server_key);
}

void key_identity_announce(const char *label, const public_key_t *key) {
  (void)label;
  (void)key;
}

void known_hosts_destroy(void) {}

/** @} */
