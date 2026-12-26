/**
 * @file
 * @ingroup keys
 * @brief Resolve Ed25519 public keys and agent keygrips through RNP.
 */

#include "rnp.h"

#include <ascii-chat/crypto/gpg/agent.h>
#include <ascii-chat/crypto/gpg/export.h>
#include <recast/defer.h>
#include <rnp/rnp_err.h>
#include <string.h>

asciichat_error_t gpg_get_public_key(const char *key_id,
                                     uint8_t *public_key_out,
                                     char *keygrip_out) {
  if (!key_id || !public_key_out)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP key ID or public key output");
  rnp_ffi_t ffi = NULL;
  rnp_key_handle_t key = NULL;
  defer(openpgp_ffi_destroy(ffi));
  defer(rnp_key_handle_destroy(key));
  asciichat_error_t rc = openpgp_local_key(key_id, false, &ffi, &key);
  if (rc != ASCIICHAT_OK)
    return rc;

  char *grip = NULL;
  defer(rnp_buffer_destroy(grip));
  if (keygrip_out &&
      (rnp_key_get_grip(key, &grip) || !grip || strlen(grip) != 40))
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot get OpenPGP keygrip");

  rc = openpgp_public_bytes(key, public_key_out);
  if (rc == ASCIICHAT_OK && keygrip_out)
    memcpy(keygrip_out, grip, 41);
  return rc;
}

asciichat_error_t gpg_find_agent_key_in_armored(const char *armored_key,
                                                size_t armored_len,
                                                uint8_t *public_key_out,
                                                char *keygrip_out,
                                                bool *found_in_local_db) {
  if (found_in_local_db)
    *found_in_local_db = false;
  if (!armored_key || !armored_len || !public_key_out || !keygrip_out)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing armored OpenPGP key or output buffers");

  rnp_ffi_t ffi = NULL;
  if (rnp_ffi_create(&ffi, "GPG", "GPG") != RNP_SUCCESS || !ffi)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot initialize OpenPGP context");
  defer(openpgp_ffi_destroy(ffi));

  asciichat_error_t rc =
      openpgp_import(ffi, armored_key, armored_len, RNP_LOAD_SAVE_PUBLIC_KEYS);
  if (rc != ASCIICHAT_OK)
    return rc;

  rnp_identifier_iterator_t iter = NULL;
  if (rnp_identifier_iterator_create(ffi, &iter, "grip") != RNP_SUCCESS ||
      !iter)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Cannot iterate OpenPGP keygrips");
  defer(rnp_identifier_iterator_destroy(iter));

  rnp_ffi_t local_ffi = NULL;
  bool local_store_checked = false;
  defer(openpgp_ffi_destroy(local_ffi));

  const char *grip = NULL;
  while (rnp_identifier_iterator_next(iter, &grip) == RNP_SUCCESS && grip) {
    if (strlen(grip) != 40)
      continue;
    rnp_key_handle_t key = NULL;
    if (rnp_locate_key(ffi, "grip", grip, &key) != RNP_SUCCESS || !key)
      continue;
    defer(rnp_key_handle_destroy(key));

    uint8_t pk[ED25519_PUBLIC_KEY_SIZE];
    if (!openpgp_signing_key(key) ||
        openpgp_public_bytes(key, pk) != ASCIICHAT_OK)
      continue;

    if (gpg_agent_has_key(grip)) {
      memcpy(public_key_out, pk, ED25519_PUBLIC_KEY_SIZE);
      memcpy(keygrip_out, grip, 41);
      return ASCIICHAT_OK;
    }

    // Check GnuPG's local secret key database (GNUPGHOME / ~/.gnupg) for ONLY
    // this matched keygrip so we can guide the user to unlock via gpg-agent
    // pinentry.
    if (found_in_local_db && !*found_in_local_db) {
      if (!local_store_checked) {
        local_store_checked = true;
        (void)openpgp_local_store(true, &local_ffi);
      }
      if (local_ffi) {
        rnp_key_handle_t local_key = NULL;
        if (openpgp_find_key(local_ffi, grip, true, &local_key) ==
                ASCIICHAT_OK &&
            local_key) {
          rnp_key_handle_destroy(local_key);
          *found_in_local_db = true;
          memcpy(keygrip_out, grip, 41);
        }
      }
    }
  }

  return SET_ERRNO(ERROR_NOT_FOUND,
                   "No matching Ed25519 OpenPGP key found in gpg-agent");
}
