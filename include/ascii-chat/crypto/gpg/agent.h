#pragma once

/**
 * @file
 * @ingroup crypto
 */

/**
 * @brief GPG agent connection and communication interface
 * @addtogroup crypto
 * @{
 *
 * This header provides GPG agent (gpg-agent) integration for signing operations
 * with GPG keys. Allows private keys to stay in GPG agent without being loaded
 * into application memory.
 *
 * @note GPG agent protocol: Uses libassuan to speak the Assuan protocol with
 * gpg-agent. Keys stay in agent and are never loaded into application memory.
 *
 * @note Platform support:
 *       - Unix: Connects to the agent's Unix-domain socket via libassuan.
 *       - Windows: Connects through GnuPG's `S.gpg-agent` redirection file
 *         (loopback port and authentication nonce) natively via libassuan.
 *
 * @note Key format: Only Ed25519 GPG keys are supported.
 *       RSA/ECDSA GPG keys are NOT supported.
 *
 * @note Keygrip: GPG uses keygrips (40-char hex strings) to identify keys in
 * the agent. Keygrips are computed from public key material and are stable
 * identifiers.
 *
 * @note Agent detection: Verifies connectivity and the Assuan greeting.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date October 2025
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/sizes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Opaque handle to an active gpg-agent Assuan connection.
 * @ingroup crypto
 */
typedef struct gpg_agent gpg_agent_t;

/**
 * @name GPG Agent Connection Management
 * @{
 */

/**
 * @brief Connect to gpg-agent
 * @return Opaque agent handle on success, NULL on error.
 *
 * Establishes a connection to GPG agent using libassuan.
 * @note Socket location: `ASCII_CHAT_GPG_AGENT_SOCKET` overrides discovery.
 * By default, checks `S.gpg-agent` in the GnuPG home. Unix also checks
 * the user's runtime directory, including GnuPG's hashed subdirectory for
 * a custom `GNUPGHOME`. If the standard paths fail on Unix, an available
 * `gpgconf` can resolve an installation-specific socket directory.
 * Windows checks `GNUPGHOME`, then `HKCU\Software\GNU\GnuPG:HomeDir`,
 * then the `gnupg` directory in `APPDATA` to resolve the GnuPG home.
 * If the endpoint is outside that home, Windows checks
 * the `gnupg` directory in `LOCALAPPDATA` or its hashed subdirectory for a
 * custom home.
 *
 * @note Assuan protocol: After connection, receives the agent greeting and
 * sends terminal, display, locale, and other Pinentry session settings.
 *
 * @note Connection ownership: Caller must call gpg_agent_disconnect() when
 * done. Failing to disconnect will leak connection resources.
 *
 * @warning Agent requirement: GPG agent must be running and accessible.
 *          Returns NULL if agent is not available (not running, wrong path,
 * etc.).
 *
 * @ingroup crypto
 */
gpg_agent_t *gpg_agent_connect(void);

/**
 * @brief Connect to gpg-agent, launching it on demand if not running.
 * @return Opaque agent handle on success, NULL on error.
 *
 * Only call this when GPG private-key agent operations are actually needed.
 * Does not launch gpg-agent when `ASCII_CHAT_GPG_AGENT_SOCKET` is explicitly
 * set (e.g., in tests or custom socket setups).
 *
 * @ingroup crypto
 */
gpg_agent_t *gpg_agent_connect_or_launch(void);

/**
 * @brief Disconnect from gpg-agent
 * @param agent Connected handle from gpg_agent_connect().
 *
 * Sends BYE, closes the connection to GPG agent, and releases resources.
 * A NULL handle records ERROR_INVALID_PARAM on the error stack.
 *
 * @warning Always call this after gpg_agent_connect() to avoid resource leaks.
 *
 * @ingroup crypto
 */
void gpg_agent_disconnect(gpg_agent_t *agent);

/**
 * @brief Check if GPG agent is available
 * @return true if gpg-agent is running and accessible, false otherwise
 *
 * Checks if GPG agent is running by attempting to connect and immediately
 * disconnecting. Uses gpg_agent_connect() internally.
 *
 * @ingroup crypto
 */
bool gpg_agent_is_available(void);

/** @} */

/**
 * @name GPG Agent Signing Operations
 * @{
 */

/**
 * @brief Sign a message using GPG agent
 * @param agent Connected handle from gpg_agent_connect().
 * @param keygrip GPG keygrip (40-char hex string, must not be NULL)
 * @param message Message to sign (must not be NULL)
 * @param message_len Message length (must be > 0)
 * @param signature_out Output buffer for signature (must be >= 64 bytes for
 * Ed25519)
 * @param signature_len_out Output parameter for signature length (must not be
 * NULL)
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for invalid arguments,
 * or ERROR_CRYPTO if the agent rejects the request, the connection fails,
 * or the response is malformed.
 *
 * Signs message using GPG agent Assuan protocol PKSIGN command.
 * Key stays in GPG agent - private key never enters application memory.
 *
 * @note Assuan protocol commands:
 *       1. `SIGKEY <keygrip>` selects the signing key.
 *       2. `SETHASH 10 <hex_hash>` sends the SHA-512 digest of the message.
 *       3. `PKSIGN` requests a signature.
 *
 * @note Signature format: Returns raw Ed25519 signature (64 bytes).
 *       Format: R || S (32 bytes each) for Ed25519.
 *
 * @ingroup crypto
 */
asciichat_error_t gpg_agent_sign(gpg_agent_t *agent, const char *keygrip,
                                 const uint8_t *message, size_t message_len,
                                 uint8_t *signature_out,
                                 size_t *signature_len_out);

/**
 * @brief Parse a canonical/advanced S-expression Ed25519 signature from
 * gpg-agent
 *
 * Parses `(sig-val (eddsa (r <bytes>) (s <bytes>)))` into a 64-byte raw
 * Ed25519 signature (`R || S`), normalizing variable-length big-endian `r`/`s`
 * encodings (left-padding shorter values and stripping leading `0x00` bytes
 * from 33-byte signed-MPI encodings) and tolerating field reordering and extra
 * tags.
 *
 * @param data Pointer to S-expression bytes (must not be NULL)
 * @param len Length of S-expression bytes (must be > 0)
 * @param sig_out Output buffer receiving the 64-byte Ed25519 signature
 * @return ASCIICHAT_OK on success, ERROR_INVALID_PARAM for invalid arguments,
 * or ERROR_CRYPTO if the S-expression is malformed or not a valid Ed25519
 * signature.
 *
 * @ingroup crypto
 */
asciichat_error_t
gpg_parse_ed25519_sig_sexp(const uint8_t *data, size_t len,
                           uint8_t sig_out[ED25519_SIGNATURE_SIZE]);

/**
 * @brief Check whether gpg-agent holds the private key for a keygrip
 *
 * Connects to gpg-agent and sends `HAVEKEY <keygrip>`.
 *
 * @param keygrip 40-character hexadecimal GPG keygrip
 * @return true if gpg-agent reports OK for the keygrip, false otherwise
 *
 * @ingroup crypto
 */
bool gpg_agent_has_key(const char *keygrip);

/** @} */

/** @} */ /* crypto */

#ifdef __cplusplus
}
#endif
