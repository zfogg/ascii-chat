#pragma once

#include <ascii-chat/common.h>
#include <ascii-chat/crypto/sizes.h>
#include <rnp/rnp.h>

#define OPENPGP_KEY_INPUT_LIMIT (1024U * 1024U)

asciichat_error_t openpgp_gnupg_home(char *path, size_t capacity);
asciichat_error_t openpgp_import(rnp_ffi_t ffi, const void *data, size_t size,
                                 uint32_t flags);
asciichat_error_t openpgp_local_store(bool secret, rnp_ffi_t *ffi_out);
asciichat_error_t openpgp_local_key(const char *id, bool secret,
                                    rnp_ffi_t *ffi_out,
                                    rnp_key_handle_t *key_out);
bool openpgp_signing_key(rnp_key_handle_t key);
asciichat_error_t
openpgp_public_bytes(rnp_key_handle_t key,
                     uint8_t public_key[ED25519_PUBLIC_KEY_SIZE]);
asciichat_error_t
openpgp_secret_bytes(rnp_key_handle_t key,
                     uint8_t public_key[ED25519_PUBLIC_KEY_SIZE],
                     uint8_t seed[ED25519_SEED_SIZE]);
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
