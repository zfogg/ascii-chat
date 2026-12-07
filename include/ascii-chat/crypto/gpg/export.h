#pragma once

/** @file
 *  @ingroup keys
 *  @brief Native OpenPGP public key lookup.
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/sizes.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Resolve a local OpenPGP signing key and optionally get its agent
 * keygrip.
 * @ingroup keys
 *
 * Reads the public store and selects a usable Ed25519 signing key. When an
 * identifier names a certificate, the selected key can be a signing subkey.
 * The keygrip identifies the selected key to gpg-agent.
 *
 * @param[in] key_id Short ID (8 hex digits), long ID (16), or v4 fingerprint
 * (40), optionally prefixed by `0x`.
 * @param[out] public_key_out Buffer for ED25519_PUBLIC_KEY_SIZE raw bytes.
 * @param[out] keygrip_out Optional buffer of MAX_GPG_KEYGRIP_LEN bytes for
 * the 40-character keygrip and terminating NUL.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for a missing ID or
 * public output, or a key/store error if lookup fails.
 * @see gpg_agent_sign()
 */
asciichat_error_t gpg_get_public_key(const char *key_id,
                                     uint8_t *public_key_out,
                                     char *keygrip_out);

#ifdef __cplusplus
}
#endif
