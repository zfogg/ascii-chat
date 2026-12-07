#pragma once

/** @file
 *  @ingroup crypto
 *  @brief OpenPGP packet and Ed25519 signature verification.
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/sizes.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @addtogroup crypto
 * @{
 */

/** @name OpenPGP and raw Ed25519 verification
 * @{
 */

/**
 * @brief Verify a raw Ed25519 challenge signature using the selected local key.
 *
 * Resolves a usable signing key and verifies the signature over the SHA-512
 * digest of the supplied challenge. This is the verification counterpart to
 * gpg_sign_detached_ed25519().
 *
 * @param[in] key_id Short ID, long ID, or fingerprint as accepted by
 * gpg_get_public_key().
 * @param[in] message Original challenge bytes, which this function hashes.
 * @param[in] message_len Challenge length in bytes, greater than zero.
 * @param[in] signature Raw signature of ED25519_SIGNATURE_SIZE bytes.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_SIGNATURE for a mismatch,
 * ERROR_INVALID_PARAM for missing or empty inputs, or a key lookup error.
 */
asciichat_error_t
gpg_verify_detached_ed25519(const char *key_id, const uint8_t *message,
                            size_t message_len,
                            const uint8_t signature[ED25519_SIGNATURE_SIZE]);

/**
 * @brief Verify raw Ed25519 over the exact bytes supplied using libsodium.
 *
 * Pass the SHA-512 digest as the message to verify an ascii-chat challenge
 * signature with a raw public key.
 *
 * @param[in] public_key Raw Ed25519 public key of ED25519_PUBLIC_KEY_SIZE
 * bytes.
 * @param[in] message Exact signed bytes.
 * @param[in] message_len Length in bytes, greater than zero.
 * @param[in] signature Raw signature of ED25519_SIGNATURE_SIZE bytes.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_SIGNATURE for a mismatch,
 * or ERROR_INVALID_PARAM for missing or empty inputs.
 */
asciichat_error_t gpg_verify_signature(const uint8_t *public_key,
                                       const uint8_t *message,
                                       size_t message_len,
                                       const uint8_t *signature);

/**
 * @brief Verify a binary detached OpenPGP packet with RNP.
 *
 * Requires exactly one valid signature from a usable Ed25519 key in the
 * local OpenPGP store. When an expected key is supplied, matches the actual
 * signer fingerprint against the selected signing key's fingerprint.
 *
 * @param[in] signature Detached OpenPGP signature packet bytes.
 * @param[in] signature_len Packet length, up to GPG_SIGNATURE_PACKET_CAPACITY.
 * @param[in] message Original signed message bytes.
 * @param[in] message_len Message length in bytes, greater than zero.
 * @param[in] expected_key_id Optional short ID, long ID, or fingerprint.
 * NULL or empty allows any usable local Ed25519 signer. Specify an ID to
 * authenticate an identified peer.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_SIGNATURE for invalid
 * signatures or an unexpected signer, ERROR_INVALID_PARAM for missing or
 * out-of-range inputs, or a key/store error.
 * @see gpg_sign_with_key()
 */
asciichat_error_t gpg_verify_signature_with_binary(const uint8_t *signature,
                                                   size_t signature_len,
                                                   const uint8_t *message,
                                                   size_t message_len,
                                                   const char *expected_key_id);

/** @} */
/** @} */

#ifdef __cplusplus
}
#endif
