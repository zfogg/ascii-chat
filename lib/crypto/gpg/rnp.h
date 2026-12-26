#pragma once

/**
 * @file
 * @ingroup keys
 * @brief Internal RNP adapter for OpenPGP stores, signing keys, and imports.
 *
 * Public imports live in an in-memory RNP context. Local lookups open the
 * GnuPG store read-only and select a usable Ed25519 signing key from the
 * certificate or its subkeys. A key handle must be destroyed before the
 * RNP context that owns its store.
 */

#include <ascii-chat/common.h>
#include <ascii-chat/crypto/sizes.h>
#include <rnp/rnp.h>

#define OPENPGP_KEY_INPUT_LIMIT (1024U * 1024U)

asciichat_error_t openpgp_gnupg_home(char *path, size_t capacity);
asciichat_error_t openpgp_import(rnp_ffi_t ffi, const void *data, size_t size,
                                 uint32_t flags);
/** Open an RNP context for the current GnuPG home. The caller destroys it. */
asciichat_error_t openpgp_local_store(bool secret, rnp_ffi_t *ffi_out);
/** Open the local store and resolve a signing key. The caller owns both
 * handles. */
asciichat_error_t openpgp_local_key(const char *id, bool secret,
                                    rnp_ffi_t *ffi_out,
                                    rnp_key_handle_t *key_out);
bool openpgp_signing_key(rnp_key_handle_t key);
asciichat_error_t
openpgp_public_bytes(rnp_key_handle_t key,
                     uint8_t public_key[ED25519_PUBLIC_KEY_SIZE]);
/** Unlock a software key and copy its Ed25519 public bytes and secret seed.
 * Clear the seed buffer with sodium_memzero() when finished.
 */
asciichat_error_t
openpgp_secret_bytes(rnp_ffi_t ffi, rnp_key_handle_t key,
                     uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                     uint8_t seed[ED25519_SEED_SIZE]);
/** Import an armored or binary software key into a temporary in-memory store.
 * Clear the returned seed buffer with sodium_memzero() when finished.
 */
asciichat_error_t
openpgp_import_secret(const void *data, size_t size,
                      uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                      uint8_t seed[ED25519_SEED_SIZE]);
asciichat_error_t
openpgp_import_public(const void *data, size_t size,
                      uint8_t public_key[ED25519_PUBLIC_KEY_SIZE]);
asciichat_error_t openpgp_lookup_key(rnp_ffi_t ffi, const char *id,
                                     rnp_key_handle_t *key_out);
asciichat_error_t openpgp_find_key(rnp_ffi_t ffi, const char *id, bool secret,
                                   rnp_key_handle_t *key_out);
bool openpgp_password(rnp_ffi_t ffi, void *context, rnp_key_handle_t key,
                      const char *purpose, char *output, size_t capacity);
/**
 * Destroy an RNP FFI handle and preserve the OpenSSL 3/4 default provider
 * (RNP unloads the process-global "default" provider on destroy).
 */
void openpgp_ffi_destroy(rnp_ffi_t ffi);
