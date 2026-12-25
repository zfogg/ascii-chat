/**
 * @file
 * @ingroup crypto
 * @brief OpenPGP packet signing and raw Ed25519 challenge signing.
 */

#include "rnp.h"
#include "signing_internal.h"

#include <ascii-chat/crypto/gpg/agent.h>
#include <ascii-chat/crypto/gpg/export.h>
#include <ascii-chat/crypto/gpg/signing.h>
#include <recast/defer.h>
#include <rnp/rnp_err.h>
#include <sodium.h>
#include <string.h>

asciichat_error_t gpg_sign_with_key(const char *key_id, const uint8_t *message,
                                    size_t message_len, uint8_t *signature_out,
                                    size_t *signature_len_out) {
  if (!key_id || !*key_id || !message || !message_len || !signature_out ||
      !signature_len_out)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP key, message, or signature output");

  rnp_ffi_t ffi = NULL;
  rnp_key_handle_t key = NULL;
  rnp_input_t input = NULL;
  rnp_output_t output = NULL;
  rnp_op_sign_t operation = NULL;
  defer(openpgp_ffi_destroy(ffi));
  defer(rnp_key_handle_destroy(key));
  defer(rnp_input_destroy(input));
  defer(rnp_output_destroy(output));
  defer(rnp_op_sign_destroy(operation));

  asciichat_error_t result = openpgp_local_key(key_id, true, &ffi, &key);
  if (result != ASCIICHAT_OK)
    return result;
  rnp_result_t rc = rnp_input_from_memory(&input, message, message_len, false);
  if (!rc)
    rc = rnp_output_to_memory(&output, GPG_SIGNATURE_PACKET_CAPACITY);
  if (!rc)
    rc = rnp_op_sign_detached_create(&operation, ffi, input, output);
  if (!rc)
    rc = rnp_op_sign_add_signature(operation, key, NULL);
  if (!rc)
    rc = rnp_op_sign_set_hash(operation, "SHA512");
  if (!rc)
    rc = rnp_op_sign_execute(operation);
  uint8_t *packet = NULL;
  size_t length = 0;
  if (!rc)
    rc = rnp_output_memory_get_buf(output, &packet, &length, false);
  if (rc)
    return SET_ERRNO(rc == RNP_ERROR_BAD_PASSWORD ? ERROR_INVALID_PASSWORD
                                                  : ERROR_CRYPTO,
                     "Cannot produce detached OpenPGP signature: %s",
                     rnp_result_to_string(rc));
  if (!length || length > GPG_SIGNATURE_PACKET_CAPACITY)
    return SET_ERRNO(ERROR_BUFFER,
                     "Detached OpenPGP signature exceeds the output buffer");
  memcpy(signature_out, packet, length);
  *signature_len_out = length;
  return ASCIICHAT_OK;
}

static asciichat_error_t
sign_raw_challenge(const char *key_id, const char *grip, const uint8_t *message,
                   size_t message_len, uint8_t *signature_out) {
  asciichat_errno_scope_t agent_attempt = errno_scope_begin();
  gpg_agent_t *connection = gpg_agent_connect_or_launch();
  errno_scope_end(agent_attempt, ASCIICHAT_ERRNO_DISMISSED);
  if (connection != NULL) {
    defer(gpg_agent_disconnect(connection));
    size_t length = 0;
    if (gpg_agent_sign(connection, grip, message, message_len, signature_out,
                       &length) ||
        length != ED25519_SIGNATURE_SIZE)
      return SET_ERRNO(ERROR_CRYPTO,
                       "GnuPG agent did not return an Ed25519 signature");
    return ASCIICHAT_OK;
  }

  if (!key_id || !*key_id)
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Missing OpenPGP key ID for software signing");

  rnp_ffi_t ffi = NULL;
  rnp_key_handle_t key = NULL;
  defer(openpgp_ffi_destroy(ffi));
  defer(rnp_key_handle_destroy(key));
  asciichat_error_t rc = openpgp_local_key(key_id, true, &ffi, &key);
  if (rc != ASCIICHAT_OK)
    return rc;

  uint8_t seed[ED25519_SEED_SIZE] = {0};
  uint8_t secret[ED25519_PRIVATE_KEY_SIZE] = {0};
  uint8_t public_key[ED25519_PUBLIC_KEY_SIZE];
  uint8_t derived_public[ED25519_PUBLIC_KEY_SIZE];
  uint8_t digest[crypto_hash_sha512_BYTES];
  defer(sodium_memzero(seed, sizeof(seed)));
  defer(sodium_memzero(secret, sizeof(secret)));
  rc = openpgp_secret_bytes(ffi, key, public_key, seed);
  if (rc != ASCIICHAT_OK)
    return rc;
  if (crypto_sign_seed_keypair(derived_public, secret, seed) ||
      crypto_hash_sha512(digest, message, message_len) ||
      crypto_sign_detached(signature_out, NULL, digest, sizeof(digest), secret))
    return SET_ERRNO(ERROR_CRYPTO,
                     "Cannot sign the Ed25519 challenge with the OpenPGP key");
  return ASCIICHAT_OK;
}

asciichat_error_t
gpg_sign_auth_challenge(const private_key_t *key, const uint8_t *message,
                        size_t message_len,
                        uint8_t signature[ED25519_SIGNATURE_SIZE]) {
  if (!key || !message || !message_len || !signature)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP key, message, or raw signature output");

  const char prefix[] = "GPG key ";
  const char *key_id = NULL;
  if (!strncmp(key->key_comment, prefix, sizeof(prefix) - 1))
    key_id = key->key_comment + sizeof(prefix) - 1;
  return sign_raw_challenge(key_id, key->gpg_keygrip, message, message_len,
                            signature);
}

asciichat_error_t gpg_sign_detached_ed25519(const char *key_id,
                                            const uint8_t *message,
                                            size_t message_len,
                                            uint8_t *signature_out) {
  if (!key_id || !*key_id || !message || !message_len || !signature_out)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP key, message, or raw signature output");

  uint8_t public_key[ED25519_PUBLIC_KEY_SIZE];
  char grip[MAX_GPG_KEYGRIP_LEN];
  asciichat_error_t rc = gpg_get_public_key(key_id, public_key, grip);
  if (rc != ASCIICHAT_OK)
    return rc;
  return sign_raw_challenge(key_id, grip, message, message_len, signature_out);
}
