/**
 * @file
 * @ingroup keys
 * @brief Resolve Ed25519 public keys and agent keygrips through RNP.
 */

#include "rnp_backend.h"

#include <ascii-chat/crypto/gpg/export.h>
#include <recast/defer.h>
#include <string.h>

asciichat_error_t gpg_get_public_key(const char *key_id,
                                     uint8_t *public_key_out,
                                     char *keygrip_out) {
  if (!key_id || !public_key_out)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP key ID or public key output");
  rnp_ffi_t ffi = NULL;
  rnp_key_handle_t key = NULL;
  defer(rnp_ffi_destroy(ffi));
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
