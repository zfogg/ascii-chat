#pragma once

/**
 * @file
 * @ingroup crypto
 * @ingroup keys
 * @brief GPG public key export interface.
 *
 * Retrieves raw Ed25519 public keys and agent keygrips from local OpenPGP
 * certificates for authentication and signing. RNP reads the GnuPG public
 * store in place and can select a signing subkey from a certificate.
 *
 * @par Calling gpg_get_public_key()
 * Pass an 8- or 16-digit hexadecimal key ID or a full version 4
 * fingerprint for the local certificate. Use the fingerprint for identity
 * pinning, where short IDs may be ambiguous. Supply 32 bytes for the raw
 * Ed25519 public key and, if requesting an agent keygrip, at least 41 bytes for
 * its hexadecimal characters and NUL terminator.
 *
 * @code
 * uint8_t public_key[ED25519_PUBLIC_KEY_SIZE];
 * char keygrip[MAX_GPG_KEYGRIP_LEN];
 * asciichat_error_t result = gpg_get_public_key(
 *     "55D56ACA2AD602CE9F8E7BBD4C8EB0BC2A0E8DC4", public_key, keygrip);
 * @endcode
 *
 * On success the same signing key supplies both outputs. Pass its keygrip
 * to gpg_agent_sign() when using an agent, or its raw public bytes to
 * gpg_verify_signature() when verifying a raw signature.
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

/** @name GPG Key Export
 * @{
 */

/**
 * @brief Resolve a local OpenPGP signing key and optionally get its agent
 * keygrip.
 * @ingroup keys
 *
 * Reads the local GPG, KBX, or keyboxd public store without modifying it.
 * RNP checks that the selected key is valid and has signing usage. A lookup
 * by primary key prefers that key if usable, then tries its subkeys in
 * certificate order. A lookup by subkey ID selects that exact subkey.
 *
 * @param[in] key_id Short ID (8 hex digits), long ID (16), or a full
 * fingerprint (40 hex digits for a supported version 4 key). The lookup
 * accepts an optional `0x` or `0X` prefix for any identifier. The ID must be
 * non-NULL and hexadecimal. For example, `2A0E8DC4`,
 * `0x4C8EB0BC2A0E8DC4`, and `55D56ACA2AD602CE9F8E7BBD4C8EB0BC2A0E8DC4`
 * are three ways to refer to the same key.
 * @param[out] public_key_out Non-NULL buffer of at least
 * ED25519_PUBLIC_KEY_SIZE bytes (32). Receives the raw Ed25519 public point,
 * with the OpenPGP MPI point prefix removed.
 * @param[out] keygrip_out Optional buffer of at least 41 bytes. Receives the
 * selected key's 40 hexadecimal characters and a terminating NUL. Use
 * MAX_GPG_KEYGRIP_LEN for standard keygrip storage, or pass NULL if the caller
 * only needs the public key.
 *
 * @retval ASCIICHAT_OK The requested outputs were written.
 * @retval ERROR_INVALID_PARAM A required argument is NULL or the identifier
 * is malformed.
 * @retval ERROR_CRYPTO_KEY The ID is absent or ambiguous, the matching
 * certificate has no usable Ed25519 signing key, or the version 4 EdDSA
 * public key packet or grip cannot be read.
 * @return Other store or packet errors may propagate. Output buffers are
 * meaningful on success.
 *
 * @note The keygrip is derived from the public key and identifies it in
 * gpg-agent. Use this value for gpg_agent_sign(); use the OpenPGP ID or
 * fingerprint for other key lookups. An agent connection is unnecessary
 * for extracting either output.
 * @warning Prefer the full fingerprint when selecting an identity for pinning
 * or authentication. Multiple keys can share a short or long ID.
 * @see gpg_agent_sign(), parse_gpg_key(), extract_ed25519_from_gpg()
 */
asciichat_error_t gpg_get_public_key(const char *key_id,
                                     uint8_t *public_key_out,
                                     char *keygrip_out);

/**
 * @brief Find an Ed25519 signing key in armored OpenPGP data whose private key
 * is available in gpg-agent, or report if a matching key exists in the local
 * GnuPG database (GNUPGHOME / ~/.gnupg) and needs gpg-agent / pinentry unlock.
 *
 * @param armored_key ASCII-armored OpenPGP public key data
 * @param armored_len Length of armored_key in bytes
 * @param[out] public_key_out 32-byte buffer for the raw Ed25519 public key
 * @param[out] keygrip_out At least 41-byte buffer for the 40-char hex keygrip
 * @param[out] found_in_local_db Optional: set to true if a matching secret key
 *             was found in GnuPG's local database but is not yet available in
 *             gpg-agent (in which case keygrip_out receives its keygrip)
 * @return ASCIICHAT_OK on gpg-agent match, ERROR_NOT_FOUND if none matched
 */
asciichat_error_t gpg_find_agent_key_in_armored(const char *armored_key,
                                                size_t armored_len,
                                                uint8_t *public_key_out,
                                                char *keygrip_out,
                                                bool *found_in_local_db);

/** @} */
/** @} */ /* crypto */

#ifdef __cplusplus
}
#endif
