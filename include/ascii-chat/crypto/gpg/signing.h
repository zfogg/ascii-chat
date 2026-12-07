#pragma once

/**
 * @file
 * @ingroup crypto
 * @brief GPG message signing interface.
 *
 * Use gpg_sign_with_key() to produce a variable-length detached OpenPGP
 * signature packet for interoperability. Use gpg_sign_detached_ed25519() to
 * produce the fixed-size Ed25519 signature used by ascii-chat authentication.
 * Both operations select a usable Ed25519 signing key from the local GnuPG
 * store. The raw challenge path also supports keys held by gpg-agent.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date October 2025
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

/** @name GPG Signing Operations
 * @{
 */

/**
 * @brief Produce a detached binary OpenPGP signature with a software key.
 *
 * RNP signs the original message using the local Ed25519 signing key and
 * SHA-512. For protected software keys, set `ASCII_CHAT_KEY_PASSWORD` or
 * supply the password at an interactive prompt. The result is a complete
 * binary detached signature packet. Keep its length with the packet for
 * verification.
 *
 * @param[in] key_id Short ID, long ID, or fingerprint as accepted by
 * gpg_get_public_key().
 * @param[in] message Message bytes.
 * @param[in] message_len Message length in bytes, greater than zero.
 * @param[out] signature_out Buffer of at least GPG_SIGNATURE_PACKET_CAPACITY
 * bytes.
 * @param[out] signature_len_out Actual packet length in bytes on success.
 * @retval ASCIICHAT_OK A detached packet was written.
 * @retval ERROR_INVALID_PARAM A required argument is NULL, the key ID is
 * malformed, or the message is empty.
 * @retval ERROR_INVALID_PASSWORD The supplied password could not unlock
 * the key.
 * @retval ERROR_CRYPTO_KEY No usable Ed25519 software signing key was found.
 * @retval ERROR_CRYPTO RNP could not create the detached signature.
 * @retval ERROR_BUFFER The resulting signature does not fit the packet buffer.
 *
 * @warning This API has a fixed output capacity. Supply at least
 * GPG_SIGNATURE_PACKET_CAPACITY bytes (512) and use `signature_len_out` to
 * determine how many bytes to read.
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
 * the 64 raw Ed25519 signature bytes, 32 bytes each for R and S.
 * Protected software keys use `ASCII_CHAT_KEY_PASSWORD` or the interactive
 * prompt. An agent manages prompts for its own keys.
 *
 * @param[in] key_id Short ID, long ID, or fingerprint as accepted by
 * gpg_get_public_key().
 * @param[in] message Original challenge bytes, which this function hashes.
 * @param[in] message_len Challenge length in bytes, greater than zero.
 * @param[out] signature_out Buffer of ED25519_SIGNATURE_SIZE bytes.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for missing or empty
 * inputs, or a key, password, or signing error.
 *
 * @note An agent that accepts the connection but fails the signing request
 * produces ERROR_CRYPTO. Software-key fallback applies when connection
 * fails.
 * @warning Supply the original challenge bytes. The function hashes them
 * internally.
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
