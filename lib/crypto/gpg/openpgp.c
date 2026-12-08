/**
 * @file
 * @ingroup crypto
 * @brief OpenPGP (RFC 4880) packet format parser implementation
 */

/**
 * @weakgroup crypto
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define CRYPTO_GPG_OPENPGP_PASSPHRASE_BUFFER_SIZE 512
#define CRYPTO_GPG_OPENPGP_FPR_OUTPUT_BUFFER_SIZE 4096

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common.h>
#ifndef EMSCRIPTEN_BUILD
#include "rnp_backend.h"
#endif
#include <ascii-chat/crypto/gpg/openpgp.h>
#include <ascii-chat/crypto/sha1.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/log/io.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/utf8.h>
#include <libplatform/compiler.h>
#include <libplatform/filesystem.h>
#include <libplatform/question.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <recast/defer.h>
#include <sodium.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

// =============================================================================
// Base64 Decoding for PGP Armor
// =============================================================================

asciichat_error_t openpgp_base64_decode(const char *base64, size_t base64_len,
                                        uint8_t **binary_out,
                                        size_t *binary_len) {
  if (!base64 || !binary_out || !binary_len || base64_len == SIZE_MAX) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters for base64 decode");
  }

  // Remove whitespace from base64 input (PGP armor has newlines)
  SAFE_MALLOC_DEFER_FREE(clean_base64, base64_len + 1, char *);
  if (!clean_base64)
    return SET_ERRNO(ERROR_MEMORY, "Cannot allocate OpenPGP base64 buffer");
  char *clean_ptr = clean_base64;
  for (size_t i = 0; i < base64_len; i++) {
    if (base64[i] != '\n' && base64[i] != '\r' && base64[i] != ' ' &&
        base64[i] != '\t') {
      *clean_ptr++ = base64[i];
    }
  }
  *clean_ptr = '\0';
  size_t clean_len = (size_t)(clean_ptr - clean_base64);
  if (!clean_len)
    return SET_ERRNO(ERROR_CRYPTO_KEY, "OpenPGP armor has no packet data");

  // Allocate max possible output size
  *binary_out = SAFE_MALLOC(clean_len, uint8_t *);
  if (!*binary_out)
    return SET_ERRNO(ERROR_MEMORY, "Cannot allocate OpenPGP packet buffer");

  const char *end;
  int result =
      sodium_base642bin(*binary_out, clean_len, clean_base64, clean_len, NULL,
                        binary_len, &end, sodium_base64_VARIANT_ORIGINAL);

  if (result != 0) {
    SAFE_FREE(*binary_out);
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Failed to decode base64 PGP armored data");
  }

  return ASCIICHAT_OK;
}

// =============================================================================
// OpenPGP Packet Header Parsing
// =============================================================================

asciichat_error_t openpgp_parse_packet_header(const uint8_t *data,
                                              size_t data_len,
                                              openpgp_packet_header_t *header) {
  if (!data || !header || data_len == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters for packet header parsing");
  }

  memset(header, 0, sizeof(openpgp_packet_header_t));

  uint8_t ctb = data[0]; // Cipher Type Byte

  // Check if bit 7 is set (all packets must have bit 7 = 1)
  if ((ctb & 0x80) == 0) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Invalid OpenPGP packet: bit 7 not set in CTB");
  }

  // Check if new format (bit 6 = 1) or old format (bit 6 = 0)
  if (ctb & 0x40) {
    // New format: bits 5-0 = tag
    header->new_format = true;
    header->tag = ctb & 0x3F;

    if (data_len < 2) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Insufficient data for new format packet header");
    }

    uint8_t len_byte = data[1];

    if (len_byte < 192) {
      // One-octet length
      header->length = len_byte;
      header->header_len = 2;
    } else if (len_byte < 224) {
      // Two-octet length
      if (data_len < 3) {
        return SET_ERRNO(ERROR_CRYPTO_KEY,
                         "Insufficient data for two-octet length");
      }
      header->length = ((len_byte - 192) << 8) + data[2] + 192;
      header->header_len = 3;
    } else if (len_byte == 255) {
      // Five-octet length
      if (data_len < 6) {
        return SET_ERRNO(ERROR_CRYPTO_KEY,
                         "Insufficient data for five-octet length");
      }
      header->length = ((size_t)data[2] << 24) | ((size_t)data[3] << 16) |
                       ((size_t)data[4] << 8) | data[5];
      header->header_len = 6;
    } else {
      // Partial body length (not supported for our use case)
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Partial body length not supported");
    }
  } else {
    // Old format: bits 5-2 = tag, bits 1-0 = length type
    header->new_format = false;
    header->tag = (ctb >> 2) & 0x0F;
    uint8_t length_type = ctb & 0x03;

    switch (length_type) {
    case 0: // One-octet length
      if (data_len < 2) {
        return SET_ERRNO(ERROR_CRYPTO_KEY,
                         "Insufficient data for one-octet length");
      }
      header->length = data[1];
      header->header_len = 2;
      break;

    case 1: // Two-octet length
      if (data_len < 3) {
        return SET_ERRNO(ERROR_CRYPTO_KEY,
                         "Insufficient data for two-octet length");
      }
      header->length = ((size_t)data[1] << 8) | data[2];
      header->header_len = 3;
      break;

    case 2: // Four-octet length
      if (data_len < 5) {
        return SET_ERRNO(ERROR_CRYPTO_KEY,
                         "Insufficient data for four-octet length");
      }
      header->length = ((size_t)data[1] << 24) | ((size_t)data[2] << 16) |
                       ((size_t)data[3] << 8) | data[4];
      header->header_len = 5;
      break;

    case 3: // Indeterminate length (not supported)
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Indeterminate length not supported");

    default:
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Invalid length type: %u",
                       length_type);
    }
  }

  log_debug("OpenPGP packet: tag=%u, length=%zu, header_len=%zu, new_format=%d",
            header->tag, header->length, header->header_len,
            header->new_format);

  return ASCIICHAT_OK;
}

// =============================================================================
// MPI (Multi-Precision Integer) Parsing
// =============================================================================

asciichat_error_t
openpgp_extract_ed25519_from_mpi(const uint8_t *mpi, size_t mpi_len,
                                 uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]) {
  if (!mpi || !ed25519_pk || mpi_len < 35) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Invalid parameters for MPI extraction (need at least 35 bytes)");
  }

  // MPI format:
  // - 2 bytes: bit count (big-endian)
  // - 1 byte: 0x40 prefix (Ed25519 marker)
  // - 32 bytes: Ed25519 public key

  uint16_t bit_count = ((uint16_t)mpi[0] << 8) | mpi[1];
  log_debug("MPI bit count: %u", bit_count);

  // Ed25519 with 0x40 prefix is typically 263 bits (0x0107)
  if (bit_count < 256 || bit_count > 270) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Unexpected MPI bit count for Ed25519: %u (expected ~263)",
                     bit_count);
  }

  // Check for 0x40 prefix byte
  if (mpi[2] != 0x40) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Missing 0x40 prefix byte in Ed25519 MPI (found 0x%02x)",
                     mpi[2]);
  }

  // Extract 32-byte Ed25519 public key
  memcpy(ed25519_pk, mpi + 3, ED25519_PUBLIC_KEY_SIZE);

  return ASCIICHAT_OK;
}

// =============================================================================
// Public Key Packet Parsing
// =============================================================================

asciichat_error_t
openpgp_parse_public_key_packet(const uint8_t *packet_body, size_t body_len,
                                openpgp_public_key_t *pubkey) {
  if (!packet_body || !pubkey || body_len < 6) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters for public key packet parsing");
  }

  memset(pubkey, 0, sizeof(openpgp_public_key_t));

  size_t offset = 0;

  // Version (1 byte, must be 4)
  pubkey->version = packet_body[offset++];
  if (pubkey->version != 4) {
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Unsupported OpenPGP public key version: %u (only version 4 supported)",
        pubkey->version);
  }

  // Creation time (4 bytes, big-endian Unix timestamp)
  pubkey->created = ((uint32_t)packet_body[offset] << 24) |
                    ((uint32_t)packet_body[offset + 1] << 16) |
                    ((uint32_t)packet_body[offset + 2] << 8) |
                    packet_body[offset + 3];
  offset += 4;

  // Algorithm (1 byte)
  pubkey->algorithm = packet_body[offset++];

  log_debug("Public key packet: version=%u, created=%u, algorithm=%u",
            pubkey->version, pubkey->created, pubkey->algorithm);

  // Only support EdDSA (algorithm 22)
  if (pubkey->algorithm != OPENPGP_ALGO_EDDSA) {
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Unsupported public key algorithm: %u (only EdDSA/22 supported)",
        pubkey->algorithm);
  }

  // EdDSA (Ed25519) keys have a special encoding:
  // - OID for the curve (variable length)
  // - 0x40 prefix byte
  // - 32 bytes of Ed25519 public key
  //
  // We search for the 0x40 prefix and extract the following 32 bytes

  // Search for 0x40 prefix byte in the remaining packet data
  bool found_prefix = false;
  size_t key_offset = 0;

  for (size_t i = offset; i < body_len - 32; i++) {
    if (packet_body[i] == 0x40) {
      key_offset = i + 1; // Point to first byte after 0x40
      found_prefix = true;
      log_debug("Found Ed25519 key prefix 0x40 at offset %zu", i);
      break;
    }
  }

  if (!found_prefix) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Ed25519 public key prefix (0x40) not found in packet");
  }

  if (key_offset + 32 > body_len) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Insufficient data for Ed25519 public "
                                       "key (need 32 bytes after 0x40 prefix)");
  }

  // Extract the 32-byte Ed25519 public key
  memcpy(pubkey->pubkey, packet_body + key_offset, ED25519_PUBLIC_KEY_SIZE);

  // Calculate Key ID (last 8 bytes of SHA-1 fingerprint)
  // For now, we'll skip fingerprint calculation and just extract from packet if
  // available The keyid is typically at a fixed offset for Ed25519 keys We'll
  // compute it properly by hashing the public key material

  // For version 4 keys, fingerprint = SHA-1(0x99 || length || packet_body)
  // Key ID = last 8 bytes of fingerprint
  // For simplicity, we'll set keyid to 0 for now (not critical for our use
  // case)
  pubkey->keyid = 0;

  return ASCIICHAT_OK;
}

// =============================================================================
// PGP Armored Format Parsing
// =============================================================================

asciichat_error_t
openpgp_parse_binary_pubkey(const uint8_t *data, size_t data_len,
                            uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]) {
  if (!data || data_len == 0 || !ed25519_pk) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Invalid parameters for binary OpenPGP public-key parsing");
  }

  size_t offset = 0;
  while (offset < data_len) {
    openpgp_packet_header_t header;
    asciichat_error_t result =
        openpgp_parse_packet_header(data + offset, data_len - offset, &header);
    if (result != ASCIICHAT_OK)
      return result;
    if (header.header_len > data_len - offset ||
        header.length > data_len - offset - header.header_len) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Truncated OpenPGP packet in public key");
    }
    if (header.tag == OPENPGP_TAG_PUBLIC_KEY) {
      openpgp_public_key_t pubkey;
      result = openpgp_parse_public_key_packet(
          data + offset + header.header_len, header.length, &pubkey);
      if (result == ASCIICHAT_OK) {
        memcpy(ed25519_pk, pubkey.pubkey, ED25519_PUBLIC_KEY_SIZE);
        return ASCIICHAT_OK;
      }
    }
    offset += header.header_len + header.length;
  }
  return SET_ERRNO(ERROR_CRYPTO_KEY,
                   "No Ed25519 public key found in OpenPGP data");
}

asciichat_error_t openpgp_decode_public_armor(const char *armored_text,
                                              uint8_t **binary_out,
                                              size_t *binary_len) {
  if (!armored_text || !binary_out || !binary_len)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP armor input or output");

  // Find the BEGIN marker
  const char *begin =
      strstr(armored_text, "-----BEGIN PGP PUBLIC KEY BLOCK-----");
  if (!begin) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Missing PGP PUBLIC KEY BLOCK BEGIN marker");
  }

  // Skip to the end of the BEGIN line
  const char *base64_start = strchr(begin, '\n');
  if (!base64_start) {
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Invalid PGP armored format: no newline after BEGIN marker");
  }
  base64_start++; // Skip the newline

  // Find the END marker
  const char *end = strstr(base64_start, "-----END PGP PUBLIC KEY BLOCK-----");
  if (!end) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Missing PGP PUBLIC KEY BLOCK END marker");
  }

  // Skip optional armor headers before the encoded payload.
  while (base64_start < end) {
    const char *next = strchr(base64_start, '\n');
    if (!next || next >= end ||
        !memchr(base64_start, ':', (size_t)(next - base64_start)))
      break;
    base64_start = next + 1;
  }

  // Checksum lines start with '='. Base64 padding stays in the payload.
  const char *base64_end = end;
  for (const char *line = base64_start; line < end;) {
    if (*line == '=') {
      base64_end = line;
      break;
    }
    const char *next = strchr(line, '\n');
    if (!next || next >= end)
      break;
    line = next + 1;
  }
  return openpgp_base64_decode(base64_start,
                               (size_t)(base64_end - base64_start), binary_out,
                               binary_len);
}

asciichat_error_t
openpgp_read_public_metadata(const uint8_t *packets, size_t packet_len,
                             uint8_t fingerprint[GPG_FINGERPRINT_SIZE],
                             char *user_id, size_t user_id_capacity) {
  if (!packets || !packet_len || !fingerprint || (user_id && !user_id_capacity))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing OpenPGP metadata input or output");

  const uint8_t *primary = NULL;
  size_t primary_len = 0;
  const uint8_t *uid = NULL;
  size_t uid_len = 0;
  for (size_t offset = 0; offset < packet_len;) {
    openpgp_packet_header_t header;
    asciichat_error_t rc = openpgp_parse_packet_header(
        packets + offset, packet_len - offset, &header);
    if (rc != ASCIICHAT_OK)
      return rc;
    if (header.header_len > packet_len - offset ||
        header.length > packet_len - offset - header.header_len)
      return SET_ERRNO(ERROR_CRYPTO_KEY, "Truncated OpenPGP metadata packet");
    const uint8_t *body = packets + offset + header.header_len;
    if (header.tag == OPENPGP_TAG_PUBLIC_KEY) {
      if (primary || header.length < 6 || header.length > UINT16_MAX ||
          body[0] != 4)
        return SET_ERRNO(ERROR_CRYPTO_KEY,
                         "Expected one OpenPGP version 4 certificate");
      primary = body;
      primary_len = header.length;
    } else if (header.tag == OPENPGP_TAG_USER_ID && primary && !uid) {
      uid = body;
      uid_len = header.length;
    }
    offset += header.header_len + header.length;
  }
  if (!primary)
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "OpenPGP certificate has no primary key packet");

  if (user_id) {
    if (!uid || !uid_len || memchr(uid, '\0', uid_len))
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "OpenPGP certificate has no usable user ID");
    if (uid_len >= user_id_capacity)
      return SET_ERRNO(ERROR_BUFFER,
                       "OpenPGP user ID does not fit the comment buffer");
    memcpy(user_id, uid, uid_len);
    user_id[uid_len] = '\0';
    if (!utf8_is_valid(user_id)) {
      user_id[0] = '\0';
      return SET_ERRNO(ERROR_CRYPTO_KEY, "OpenPGP user ID is not valid UTF-8");
    }
  }

  // Version 4 fingerprints hash the primary packet body with its RFC prefix.
  const uint8_t prefix[] = {0x99, (uint8_t)(primary_len >> 8),
                            (uint8_t)primary_len};
  SHA1_CTX hash;
  SHA1Init(&hash);
  SHA1Update(&hash, prefix, sizeof(prefix));
  SHA1Update(&hash, primary, (unsigned int)primary_len);
  SHA1Final(fingerprint, &hash);
  return ASCIICHAT_OK;
}

asciichat_error_t
openpgp_parse_armored_pubkey(const char *armored_text,
                             uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE]) {
  if (!ed25519_pk)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing OpenPGP public key output");
  uint8_t *binary_data = NULL;
  size_t binary_len = 0;
  defer(SAFE_FREE(binary_data));
  asciichat_error_t rc =
      openpgp_decode_public_armor(armored_text, &binary_data, &binary_len);
  return rc == ASCIICHAT_OK
             ? openpgp_parse_binary_pubkey(binary_data, binary_len, ed25519_pk)
             : rc;
}

// =============================================================================
// Secret Key Packet Parsing
// =============================================================================

asciichat_error_t
openpgp_parse_secret_key_packet(const uint8_t *packet_body, size_t body_len,
                                openpgp_secret_key_t *seckey) {
  if (!packet_body || !seckey || body_len < 6) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters for secret key packet parsing");
  }

  memset(seckey, 0, sizeof(openpgp_secret_key_t));

  size_t offset = 0;

  // Parse public key portion (same as public key packet)
  // Version (1 byte, must be 4)
  seckey->version = packet_body[offset++];
  if (seckey->version != 4) {
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Unsupported OpenPGP secret key version: %u (only version 4 supported)",
        seckey->version);
  }

  // Creation time (4 bytes, big-endian Unix timestamp)
  seckey->created = ((uint32_t)packet_body[offset] << 24) |
                    ((uint32_t)packet_body[offset + 1] << 16) |
                    ((uint32_t)packet_body[offset + 2] << 8) |
                    packet_body[offset + 3];
  offset += 4;

  // Algorithm (1 byte)
  seckey->algorithm = packet_body[offset++];

  log_debug("Secret key packet: version=%u, created=%u, algorithm=%u",
            seckey->version, seckey->created, seckey->algorithm);

  // Only support EdDSA (algorithm 22)
  if (seckey->algorithm != OPENPGP_ALGO_EDDSA) {
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Unsupported secret key algorithm: %u (only EdDSA/22 supported)",
        seckey->algorithm);
  }

  // EdDSA public key: OID + 0x40 prefix + 32 bytes of Ed25519 public key
  // Search for 0x40 prefix byte
  bool found_prefix = false;
  size_t pubkey_offset = 0;

  for (size_t i = offset; i < body_len - 32; i++) {
    if (packet_body[i] == 0x40) {
      pubkey_offset = i + 1;
      found_prefix = true;
      log_debug("Found Ed25519 public key prefix 0x40 at offset %zu", i);
      break;
    }
  }

  if (!found_prefix) {
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Ed25519 public key prefix (0x40) not found in secret key packet");
  }

  if (pubkey_offset + 32 > body_len) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Insufficient data for Ed25519 public "
                                       "key (need 32 bytes after 0x40 prefix)");
  }

  // Extract the 32-byte Ed25519 public key
  memcpy(seckey->pubkey, packet_body + pubkey_offset, ED25519_PUBLIC_KEY_SIZE);

  // Move offset past public key material
  offset = pubkey_offset + 32;

  // S2K usage byte (1 byte)
  // 0x00 = secret key is not encrypted
  // 0xFE or 0xFF = secret key is encrypted with S2K
  if (offset >= body_len) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Missing S2K usage byte in secret key packet");
  }

  uint8_t s2k_usage = packet_body[offset++];
  log_debug("S2K usage byte: 0x%02x", s2k_usage);

  if (s2k_usage != 0x00) {
    seckey->is_encrypted = true;
    log_debug("Detected encrypted secret key (S2K usage = 0x%02x)", s2k_usage);
    // Don't parse encrypted key material here - caller will need to decrypt
    // with gpg
    return ASCIICHAT_OK;
  }

  seckey->is_encrypted = false;

  // The Ed25519 secret scalar is encoded as an OpenPGP MPI (bit count followed
  // by bytes).
  if (offset + 2 > body_len) {
    return SET_ERRNO(ERROR_CRYPTO_KEY, "Missing Ed25519 secret-key MPI length");
  }
  uint16_t secret_bits = (uint16_t)(((uint16_t)packet_body[offset] << 8) |
                                    packet_body[offset + 1]);
  size_t secret_bytes = (secret_bits + 7u) / 8u;
  offset += 2;
  if (secret_bits == 0 || secret_bits > 256 ||
      secret_bytes > sizeof(seckey->seckey) ||
      offset + secret_bytes + 2 > body_len) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Invalid Ed25519 secret-key MPI length: %u bits",
                     secret_bits);
  }

  // Ed25519 private material is 32 bytes; left-pad shorter MPIs as specified by
  // OpenPGP.
  memcpy(seckey->seckey + sizeof(seckey->seckey) - secret_bytes,
         packet_body + offset, secret_bytes);

  log_debug("Extracted Ed25519 secret key");

  return ASCIICHAT_OK;
}

asciichat_error_t
openpgp_parse_binary_seckey(const uint8_t *data, size_t data_len,
                            uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE],
                            uint8_t ed25519_sk[ED25519_SEED_SIZE]) {
  if (!data || data_len == 0 || !ed25519_pk || !ed25519_sk) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Invalid parameters for binary OpenPGP secret-key parsing");
  }

  size_t offset = 0;
  while (offset < data_len) {
    openpgp_packet_header_t header;
    asciichat_error_t result =
        openpgp_parse_packet_header(data + offset, data_len - offset, &header);
    if (result != ASCIICHAT_OK)
      return result;
    if (header.header_len > data_len - offset ||
        header.length > data_len - offset - header.header_len) {
      return SET_ERRNO(ERROR_CRYPTO_KEY,
                       "Truncated OpenPGP packet in secret key");
    }
    if (header.tag == OPENPGP_TAG_SECRET_KEY) {
      openpgp_secret_key_t seckey;
      result = openpgp_parse_secret_key_packet(
          data + offset + header.header_len, header.length, &seckey);
      if (result == ASCIICHAT_OK) {
        if (seckey.is_encrypted) {
#ifdef EMSCRIPTEN_BUILD
          return SET_ERRNO(ERROR_NOT_SUPPORTED,
                           "Encrypted OpenPGP private keys are not supported "
                           "in the browser");
#else
          return openpgp_import_secret(data, data_len, ed25519_pk, ed25519_sk);
#endif
        }
        memcpy(ed25519_pk, seckey.pubkey, ED25519_PUBLIC_KEY_SIZE);
        memcpy(ed25519_sk, seckey.seckey, ED25519_SEED_SIZE);
        return ASCIICHAT_OK;
      }
    }
    offset += header.header_len + header.length;
  }
  return SET_ERRNO(ERROR_CRYPTO_KEY,
                   "No unencrypted Ed25519 secret key found in OpenPGP data");
}

asciichat_error_t
openpgp_parse_armored_seckey(const char *armored_text,
                             uint8_t ed25519_pk[ED25519_PUBLIC_KEY_SIZE],
                             uint8_t ed25519_sk[ED25519_SEED_SIZE]) {
  if (!armored_text || !ed25519_pk || !ed25519_sk) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid parameters for armored seckey parsing");
  }

  // Find the BEGIN marker (try both "PRIVATE KEY" and "SECRET KEY" formats)
  const char *begin =
      strstr(armored_text, "-----BEGIN PGP PRIVATE KEY BLOCK-----");
  if (!begin) {
    begin = strstr(armored_text, "-----BEGIN PGP SECRET KEY BLOCK-----");
  }
  if (!begin) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Missing PGP PRIVATE/SECRET KEY BLOCK BEGIN marker");
  }

  // Skip to the end of the BEGIN line
  const char *base64_start = strchr(begin, '\n');
  if (!base64_start) {
    return SET_ERRNO(
        ERROR_CRYPTO_KEY,
        "Invalid PGP armored format: no newline after BEGIN marker");
  }
  base64_start++; // Skip the newline

  // Find the END marker (try both formats)
  const char *end = strstr(base64_start, "-----END PGP PRIVATE KEY BLOCK-----");
  if (!end) {
    end = strstr(base64_start, "-----END PGP SECRET KEY BLOCK-----");
  }
  if (!end) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "Missing PGP PRIVATE/SECRET KEY BLOCK END marker");
  }

  // Find the checksum line (starts with '=') and exclude it
  const char *base64_end = end;
  const char *checksum = base64_end;
  while (checksum > base64_start && *checksum != '=') {
    checksum--;
  }
  if (*checksum == '=') {
    // Move back to before the checksum line
    while (checksum > base64_start &&
           (checksum[-1] == '\n' || checksum[-1] == '\r')) {
      checksum--;
    }
    base64_end = checksum;
  }

  size_t base64_len = (size_t)(base64_end - base64_start);

  log_debug("Extracting base64 data from PGP secret key armor (%zu bytes)",
            base64_len);

  // Decode base64 to binary OpenPGP packets
  uint8_t *binary_data;
  size_t binary_len;
  asciichat_error_t decode_result = openpgp_base64_decode(
      base64_start, base64_len, &binary_data, &binary_len);
  if (decode_result != ASCIICHAT_OK) {
    return decode_result;
  }

  defer({
    sodium_memzero(binary_data, binary_len);
    SAFE_FREE(binary_data);
  });

  // Parse OpenPGP packets to find the secret key packet (tag 5)
  size_t offset = 0;
  bool found_seckey = false;

  while (offset < binary_len) {
    openpgp_packet_header_t header;
    asciichat_error_t header_result = openpgp_parse_packet_header(
        binary_data + offset, binary_len - offset, &header);
    if (header_result != ASCIICHAT_OK) {
      return header_result;
    }

    log_debug("Packet at offset %zu: tag=%u, length=%zu", offset, header.tag,
              header.length);

    // Check if this is a secret key packet (tag 5)
    if (header.tag == OPENPGP_TAG_SECRET_KEY) {
      openpgp_secret_key_t seckey;
      asciichat_error_t parse_result = openpgp_parse_secret_key_packet(
          binary_data + offset + header.header_len, header.length, &seckey);

      if (parse_result == ASCIICHAT_OK) {
        // Check if key is encrypted
        if (seckey.is_encrypted) {
#ifdef EMSCRIPTEN_BUILD
          return SET_ERRNO(ERROR_NOT_SUPPORTED,
                           "Encrypted OpenPGP private keys are not supported "
                           "in the browser; use an unencrypted key");
#else
          return openpgp_import_secret(binary_data, binary_len, ed25519_pk,
                                       ed25519_sk);
#endif
        }

        // Unencrypted key - extract directly
        memcpy(ed25519_pk, seckey.pubkey, ED25519_PUBLIC_KEY_SIZE);
        memcpy(ed25519_sk, seckey.seckey, ED25519_SEED_SIZE);
        found_seckey = true;
        log_debug(
            "Extracted Ed25519 keypair from OpenPGP armored secret key block");
        break;
      } else {
        // Not an Ed25519 key, try next packet
        log_debug("Skipping non-Ed25519 secret key packet");
      }
    }

    // Move to next packet
    offset += header.header_len + header.length;
  }

  if (!found_seckey) {
    return SET_ERRNO(ERROR_CRYPTO_KEY,
                     "No Ed25519 secret key found in PGP armored block");
  }

  return ASCIICHAT_OK;
}

/** @} */
