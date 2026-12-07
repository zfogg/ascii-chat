#pragma once

/** @file
 *  @ingroup crypto
 *  @brief OpenPGP detached signing and raw Ed25519 challenge signing.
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

/** @name OpenPGP signing
 * @{
 */

/**
 * @brief Produce a detached binary OpenPGP signature with a software key.
 *
 * RNP signs the original message using the local Ed25519 signing key and
 * SHA-512. For protected software keys, set `ASCII_CHAT_KEY_PASSWORD` or
 * supply the password at an interactive prompt.
 *
 * @param[in] key_id Short ID, long ID, or fingerprint as accepted by
 * gpg_get_public_key().
 * @param[in] message Message bytes.
 * @param[in] message_len Message length in bytes, greater than zero.
 * @param[out] signature_out Buffer of at least GPG_SIGNATURE_PACKET_CAPACITY
 * bytes.
 * @param[out] signature_len_out Actual packet length in bytes on success.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for missing or empty
 * inputs, ERROR_INVALID_PASSWORD for a rejected password, or a signing/key
 * error.
 * @see gpg_verify_signature_with_binary()
 */
asciichat_error_t gpg_sign_with_key(const char *key_id, const uint8_t *message,
                                    size_t message_len, uint8_t *signature_out,
                                    size_t *signature_len_out);

/**
 * @brief Produce a raw Ed25519 signature over the SHA-512 digest of a
 * challenge.
 *
 * A reachable gpg-agent signs with the selected key and supports
 * hardware-backed keys. If no agent connection is available, RNP unlocks
 * the local software key and libsodium signs the digest. The output contains
 * the 64 raw Ed25519 signature bytes.
 *
 * @param[in] key_id Short ID, long ID, or fingerprint as accepted by
 * gpg_get_public_key().
 * @param[in] message Original challenge bytes, which this function hashes.
 * @param[in] message_len Challenge length in bytes, greater than zero.
 * @param[out] signature_out Buffer of ED25519_SIGNATURE_SIZE bytes.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for missing or empty
 * inputs, or a key, password, or signing error.
 * @see gpg_verify_detached_ed25519()
 */
asciichat_error_t
gpg_sign_detached_ed25519(const char *key_id, const uint8_t *message,
                          size_t message_len,
                          uint8_t signature_out[ED25519_SIGNATURE_SIZE]);

/** @} */
/** @} */

#ifdef __cplusplus
}
#endif
