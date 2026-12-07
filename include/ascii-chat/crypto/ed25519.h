#pragma once

/**
 * @file
 * @ingroup keys
 * @brief Ed25519 signing and verification for ascii-chat authentication.
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/key_types.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Sign a message with an Ed25519 identity.
 * @param key In-memory, SSH-agent, or GnuPG-managed Ed25519 identity.
 * @param message Message bytes.
 * @param message_len Number of message bytes.
 * @param signature Output buffer for the 64-byte Ed25519 signature (R || S).
 * @return ASCIICHAT_OK on success, or an error code on failure.
 *
 * With both agent flags clear, libsodium signs using the in-memory Ed25519
 * key. Native builds can delegate signing to one configured SSH or GnuPG
 * agent. Setting both agent flags returns ERROR_INVALID_PARAM. A GnuPG keyring
 * identity can also use its local software key when the agent is unavailable.
 * Both GnuPG keyring paths sign the SHA-512 digest of the message for Assuan
 * compatibility. Browser builds support in-memory identities.
 */
asciichat_error_t
ed25519_sign_message(const private_key_t *key, const uint8_t *message,
                     size_t message_len,
                     uint8_t signature[ED25519_SIGNATURE_SIZE]);

/**
 * @brief Verify an Ed25519 signature against the selected public key.
 * @param public_key Raw 32-byte Ed25519 public key.
 * @param message Message bytes.
 * @param message_len Number of message bytes.
 * @param signature Raw 64-byte Ed25519 signature (R || S).
 * @param gpg_key_id Optional OpenPGP identity marker. A nonempty value enables
 * verification of a SHA-512-digest signature with the supplied public key.
 * @return ASCIICHAT_OK for a valid signature, or an error code on failure.
 *
 * Verification tries the message first. For an OpenPGP identity it also tries
 * the SHA-512 digest used by GnuPG keyring signing. Both checks use libsodium.
 */
asciichat_error_t
ed25519_verify_signature(const uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                         const uint8_t *message, size_t message_len,
                         const uint8_t signature[ED25519_SIGNATURE_SIZE],
                         const char *gpg_key_id);

#ifdef __cplusplus
}
#endif
