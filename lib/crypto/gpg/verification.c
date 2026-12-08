/**
 * @file
 * @ingroup crypto
 * @brief Verify OpenPGP packets with RNP and raw signatures with libsodium.
 */

#include "rnp_backend.h"

#include <ascii-chat/crypto/gpg/export.h>
#include <ascii-chat/crypto/gpg/signing.h>
#include <ascii-chat/crypto/gpg/verification.h>
#include <recast/defer.h>
#include <sodium.h>
#include <string.h>

asciichat_error_t gpg_verify_signature(const uint8_t *public_key,
                                       const uint8_t *message,
                                       size_t message_len,
                                       const uint8_t *signature) {
  if (!public_key || !message || !message_len || !signature)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing raw Ed25519 key, message, or signature");

  if (crypto_sign_verify_detached(signature, message, message_len, public_key))
    return SET_ERRNO(ERROR_INVALID_SIGNATURE, "Invalid raw Ed25519 signature");
  return ASCIICHAT_OK;
}

asciichat_error_t gpg_verify_detached_ed25519(const char *key_id,
                                              const uint8_t *message,
                                              size_t message_len,
                                              const uint8_t *signature) {
  if (!key_id || !*key_id || !message || !message_len || !signature)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP key ID, message, or raw signature");

  uint8_t public_key[ED25519_PUBLIC_KEY_SIZE];
  asciichat_error_t result = gpg_get_public_key(key_id, public_key, NULL);
  if (result != ASCIICHAT_OK)
    return result;

  uint8_t digest[crypto_hash_sha512_BYTES];
  crypto_hash_sha512(digest, message, message_len);
  if (crypto_sign_verify_detached(signature, digest, sizeof(digest),
                                  public_key))
    return SET_ERRNO(ERROR_INVALID_SIGNATURE,
                     "Invalid GnuPG agent Ed25519 signature");
  return ASCIICHAT_OK;
}

asciichat_error_t
gpg_verify_signature_with_binary(const uint8_t *signature, size_t signature_len,
                                 const uint8_t *message, size_t message_len,
                                 const char *expected_key_id) {
  if (!signature || !signature_len ||
      signature_len > GPG_SIGNATURE_PACKET_CAPACITY || !message || !message_len)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid detached OpenPGP signature or message");

  rnp_ffi_t ffi = NULL;
  rnp_key_handle_t expected = NULL;
  rnp_input_t data = NULL;
  rnp_input_t packet = NULL;
  rnp_op_verify_t operation = NULL;
  defer(rnp_ffi_destroy(ffi));
  defer(rnp_key_handle_destroy(expected));
  defer(rnp_input_destroy(data));
  defer(rnp_input_destroy(packet));
  defer(rnp_op_verify_destroy(operation));
  asciichat_error_t result = openpgp_local_store(false, &ffi);
  if (result != ASCIICHAT_OK)
    return result;
  if (expected_key_id && *expected_key_id) {
    result = openpgp_find_key(ffi, expected_key_id, false, &expected);
    if (result != ASCIICHAT_OK)
      return result;
  }

  rnp_result_t rc = rnp_input_from_memory(&data, message, message_len, false);
  if (!rc)
    rc = rnp_input_from_memory(&packet, signature, signature_len, false);
  if (!rc)
    rc = rnp_op_verify_detached_create(&operation, ffi, data, packet);
  if (!rc)
    rc = rnp_op_verify_execute(operation);
  if (rc)
    return SET_ERRNO(ERROR_INVALID_SIGNATURE, "OpenPGP verification failed: %s",
                     rnp_result_to_string(rc));

  size_t count = 0;
  rnp_op_verify_signature_t verified = NULL;
  rnp_key_handle_t signer = NULL;
  defer(rnp_key_handle_destroy(signer));
  if (rnp_op_verify_get_signature_count(operation, &count) || count != 1 ||
      rnp_op_verify_get_signature_at(operation, 0, &verified) ||
      rnp_op_verify_signature_get_status(verified) ||
      rnp_op_verify_signature_get_key(verified, &signer) ||
      !openpgp_signing_key(signer))
    return SET_ERRNO(ERROR_INVALID_SIGNATURE,
                     "Expected one valid Ed25519 OpenPGP signature");

  char *expected_fingerprint = NULL;
  char *actual_fingerprint = NULL;
  defer(rnp_buffer_destroy(expected_fingerprint));
  defer(rnp_buffer_destroy(actual_fingerprint));
  if (expected && (rnp_key_get_fprint(expected, &expected_fingerprint) ||
                   rnp_key_get_fprint(signer, &actual_fingerprint) ||
                   !expected_fingerprint || !actual_fingerprint ||
                   strcmp(expected_fingerprint, actual_fingerprint) != 0))
    return SET_ERRNO(ERROR_INVALID_SIGNATURE,
                     "OpenPGP signature belongs to a different signing key");
  return ASCIICHAT_OK;
}
