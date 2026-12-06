#pragma once

/** @file
 *  @ingroup keys
 *  @brief OpenPGP packet and Ed25519 signature verification.
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/sizes.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Verify the SHA-512 challenge digest using the selected local key. */
asciichat_error_t
gpg_verify_detached_ed25519(const char *key_id, const uint8_t *message,
                            size_t message_len,
                            const uint8_t signature[ED25519_SIGNATURE_SIZE]);

/** Verify a raw Ed25519 signature over the supplied message. */
asciichat_error_t gpg_verify_signature(const uint8_t *public_key,
                                       const uint8_t *message,
                                       size_t message_len,
                                       const uint8_t *signature);

/** Verify one detached OpenPGP signature and check the signer fingerprint.
 *  A NULL or empty expected_key_id accepts any usable local Ed25519 signer.
 *  Pass an expected key ID when authenticating an identified peer.
 */
asciichat_error_t gpg_verify_signature_with_binary(const uint8_t *signature,
                                                   size_t signature_len,
                                                   const uint8_t *message,
                                                   size_t message_len,
                                                   const char *expected_key_id);

#ifdef __cplusplus
}
#endif
