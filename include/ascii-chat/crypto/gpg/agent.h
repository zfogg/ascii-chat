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
 * @note GPG agent protocol: Implements Assuan protocol for communicating with
 * gpg-agent. Keys stay in agent and are never loaded into application memory.
 *
 * @note Platform support:
 *       - Unix: Connects to the agent's Unix-domain socket.
 *       - Windows: Reads the loopback port and authentication nonce from
 *         GnuPG's `S.gpg-agent` endpoint file and connects over loopback.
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
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @name GPG Agent Connection Management
 * @{
 */

/**
 * @brief Connect to gpg-agent
 * @return Connected socket handle on success, -1 on error.
 *
 * Establishes connection to GPG agent using Assuan protocol.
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
 * @note Assuan protocol: After connection, sends initial commands:
 *       - Receives "OK Pleased to meet you" greeting
 *       - Sends terminal, display, locale, and other Pinentry session settings
 *
 * @note Connection ownership: Caller must call gpg_agent_disconnect() when
 * done. Failing to disconnect will leak socket handles.
 *
 * @warning Agent requirement: GPG agent must be running and accessible.
 *          Returns -1 if agent is not available (not running, wrong path,
 * etc.).
 *
 * @warning Socket cleanup: Must call gpg_agent_disconnect() to close socket.
 *          Failing to do so will leak file descriptors/handles.
 *
 * @ingroup crypto
 */
intptr_t gpg_agent_connect(void);

/**
 * @brief Disconnect from gpg-agent
 * @param sock Connected socket handle from gpg_agent_connect().
 *
 * Closes connection to GPG agent and releases socket resources.
 * A negative handle records ERROR_INVALID_PARAM on the error stack.
 *
 * @note Assuan protocol: No goodbye message needed - just closes socket.
 *       GPG agent handles disconnections gracefully.
 *
 * @warning Always call this after gpg_agent_connect() to avoid resource leaks.
 *
 * @ingroup crypto
 */
void gpg_agent_disconnect(intptr_t sock);

/**
 * @brief Check if GPG agent is available
 * @return true if gpg-agent is running and accessible, false otherwise
 *
 * Checks if GPG agent is running by attempting to connect and immediately
 * disconnecting. Uses gpg_agent_connect() internally.
 *
 * @note Agent detection: Attempts actual connection to verify agent is running.
 *       Returns false if connection fails for any reason.
 *
 * @note Connection test: Creates temporary connection and closes it
 * immediately. Does not leave connection open.
 *
 * @note Performance: Involves actual socket connection - may be slow if agent
 * is not running. Consider caching result if calling frequently.
 *
 * @warning Agent may not be running: Function returns false if agent is not
 * running, its endpoint is missing, or permissions prevent access.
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
 * @param sock Connected socket handle from gpg_agent_connect().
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
 * @note Key selection: Uses keygrip to identify key in agent.
 *       Keygrip is 40-char hex string computed from public key material.
 *
 * @note Signature format: Returns raw Ed25519 signature (64 bytes).
 *       Format: R || S (32 bytes each) for Ed25519.
 *
 * @note Connection requirement: Requires active connection from
 * gpg_agent_connect(). Does not create or close connection - caller manages
 * connection lifecycle.
 *
 * @warning Buffer size: signature_out must be at least 64 bytes for Ed25519.
 *          Function writes up to 64 bytes and sets signature_len_out
 * accordingly.
 *
 * @ingroup crypto
 */
asciichat_error_t gpg_agent_sign(intptr_t sock, const char *keygrip,
                                 const uint8_t *message, size_t message_len,
                                 uint8_t *signature_out,
                                 size_t *signature_len_out);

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
