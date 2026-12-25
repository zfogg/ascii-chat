/**
 * @file
 * @ingroup keys
 * @brief Ed25519 authentication signatures.
 */

#include <ascii-chat/crypto/ed25519.h>
#include <sodium.h>

#ifndef EMSCRIPTEN_BUILD
#include "gpg/signing_internal.h"

#include <ascii-chat/crypto/ssh/ssh_agent.h>
#include <ascii-chat/log/log.h>
#include <string.h>
#endif

asciichat_error_t
ed25519_sign_message(const private_key_t *key, const uint8_t *message,
                     size_t message_len,
                     uint8_t signature[ED25519_SIGNATURE_SIZE]) {
  if (!key || !message || !signature) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters: key=%p, message=%p, signature=%p",
                     key, message, signature);
  }

  if (key->use_gpg_agent && key->use_ssh_agent) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Ed25519 signing key cannot use both gpg-agent and ssh-agent");
  }

  if (key->type != KEY_TYPE_ED25519) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Key is not an Ed25519 key");
  }

#ifndef EMSCRIPTEN_BUILD
  if (key->use_gpg_agent) {
    return gpg_sign_auth_challenge(key, message, message_len, signature);
  }

  // If using SSH agent, delegate signing to SSH agent
  if (key->use_ssh_agent) {
    log_debug("Using SSH agent for Ed25519 signing");

    // Create a public_key_t from the stored public key
    public_key_t pub_key = {0};
    pub_key.type = KEY_TYPE_ED25519;
    memcpy(pub_key.key, key->public_key, ED25519_PUBLIC_KEY_SIZE);

    // Sign using SSH agent
    asciichat_error_t result =
        ssh_agent_sign(&pub_key, message, message_len, signature);
    if (result != ASCIICHAT_OK) {
      return result; // Error already set by ssh_agent_sign
    }

    log_debug("Successfully signed message with SSH agent (64 bytes)");
    return ASCIICHAT_OK;
  }
#else
  if (key->use_gpg_agent || key->use_ssh_agent) {
    return SET_ERRNO(
        ERROR_NOT_SUPPORTED,
        "External SSH and GPG agents are not available in the browser");
  }
#endif

  // Sign the message with Ed25519 (in-memory key)
  if (crypto_sign_detached(signature, NULL, message, message_len,
                           key->key.ed25519) != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "Failed to sign message with Ed25519");
  }

  return ASCIICHAT_OK;
}

asciichat_error_t
ed25519_verify_signature(const uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                         const uint8_t *message, size_t message_len,
                         const uint8_t signature[ED25519_SIGNATURE_SIZE],
                         const char *gpg_key_id) {
  if (!public_key || !message || !message_len || !signature) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Invalid parameters: public_key=%p, message=%p, signature=%p",
        public_key, message, signature);
  }

  // Try standard Ed25519 verification first
  if (crypto_sign_verify_detached(signature, message, message_len,
                                  public_key) == 0) {
    return ASCIICHAT_OK;
  }

  /* Assuan PKSIGN signs a SHA-512 digest. Verify the bytes received from the
   * peer using the public key already selected by the handshake. */
  if (gpg_key_id && *gpg_key_id) {
    uint8_t digest[crypto_hash_sha512_BYTES];
    crypto_hash_sha512(digest, message, message_len);
    if (crypto_sign_verify_detached(signature, digest, sizeof(digest),
                                    public_key) == 0)
      return ASCIICHAT_OK;
  }

  return SET_ERRNO(ERROR_INVALID_SIGNATURE,
                   "Ed25519 challenge signature did not match the peer key");
}
