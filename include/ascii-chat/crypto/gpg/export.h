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

/** Resolve a local signing key by short ID, long ID, or fingerprint.
 *  public_key_out holds ED25519_PUBLIC_KEY_SIZE bytes. If supplied,
 *  keygrip_out holds MAX_GPG_KEYGRIP_LEN bytes including the NUL terminator.
 */
asciichat_error_t gpg_get_public_key(const char *key_id,
                                     uint8_t *public_key_out,
                                     char *keygrip_out);

#ifdef __cplusplus
}
#endif
