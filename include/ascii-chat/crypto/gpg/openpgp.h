#pragma once

/**
 * @file
 * @ingroup crypto
 */

/**
 * @brief OpenPGP (RFC 4880) packet format parser
 * @addtogroup crypto
 * @{
 *
 * Implements OpenPGP packet decoding for exported certificates and Ed25519
 * keys. The portable readers work on supplied data in native and WASM builds.
 *
 * Supported features:
 * - PGP armored format (-----BEGIN PGP PUBLIC KEY BLOCK-----)
 * - Base64 decoding of armored data
 * - OpenPGP packet header parsing (old and new formats)
 * - Version 4 public key fingerprints and user ID packets for display
 * - Ed25519 (algorithm 22) public key and unencrypted secret seed extraction
 * - Native import of protected Ed25519 secret keys through RNP
 *
 * @note Limitations:
 * - Portable key extraction supports version 4 Ed25519 (algorithm 22).
 * - Metadata is read from packets without verifying certificate signatures.
 * - The public armor reader skips the armor checksum.
 * - WASM secret key extraction supports unencrypted exports.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

#include "../../common.h"
#include <ascii-chat/crypto/sizes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief The framing fields needed to locate and classify one OpenPGP packet
 * body
 * @brief The parsed identity portion of an OpenPGP public-key packet
 * @brief The parsed public and private material from an OpenPGP secret-key
 * packet
 * @name OpenPGP Constants
 * @{
 */

/** @brief OpenPGP packet tag for Public Key Packet */
#define OPENPGP_TAG_PUBLIC_KEY 6

/** @brief OpenPGP packet tag for Secret Key Packet */
#define OPENPGP_TAG_SECRET_KEY 5

/** @brief OpenPGP packet tag for User ID Packet */
#define OPENPGP_TAG_USER_ID 13

/** @brief OpenPGP packet tag for Signature Packet */
#define OPENPGP_TAG_SIGNATURE 2

/** @brief OpenPGP algorithm ID for EdDSA (Ed25519) */
#define OPENPGP_ALGO_EDDSA 22

/** @brief OpenPGP algorithm ID for ECDH (Curve25519) */
#define OPENPGP_ALGO_ECDH 18

/** @} */

/**
 * @name OpenPGP Packet Header
 * @{
 */

/**
 * @brief The framing fields needed to locate and classify one OpenPGP packet
 * body.
 *
 * `tag` identifies the packet kind, `length` is the number of body bytes,
 * `header_len` tells the caller where that body begins, and `new_format`
 * records which RFC 4880 header encoding was used. Packet readers use this
 * value to advance through a byte stream without retaining any packet data.
 */
typedef struct {
  uint8_t tag;       ///< Packet tag (type identifier)
  size_t length;     ///< Packet body length
  size_t header_len; ///< Header length (bytes consumed by header)
  bool new_format;   ///< True if new format, false if old format
} openpgp_packet_header_t;

/** @} */

/**
 * @name OpenPGP Public Key Packet
 * @{
 */

/**
 * @brief The parsed identity portion of an OpenPGP public-key packet.
 *
 * Represents the parsed data from a Public Key Packet (tag 6),
 * `version`, `created`, and `algorithm` preserve the packet header fields;
 * `pubkey` holds the Ed25519 public key and `keyid` holds the trailing key
 * identifier used to match it. The parser fills this value object, which has
 * no heap ownership.
 */
typedef struct {
  uint8_t version;   ///< Packet version (should be 4)
  uint32_t created;  ///< Creation timestamp (Unix epoch)
  uint8_t algorithm; ///< Public key algorithm (22 = EdDSA)
  uint8_t pubkey[ED25519_PUBLIC_KEY_SIZE]; ///< Ed25519 public key (32 bytes)
  uint64_t keyid; ///< OpenPGP Key ID (last 8 bytes of fingerprint)
} openpgp_public_key_t;

/** @} */

/**
 * @name OpenPGP Secret Key Packet
 * @{
 */

/**
 * @brief The parsed public and private material from an OpenPGP secret-key
 * packet.
 *
 * Represents the parsed data from a Secret Key Packet (tag 5),
 * The public half mirrors `openpgp_public_key_t`; `seckey` contains the
 * Ed25519 seed and `is_encrypted` records whether the packet used protected
 * secret-key material. The current parser accepts only unencrypted version-4
 * EdDSA packets, and callers must treat `seckey` as sensitive memory.
 */
typedef struct {
  uint8_t version;   ///< Packet version (should be 4)
  uint32_t created;  ///< Creation timestamp (Unix epoch)
  uint8_t algorithm; ///< Public key algorithm (22 = EdDSA)
  uint8_t pubkey[ED25519_PUBLIC_KEY_SIZE]; ///< Ed25519 public key (32 bytes)
  uint8_t seckey[ED25519_SEED_SIZE];       ///< Ed25519 secret key (32 bytes)
  uint64_t keyid;    ///< OpenPGP Key ID (last 8 bytes of fingerprint)
  bool is_encrypted; ///< True if secret key material is encrypted
} openpgp_secret_key_t;

