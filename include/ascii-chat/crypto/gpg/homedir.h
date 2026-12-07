/**
 * @weakgroup crypto
 * @{
 */

/**
 * @file
 * @ingroup crypto
 * @brief Temporary GPG homedir management for isolated key operations
 *
 * Provides a unique directory for callers that need a filesystem-backed,
 * isolated keyring. The helper leaves the user's configured GnuPG home alone.
 * ascii-chat imports OpenPGP certificate data in memory. Call
 * gpg_homedir_destroy() to remove the temporary directory and its contents.
 *
 * @code
 * gpg_homedir_t *homedir = gpg_homedir_create();
 * if (!homedir)
 *   return SET_ERRNO(ERROR_CRYPTO_KEY, "Failed to create isolated keyring");
 *
 * const char *path = gpg_homedir_path(homedir);
 * if (path)
 *   log_debug("Temporary keyring directory: %s", path);
 * gpg_homedir_destroy(homedir);
 * @endcode
 */

#pragma once

#include "../../asciichat_errno.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Opaque handle to a temporary GPG homedir
 */
typedef struct gpg_homedir gpg_homedir_t;

/**
 * @brief Create a temporary GPG homedir for isolated key operations
 *
 * Creates a temporary directory and requests owner-only permissions (0700).
 * Each successful call owns a separate directory. The caller decides what
 * files to place there.
 *
 * @return Pointer to homedir handle on success, NULL on failure
 *         Caller must destroy with gpg_homedir_destroy()
 *
 * @note The directory is created in the system temp location (TMPDIR, /tmp,
 * etc.)
 */
gpg_homedir_t *gpg_homedir_create(void);

/**
 * @brief Get the temporary homedir path
 *
 * Returns the filesystem path of the temporary homedir.
 *
 * @param homedir Handle from gpg_homedir_create()
 * @return Pointer to path string (valid until gpg_homedir_destroy() is called)
 *         Returns NULL if homedir is invalid
 */
const char *gpg_homedir_path(const gpg_homedir_t *homedir);

/**
 * @brief Destroy a temporary GPG homedir and clean up all files
 *
 * Recursively deletes the temporary directory and all its contents.
 * Safe to call on NULL pointer (no-op).
 *
 * @param homedir Handle from gpg_homedir_create() (can be NULL)
 */
void gpg_homedir_destroy(gpg_homedir_t *homedir);

#ifdef __cplusplus
}
#endif

/** @} */
