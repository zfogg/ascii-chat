#pragma once

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/key_types.h>

/** Sign a raw Ed25519 challenge with a native GnuPG keyring identity. */
asciichat_error_t
gpg_sign_auth_challenge(const private_key_t *key, const uint8_t *message,
                        size_t message_len,
                        uint8_t signature[ED25519_SIGNATURE_SIZE]);