/** @} */

/**
 * @name PGP Armored Format Parsing
 * @{
 */

/**
 * @brief Decode public key armor. Release the returned packet buffer with
 * SAFE_FREE(). The armor checksum is skipped.
 */
asciichat_error_t openpgp_decode_public_armor(const char *armored_text,
                                              uint8_t **binary_out,
                                              size_t *binary_len);

/**
 * @brief Read a version 4 certificate fingerprint and optionally its first user
 * ID.
 * @param packets Binary public certificate bytes.
 * @param packet_len Length of packets in bytes.
 * @param fingerprint Buffer for GPG_FINGERPRINT_SIZE bytes.
 * @param user_id Optional buffer for the first user ID.
 * @param user_id_capacity Buffer capacity including the NUL terminator.
 * @return ASCIICHAT_OK or an ascii-chat error code.
 * @warning The user ID is unverified display metadata. The parser does not
 * evaluate self-signatures or resolve the certified primary user ID.
 */
asciichat_error_t
openpgp_read_public_metadata(const uint8_t *packets, size_t packet_len,
                             uint8_t fingerprint[GPG_FINGERPRINT_SIZE],
                             char *user_id, size_t user_id_capacity);

/**
 * @brief Parse PGP armored key block and extract Ed25519 public key
 * @param armored_text PGP armored text (-----BEGIN PGP PUBLIC KEY BLOCK-----)
 * @param ed25519_pk Output buffer for Ed25519 public key (32 bytes)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Parses a complete PGP armored key block:
 * 1. Extracts base64 data between BEGIN/END markers
 * 2. Decodes base64 to binary OpenPGP packets
 * 3. Parses packet headers to find public key packet (tag 6)
 * 4. Extracts Ed25519 public key from packet body
 *
 * @note Only supports Ed25519 keys (algorithm 22)
 * @note Ignores signatures, user IDs, and other packet types
 * @note Does not verify checksums or signatures
 *
 * Example armored format:
 * ```
 * -----BEGIN PGP PUBLIC KEY BLOCK-----
 *
 * mDMEaWxCORYJKwYBBAHaRw8BAQdAOaykIMyaQi8CBTNiF9o/Nbm6L5DwR9h1maS3
 * yqG5PFO0MmFzY2lpLWNoYXQgRGlzY292ZXJ5IFNlcnZpY2UgPGFjZHNAYXNjaWkt
 * ...
 * =+ncm
 * -----END PGP PUBLIC KEY BLOCK-----
 * ```
 *
 * @ingroup crypto
 */
asciichat_error_t
openpgp_parse_armored_pubkey(const char *armored_text,
                             uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]);

/** Parse a binary OpenPGP public-key packet stream and extract its Ed25519 key.
 */
asciichat_error_t
openpgp_parse_binary_pubkey(const uint8_t *data, size_t data_len,
                            uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Parse PGP armored secret key block and extract Ed25519 keypair
 * @param armored_text PGP armored text (-----BEGIN PGP PRIVATE KEY BLOCK-----)
 * @param ed25519_pk Output buffer for Ed25519 public key (32 bytes)
 * @param ed25519_sk Output buffer for Ed25519 secret key (32 bytes)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Parses a complete PGP armored secret key block:
 * 1. Extracts base64 data between BEGIN/END markers
 * 2. Decodes base64 to binary OpenPGP packets
 * 3. Parses packet headers to find secret key packet (tag 5)
 * 4. Extracts Ed25519 public and secret keys from packet body
 *
 * @note Only supports Ed25519 keys (algorithm 22)
 * @note The portable path supports unencrypted secret keys (S2K usage = 0).
 * Native builds pass protected keys to RNP, using ASCII_CHAT_KEY_PASSWORD or
 * an interactive prompt.
 * @note Ignores signatures, user IDs, and other packet types
 * @note Does not verify checksums or signatures
 *
 * Example armored format:
 * ```
 * -----BEGIN PGP PRIVATE KEY BLOCK-----
 *
 * lIYEaWxCORYJKwYBBAHaRw8BAQdAOaykIMyaQi8CBTNiF9o/Nbm6L5DwR9h1maS3
 * yqG5PFMAAQDm8...
 * =abcd
 * -----END PGP PRIVATE KEY BLOCK-----
 * ```
 *
 * @ingroup crypto
 */
asciichat_error_t
openpgp_parse_armored_seckey(const char *armored_text,
                             uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE],
                             uint8_t ed25519_sk[ED25519_SEED_SIZE]);

/** Read a binary OpenPGP Ed25519 secret-key stream. Native builds can unlock
 * protected exports through RNP. The WASM reader accepts unencrypted exports.
 */
