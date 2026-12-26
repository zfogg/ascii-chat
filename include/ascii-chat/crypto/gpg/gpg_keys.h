#pragma once

#include <ascii-chat/api.h>

/**
 * @file
 * @ingroup keys
 * @brief GPG key parsing and validation functions.
 *
 * Use a local key ID with parse_gpg_key() or import public certificates with
 * parse_gpg_key_binary(). Both return an Ed25519 public key. The explicit
 * gpg_to_x25519_public() operation converts it for Diffie–Hellman key exchange.
 * Metadata helpers read a certificate's fingerprint, long key ID, expiry,
 * and user ID. WebAssembly can read display metadata from a supplied
 * certificate.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date October 2025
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

/** @addtogroup keys
 * @{
 */

/** @name GPG Key Parsing
 * @{
 */

/**
 * @brief Resolve an Ed25519 signing key from the local OpenPGP store.
 *
 * Initializes the result as KEY_TYPE_GPG with the raw Ed25519 public bytes
 * and a display comment. Use gpg_to_x25519_public() for key exchange.
 *
 * @param[in] gpg_key_id Short ID (8 hex digits), long ID (16), or v4
 * fingerprint (40), with an optional `0x` prefix.
 * @param[out] key_out Parsed public key.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for NULL arguments,
 * or ERROR_CRYPTO_KEY for an invalid or unresolved ID.
 */
ASCIICHAT_API asciichat_error_t parse_gpg_key(const char *gpg_key_id,
                                              public_key_t *key_out);

/**
 * @brief Read an armored or binary OpenPGP public certificate.
 *
 * Native builds use an in-memory RNP store to select a usable Ed25519
 * signing key, which may be a signing subkey. The WebAssembly packet parser
 * reads Ed25519 version 4 primary keys. It provides the raw public key for
 * pinning without evaluating certificate signatures or trust.
 *
 * @param[in] gpg_key_binary Public certificate bytes. Armor starts with
 * `-----BEGIN PGP PUBLIC KEY BLOCK-----`.
 * @param[in] key_size Input length in bytes, greater than zero.
 * @param[out] key_out Parsed KEY_TYPE_GPG public key with raw Ed25519 bytes.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for missing or empty
 * input or a NULL output, or a parsing/key error.
 */
asciichat_error_t parse_gpg_key_binary(const uint8_t *gpg_key_binary,
                                       size_t key_size, public_key_t *key_out);

/**
 * @brief Copy the local signing key's raw Ed25519 public bytes.
 * @param[in] gpg_key_id Local key ID or fingerprint accepted by
 * gpg_get_public_key().
 * @param[out] ed25519_pk Buffer for ED25519_PUBLIC_KEY_SIZE bytes.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for NULL arguments,
 * or ERROR_CRYPTO_KEY if the key cannot be resolved.
 */
asciichat_error_t
extract_ed25519_from_gpg(const char *gpg_key_id,
                         uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Convert a local OpenPGP Ed25519 public key to X25519 for key exchange.
 *
 * Resolves the signing key and uses libsodium's
 * `crypto_sign_ed25519_pk_to_curve25519()` for the conversion.
 *
 * @param[in] gpg_key_text Local key ID or fingerprint.
 * @param[out] x25519_pk Buffer for X25519_KEY_SIZE bytes.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for NULL arguments,
 * or ERROR_CRYPTO_KEY if lookup or conversion fails.
 */
asciichat_error_t gpg_to_x25519_public(const char *gpg_key_text,
                                       uint8_t x25519_pk[X25519_KEY_SIZE]);

/** @} */

/** @name GPG Key Operations
 * @{
 */

/**
 * @brief Read an OpenPGP version 4 fingerprint.
 * @param[in] gpg_key_text One armored certificate or a local key identifier.
 * Armor selects the primary key. A local identifier can name a subkey.
 * On WebAssembly supply the armored certificate.
 * @param[out] fingerprint_out Buffer for GPG_FINGERPRINT_SIZE bytes, in
 * binary SHA-1 fingerprint form.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for NULL arguments,
 * ERROR_NOT_SUPPORTED for local key lookup on WebAssembly, or a key/format
 * error.
 */
asciichat_error_t
get_gpg_fingerprint(const char *gpg_key_text,
                    uint8_t fingerprint_out[GPG_FINGERPRINT_SIZE]);

/**
 * @brief Read the binary long key ID.
 *
 * The 8-byte ID is usually displayed as 16 hexadecimal characters. Use
 * the full fingerprint when selecting a trusted identity.
 * @param[in] gpg_key_text One armored certificate or a local key identifier.
 * @param[out] key_id_out Buffer for GPG_KEY_ID_SIZE bytes, the final eight
 * bytes of the key's version 4 fingerprint.
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for NULL arguments,
 * ERROR_NOT_SUPPORTED for local key lookup on WebAssembly, or a key/format
 * error.
 */
asciichat_error_t get_gpg_key_id(const char *gpg_key_text,
                                 uint8_t key_id_out[GPG_KEY_ID_SIZE]);

/**
 * @brief Report whether an OpenPGP key has expired.
 * @param[in] gpg_key_text One armored certificate or a local key identifier.
 * @param[out] is_expired Receives the expiry status. An unresolvable native
 * key sets this to false.
 * @return ASCIICHAT_OK when the status or fallback was written,
 * ERROR_INVALID_PARAM for NULL arguments, or ERROR_CRYPTO_KEY if the
 * resolved key's expiry cannot be read. WebAssembly returns
 * ERROR_NOT_SUPPORTED because the browser parser cannot verify expiration
 * self-signatures.
 * @warning The fallback value false alone does not establish key validity.
 */
asciichat_error_t check_gpg_key_expiry(const char *gpg_key_text,
                                       bool *is_expired);

/** @} */

/** @name GPG Key Formatting
 * @{
 */

/**
 * @brief Format the long key ID for display.
 *
 * Writes `GPG key ID: <16 hex digits>` or a generic description if the
 * ID cannot be resolved.
 *
 * @param[in] gpg_key_text One armored certificate or a local key identifier.
 * @param[out] output Buffer for the NUL-terminated display string.
 * @param[in] output_size Buffer capacity in bytes, at least 64.
 * @return ASCIICHAT_OK on success (including the generic description),
 * ERROR_INVALID_PARAM for invalid arguments, or ERROR_STRING on format failure.
 */
asciichat_error_t format_gpg_key_display(const char *gpg_key_text, char *output,
                                         size_t output_size);

/**
 * @brief Copy an OpenPGP user ID for display.
 *
 * The user ID can contain a full name and email, for example
 * `Example User <user@example.invalid>`. Native builds use RNP's primary
 * user ID. WebAssembly reads the first User ID packet from a supplied
 * armored public certificate.
 *
 * @param[in] gpg_key_text One armored certificate or a local key identifier.
 * @param[out] comment_out Buffer for the NUL-terminated user ID.
 * @param[in] comment_size Buffer capacity in bytes, greater than zero.
 * @return ASCIICHAT_OK on success, ERROR_BUFFER if the user ID does not fit,
 * ERROR_NOT_SUPPORTED for local key lookup on WebAssembly, or a
 * parameter/key error.
 * @warning Display names and email addresses are not proof of identity.
 */
asciichat_error_t extract_gpg_key_comment(const char *gpg_key_text,
                                          char *comment_out,
                                          size_t comment_size);

/** @} */
/** @} */

#ifdef __cplusplus
}
#endif
