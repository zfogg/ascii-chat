/**
 * @weakgroup keys
 * @{
 */

/**
 * @file
 * @ingroup keys
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/key_types.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KEY_IDENTITY_BUFFER_SIZE 2048

/** Format public identity with full fingerprint and optional Keymask v2.
 * cols is the available content width; insufficient width suppresses the art.
 */
ASCIICHAT_API asciichat_error_t key_identity_format(const public_key_t *key,
                                                    bool art, bool unicode,
                                                    int cols, char *out,
                                                    size_t size);

/** Format using the current terminal capabilities and snapshot policy. */
ASCIICHAT_API asciichat_error_t
key_identity_format_terminal(const public_key_t *key, char *out, size_t size);

/** Return the end of a complete Keymask heading/art block, or NULL.
 * Allows notice renderers to use the terminal's default foreground for art.
 */
const char *key_identity_art_end(const char *text);

/** Announce a public identity using the existing notice/logging policy. */
ASCIICHAT_API void key_identity_announce(const char *label,
                                         const public_key_t *key);

#ifdef __cplusplus
}
#endif

/** @} */