asciichat_error_t
openpgp_parse_binary_seckey(const uint8_t *data, size_t data_len,
                            uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE],
                            uint8_t ed25519_sk[ED25519_SEED_SIZE]);

/** Validate an OpenPGP secret key without an interactive passphrase prompt. */
asciichat_error_t openpgp_validate_seckey(const void *data, size_t size,
                                          bool armored);

/** @} */

/**
 * @name OpenPGP Packet Parsing
 * @{
 */

/**
 * @brief Parse OpenPGP packet header
 * @param data Packet data (starts with packet header byte)
 * @param data_len Length of packet data
 * @param header Output parameter for parsed header
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Parses OpenPGP packet header (old or new format):
 * - Old format: bit 7 = 1, bit 6 = 0, bits 5-2 = tag, bits 1-0 = length type
 * - New format: bit 7 = 1, bit 6 = 1, bits 5-0 = tag
 *
 * RFC 4880 Section 4.2: Packet Headers
 *
 * @ingroup crypto
 */
asciichat_error_t openpgp_parse_packet_header(const uint8_t *data,
                                              size_t data_len,
                                              openpgp_packet_header_t *header);

/**
 * @brief Parse OpenPGP Public Key Packet (tag 6)
 * @param packet_body Packet body data (after header)
 * @param body_len Length of packet body
 * @param pubkey Output parameter for parsed public key
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Parses Public Key Packet (tag 6) body:
 * - Version (1 byte, must be 4)
 * - Creation time (4 bytes, Unix timestamp)
 * - Algorithm (1 byte, 22 = EdDSA)
 * - Public key material (MPI format for Ed25519)
 *
 * RFC 4880 Section 5.5.2: Public-Key Packet Formats
 *
 * @note Only supports version 4 packets
 * @note Only supports EdDSA (algorithm 22)
 *
 * @ingroup crypto
 */
asciichat_error_t openpgp_parse_public_key_packet(const uint8_t *packet_body,
                                                  size_t body_len,
                                                  openpgp_public_key_t *pubkey);

/**
 * @brief Parse OpenPGP Secret Key Packet (tag 5)
 * @param packet_body Packet body data (after header)
 * @param body_len Length of packet body
 * @param seckey Output parameter for parsed secret key
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Parses Secret Key Packet (tag 5) body:
 * - Version (1 byte, must be 4)
 * - Creation time (4 bytes, Unix timestamp)
 * - Algorithm (1 byte, 22 = EdDSA)
 * - Public key material (MPI format for Ed25519)
 * - S2K usage (1 byte, must be 0 for unencrypted)
 * - Secret key material (32 bytes for Ed25519)
 *
 * RFC 4880 Section 5.5.3: Secret-Key Packet Formats
 *
 * @note Only supports version 4 packets
 * @note Only supports EdDSA (algorithm 22)
 * @note Only supports unencrypted secret keys (S2K usage = 0)
 *
 * @ingroup crypto
 */
asciichat_error_t openpgp_parse_secret_key_packet(const uint8_t *packet_body,
                                                  size_t body_len,
                                                  openpgp_secret_key_t *seckey);

/**
 * @brief Extract Ed25519 public key from MPI-encoded data
 * @param mpi MPI-encoded public key data
 * @param mpi_len Length of MPI data
 * @param ed25519_pk Output buffer for Ed25519 public key (32 bytes)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Extracts Ed25519 public key from OpenPGP MPI (Multi-Precision Integer)
 * format:
 * - 2 bytes: bit count (should be ~263 bits for Ed25519 with prefix)
 * - 1 byte: 0x40 prefix byte (Ed25519 marker)
 * - 32 bytes: Ed25519 public key
 *
 * RFC 4880 Section 3.2: Multiprecision Integers
 *
 * @ingroup crypto
 */
asciichat_error_t
openpgp_extract_ed25519_from_mpi(const uint8_t *mpi, size_t mpi_len,
                                 uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]);

/** @} */

/**
 * @name Base64 Decoding for PGP Armor
 * @{
 */

/**
 * @brief Decode PGP armored base64 data
 * @param base64 Base64-encoded string
 * @param base64_len Length of base64 string
 * @param binary_out Output buffer for decoded binary data (allocated by
 * function)
 * @param binary_len Output parameter for decoded data length
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Decodes base64 data from PGP armored format:
 * - Removes whitespace (newlines, spaces, tabs)
 * - Decodes using libsodium's base64 decoder
 * - Allocates output buffer (caller must free)
 *
 * @note Caller must free *binary_out using SAFE_FREE()
 *
 * @ingroup crypto
 */
asciichat_error_t openpgp_base64_decode(const char *base64, size_t base64_len,
                                        uint8_t **binary_out,
                                        size_t *binary_len);

/** @} */

/** @} */

#ifdef __cplusplus
}
#endif
