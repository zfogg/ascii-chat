#pragma once

/** @file
 *  @ingroup keys
 *  @brief OpenPGP Ed25519 key parsing, conversion, and metadata.
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/key_types.h>
#include <ascii-chat/crypto/sizes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Resolve an Ed25519 signing key from the local OpenPGP store. */
asciichat_error_t parse_gpg_key(const char *gpg_key_id, public_key_t *key_out);

/** Read an armored or binary OpenPGP public certificate. */
asciichat_error_t parse_gpg_key_binary(const uint8_t *gpg_key_binary,
                                       size_t key_size, public_key_t *key_out);

/** Copy the local signing key's raw Ed25519 public bytes. */
asciichat_error_t
extract_ed25519_from_gpg(const char *gpg_key_id,
                         uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]);

/** Convert a local OpenPGP Ed25519 public key to X25519 with libsodium. */
asciichat_error_t gpg_to_x25519_public(const char *gpg_key_text,
                                       uint8_t x25519_pk[X25519_KEY_SIZE]);

/** Read a version 4 fingerprint from an armored certificate or local key ID. */
asciichat_error_t
get_gpg_fingerprint(const char *gpg_key_text,
                    uint8_t fingerprint_out[GPG_FINGERPRINT_SIZE]);

/** Read a long key ID from an armored certificate or local key ID. */
asciichat_error_t get_gpg_key_id(const char *gpg_key_text,
                                 uint8_t key_id_out[GPG_KEY_ID_SIZE]);

/** Report the expiry of an armored certificate or local key.
 *  If the key cannot be resolved, is_expired is false.
 */
asciichat_error_t check_gpg_key_expiry(const char *gpg_key_text,
                                       bool *is_expired);

/** Format the certificate's ID for display. The buffer holds at least 64 bytes.
 */
asciichat_error_t format_gpg_key_display(const char *gpg_key_text, char *output,
                                         size_t output_size);

/** Copy the primary user ID, including the NUL terminator. */
asciichat_error_t extract_gpg_key_comment(const char *gpg_key_text,
                                          char *comment_out,
                                          size_t comment_size);

#ifdef __cplusplus
}
#endif
