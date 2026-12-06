#pragma once

/** @file
 *  @ingroup keys
 *  @brief OpenPGP detached signing and raw Ed25519 challenge signing.
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/sizes.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Sign a message as a detached OpenPGP packet using a local software key.
 *  signature_out holds GPG_SIGNATURE_PACKET_CAPACITY bytes.
 */
asciichat_error_t gpg_sign_with_key(const char *key_id, const uint8_t *message,
                                    size_t message_len, uint8_t *signature_out,
                                    size_t *signature_len_out);

/** Sign a SHA-512 challenge digest with a local Ed25519 OpenPGP key.
 *  A running GnuPG agent can sign with hardware-backed keys. When the agent
 *  is unavailable, native software-key signing uses RNP and libsodium.
 */
asciichat_error_t
gpg_sign_detached_ed25519(const char *key_id, const uint8_t *message,
                          size_t message_len,
                          uint8_t signature_out[ED25519_SIGNATURE_SIZE]);

#ifdef __cplusplus
}
#endif
