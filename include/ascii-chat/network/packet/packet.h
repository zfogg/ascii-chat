/**
 * @file
 * @ingroup packet_types network
 */

/**
 * @brief Packet protocol implementation with encryption and compression support
 * @addtogroup network
 * @{
 *
 * This module provides comprehensive packet protocol implementation including
 * packet verification, CRC validation, protocol compliance checking, encryption
 * support, and compression integration. It serves as the core network protocol
 * layer for ascii-chat's communication system.
 *
 * CORE RESPONSIBILITIES:
 * ======================
 * 1. Packet header validation and CRC32 checksum verification
 * 2. Secure packet transmission with encryption support
 * 3. Secure packet reception with decryption and validation
 * 4. Protocol compliance checking and error handling
 * 5. Integration with cryptographic and compression subsystems
 *
 * ARCHITECTURAL OVERVIEW:
 * =======================
 *
 * PACKET STRUCTURE:
 * - Header: Magic number, type, length, CRC32, client ID
 * - Payload: Variable-length data (may be encrypted/compressed)
 * - Validation: CRC32 checksum for integrity verification
 *
 * ENCRYPTION INTEGRATION:
 * - Automatic encryption/decryption when crypto context provided
 * - Handshake packets always sent unencrypted (plaintext)
 * - Session packets encrypted after handshake completion
 * - Encryption policy enforcement (require/optional encryption)
 *
 * COMPRESSION INTEGRATION:
 * - Automatic compression for large packets (frames, audio)
 * - Compression threshold-based decision making
 * - Decompression on receive path
 *
 * PROTOCOL VALIDATION:
 * - Magic number validation to detect corruption
 * - CRC32 checksum verification for integrity
 * - Packet size validation to prevent attacks
 * - Type validation for protocol compliance
 *
 * INTEGRATION WITH OTHER MODULES:
 * ===============================
 * - crypto/crypto.h: Encryption/decryption operations
 * - compression.h: Compression/decompression support
 * - network/network.h: Socket I/O operations
 *
 * PERFORMANCE CHARACTERISTICS:
 * ============================
 * - Zero-copy operation when possible
 * - Automatic memory management for packet buffers
 * - Efficient CRC32 validation (hardware-accelerated when available)
 * - Compression reduces bandwidth for large frames
 *
 * @note All packet functions handle encryption automatically when crypto
 *       context is provided. Plaintext packets are used for handshake.
 *
 * @note Compression is automatically applied to large packets (frames,
 *       audio batches) based on size thresholds.
 *
 * @warning Packet buffers are allocated by receive functions and must be
 *          freed by caller using the allocated_buffer pointer.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date September 2025
 * @version 2.0 (Post-Modularization)
 */

#pragma once

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define NETWORK_PACKET_TERM_TYPE_BUFFER_SIZE 32
#define NETWORK_PACKET_COLORTERM_BUFFER_SIZE 32
#define NETWORK_PACKET_PALETTE_CUSTOM_BUFFER_SIZE 64

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define ACIP_OPUS_BATCH_HEADER_SIZE 16

#include "../../crypto/crypto.h"
#include "../../log/log.h"
#include "../../media/codecs.h"
#include "../../util/magic.h"
#include <libplatform/compiler.h>
#include <libplatform/socket.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>

// Pack network protocol structures tightly for wire format
#ifdef _WIN32
#pragma pack(push, 1)
#endif

/**
 * @brief Announces the key-exchange, authentication, and cipher algorithms an
 * endpoint is willing to use. The supported-algorithm fields are capability
 * bitmasks or lists, while the preferred values guide selection; the receiver
 * uses this packet to build the later crypto-parameters message rather than
 * keeping it as session state.
 * @brief Fixed prefix shared by every ACIP packet on the wire
 * @brief The first ACIP negotiation packet exchanged by two peers. Its protocol
 * version and revision fields establish wire compatibility, while the
 * encryption, compression, and feature flags tell the receiver which later
 * packet paths are safe to use. It is assembled for transmission and parsed
 * into host-sized values on receipt.
 * @brief Terminal size update packet
 * @brief When code needs to work with server state packet, it keeps
 * `connected_client_count`, `active_client_count` here instead of scattering it
 * across globals. Initialization establishes the handles and sizes; teardown
 * must release any allocation, lock, thread, or callback context recorded in
 * those fields.
 * @brief For stream header, this is the live record that ties `client_id`,
 * `stream_type`, `timestamp` together. The owning code creates it, updates it
 * while work is active, and releases its handles and pointed-to storage before
 * freeing the record.
 * @brief The ACIP packet sent when a terminal announces what it can render.
 * `capabilities` and `color_level` describe feature support, while `width`,
 * `height`, and `render_mode` let the peer choose a compatible output format.
 * The packed fields are serialized directly; do not treat this as a long-lived
 * heap object.
 * @name Network Protocol Constants
 * @{
 * @ingroup packet_types
 */

/**
 * @brief Large packet size threshold (100KB)
 *
 * Packets larger than this threshold are considered "large" and may
 * receive extended timeouts or compression treatment.
 *
 * @ingroup packet_types
 */
#define LARGE_PACKET_THRESHOLD (100 * 1024)

/**
 * @brief Maximum packet size (5MB)
 *
 * Absolute maximum size for any packet. Packets larger than this
 * are rejected to prevent memory exhaustion attacks.
 *
 * @ingroup packet_types
 */
#define MAX_PACKET_SIZE ((size_t)5 * 1024 * 1024)

/**
 * @brief Maximum error message length (512 bytes)
 *
 * Error packets include a message payload. This defines the maximum number of
 * bytes allowed in the message portion to prevent excessive allocations and
 * potential abuse.
 */
#define MAX_ERROR_MESSAGE_LENGTH 4096

/**
 * @brief Maximum remote log message length (512 bytes)
 *
 * Remote logging packets mirror the error packet structure but are intended for
 * diagnostic log forwarding between client and server. Limiting the payload
 * size keeps allocations predictable and prevents log flooding over the
 * network.
 */
#define MAX_REMOTE_LOG_MESSAGE_LENGTH 512

/** @} */

/**
 * @name Timeout Configuration Constants
 * @{
 * @ingroup packet_types
 *
 * Timeout constants for handling packets of different sizes.
 * Large packets require extended timeouts for successful transmission.
 */

/**
 * @brief Base send timeout in nanoseconds (5 seconds)
 *
 * Default timeout for sending packets. Used as base value for
 * calculating timeouts for large packets.
 *
 * @ingroup packet_types
 */
#define BASE_SEND_TIMEOUT (5LL * NS_PER_SEC_INT)

/**
 * @brief Extra timeout per MB for large packets (0.8 seconds per MB)
 *
 * Additional timeout added per MB for large packets to prevent
 * premature timeout failures.
 *
 * @ingroup packet_types
 */
#define LARGE_PACKET_EXTRA_TIMEOUT_PER_MB (800LL * NS_PER_MS_INT)

/**
 * @brief Minimum client timeout in nanoseconds (10 seconds)
 *
 * Minimum timeout value for client operations. Set to server timeout
 * plus buffer for reliable operation.
 *
 * @ingroup packet_types
 */
#define MIN_CLIENT_TIMEOUT (10LL * NS_PER_SEC_INT)

/**
 * @brief Maximum client timeout in nanoseconds (60 seconds)
 *
 * Maximum timeout value for client operations. Prevents excessively
 * long waits for dead connections.
 *
 * @ingroup packet_types
 */
#define MAX_CLIENT_TIMEOUT (60LL * NS_PER_SEC_INT)

/** @} */

/**
 * @name Audio Batching Constants
 * @{
 * @ingroup packet_types
 *
 * Audio batching configuration for efficient audio transmission.
 * Batched audio reduces packet overhead and improves bandwidth usage.
 */

/**
 * @brief Number of audio chunks per batch (4 chunks)
 *
 * Number of audio chunks aggregated into a single batch packet
 * for efficiency.
 *
 * @ingroup packet_types
 */
#define AUDIO_BATCH_COUNT 32

/**
 * @brief Total samples in audio batch (8192 samples)
 *
 * Total audio samples across all chunks in a batch. At 44.1kHz,
 * this equals ~185.8ms of audio.
 *
 * @ingroup packet_types
 */
#define AUDIO_BATCH_SAMPLES (AUDIO_SAMPLES_PER_PACKET * AUDIO_BATCH_COUNT)

/**
 * @brief Audio batch duration in milliseconds (~186ms)
 *
 * Approximate duration of audio batch at 44.1kHz sample rate.
 *
 * @ingroup packet_types
 */
#define AUDIO_BATCH_MS 186

/**
 * @brief Samples per audio packet (256 samples)
 *
 * Number of audio samples in a single audio packet. Smaller packets
 * provide lower latency at the cost of increased packet overhead.
 *
 * @ingroup packet_types
 */
#define AUDIO_SAMPLES_PER_PACKET 256

/** @} */

/**
 * @name Protocol Constants
 * @{
 * @ingroup packet_types
 */

/**
 * @brief Packet magic number (alias for MAGIC_PACKET_VALID)
 *
 * Magic number used in packet headers for packet validation.
 * Defined once in util/magic.h (0xA5C11C4A1 = "ASCIICHAT" in hex)
 * and imported here for use in packet validation.
 *
 * @see MAGIC_PACKET_VALID
 * @ingroup packet_types
 */
#define PACKET_MAGIC MAGIC_PACKET_VALID

/** @} */

/**
 * @brief Network protocol packet type enumeration
 *
 * Defines all packet types used in the ascii-chat network protocol.
 * Packet types are organized by priority: protocol negotiation, then all
 * cryptographic operations, then media, control, audio, and messages.
 *
 * PACKET CATEGORIES (with expansion room):
 * - 1: Protocol negotiation
 * - 2-1001: Cryptographic operations (1000 space reserved)
 *   - 2: Client hello (expansion room: 3-101)
 *   - 102-201: Handshake/exchange (expansion room: 113-201)
 *   - 202-301: Rekeying (expansion room: 205-301)
 * - 1002-2001: Message packets (1000 space reserved)
 * - 2002-3001: Media frame packets (1000 space reserved)
 * - 3002-4001: Audio packets (1000 space reserved)
 * - 4002-5001: Control/state packets (1000 space reserved)
 * - 6001+: Discovery/ACIP protocol
 *
 * @note Crypto handshake packets (2-12) and rekey packets (14-16) are
 *       ALWAYS sent unencrypted. Use packet_is_handshake_type() to check.
 *
 * @note PACKET_TYPE_ENCRYPTED (13) is used for encrypted session packets
 *       after handshake completion.
 *
 * @ingroup packet_types
 */
typedef enum {
  /** @brief Protocol version and capabilities negotiation */
  PACKET_TYPE_PROTOCOL_VERSION = 1,

  // ============================================================================
  // Cryptographic Operations (Types 1000-1999)
  // ============================================================================

  // ============================================================================
  // Cryptographic Client Hello (Types 1000-1099)
  // ============================================================================

  /** @brief Client -> Server: Expected server key fingerprint for multi-key
     selection (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_CLIENT_HELLO = 1000,

  // ============================================================================
  // Cryptographic Handshake (Types 1100-1199)
  // ============================================================================
  // ALWAYS UNENCRYPTED (except ENCRYPTED which wraps encrypted data)

  /** @brief Client -> Server: Supported crypto algorithms (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_CAPABILITIES = 1100,
  /** @brief Server -> Client: Chosen algorithms + data sizes (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_PARAMETERS = 1101,
  /** @brief Server -> Client: {server_pubkey[32]} (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_KEY_EXCHANGE_INIT = 1102,
  /** @brief Client -> Server: {client_pubkey[32]} (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_KEY_EXCHANGE_RESP = 1103,
  /** @brief Server -> Client: {nonce[32]} (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_AUTH_CHALLENGE = 1104,
  /** @brief Client -> Server: {HMAC[32]} (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_AUTH_RESPONSE = 1105,
  /** @brief Server -> Client: "authentication failed" (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_AUTH_FAILED = 1106,
  /** @brief Server -> Client: {HMAC[32]} server proves knowledge (UNENCRYPTED)
   */
  PACKET_TYPE_CRYPTO_SERVER_AUTH_RESP = 1107,
  /** @brief Server -> Client: "encryption ready" (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_HANDSHAKE_COMPLETE = 1108,
  /** @brief Client -> Server: "I want to proceed without encryption"
     (UNENCRYPTED) */
  PACKET_TYPE_CRYPTO_NO_ENCRYPTION = 1109,
  /** @brief Internal authenticated readiness barrier for ACIP over QUIC */
  PACKET_TYPE_QUIC_READY = 1110,
  /** @brief Internal authenticated request for a QUIC encoded-video keyframe */
  PACKET_TYPE_QUIC_KEYFRAME_REQUEST = 1111,
  PACKET_TYPE_CRYPTO_EPOCH_MARKER = 1112,
  PACKET_TYPE_CRYPTO_REKEY_NEEDED = 1113,
  PACKET_TYPE_CRYPTO_EPOCH_ACK = 1114,

  // ============================================================================
  // Cryptographic Rekeying (Types 1200-1299)
  // ============================================================================
  // ALWAYS UNENCRYPTED during rekey phase

  /** @brief Encrypted packet (after handshake completion) */
  PACKET_TYPE_ENCRYPTED = 1200,
  /** @brief Initiator -> Responder: {new_ephemeral_pk[32]} (UNENCRYPTED during
     rekey) */
  PACKET_TYPE_CRYPTO_REKEY_REQUEST = 1201,
  /** @brief Responder -> Initiator: {new_ephemeral_pk[32]} (UNENCRYPTED during
     rekey) */
  PACKET_TYPE_CRYPTO_REKEY_RESPONSE = 1202,
  /** @brief Initiator -> Responder: Empty (encrypted with NEW key, but still
     handshake) */
  PACKET_TYPE_CRYPTO_REKEY_COMPLETE = 1203,

  // ============================================================================
  // Message Packets (Types 2000-2999)
  // ============================================================================

  /** @brief Terminal size message */
  PACKET_TYPE_SIZE_MESSAGE = 2000,
  /** @brief Audio message */
  PACKET_TYPE_AUDIO_MESSAGE = 2001,
  /** @brief Text message */
  PACKET_TYPE_TEXT_MESSAGE = 2002,
  /** @brief Error packet with asciichat_error_t code and human-readable message
   */
  PACKET_TYPE_ERROR_MESSAGE = 2003,
  /** @brief Bidirectional remote logging packet */
  PACKET_TYPE_REMOTE_LOG = 2004,

  // ============================================================================
  // Media Frames (Types 3000-3999)
  // ============================================================================

  /** @brief Complete ASCII frame with all metadata */
  PACKET_TYPE_ASCII_FRAME = 3000,
  /** @brief Complete RGB image with dimensions */
  PACKET_TYPE_IMAGE_FRAME = 3001,
  /** @brief H.265-encoded frame from client (HEVC/H.265 codec) */
  PACKET_TYPE_IMAGE_FRAME_H265 = 3002,
  /** H.264 Annex B access unit: flags:u8, width:u16be, height:u16be, data. */
  PACKET_TYPE_IMAGE_FRAME_H264 = 3003,

  // ============================================================================
  // Audio Packets (Types 4000-4999)
  // ============================================================================

  /** @brief Batched audio packets for efficiency */
  PACKET_TYPE_AUDIO_BATCH = 4000,
  /** @brief Batched Opus-encoded audio frames */
  PACKET_TYPE_AUDIO_OPUS_BATCH = 4001,

  // ============================================================================
  // Control/State Packets (Types 5000-5999)
  // ============================================================================

  /** @brief Client reports terminal capabilities */
  PACKET_TYPE_CLIENT_CAPABILITIES = 5000,
  /** @brief Keepalive ping packet */
  PACKET_TYPE_PING = 5001,
  /** @brief Keepalive pong response */
  PACKET_TYPE_PONG = 5002,
  /** @brief Client announces capability to send media */
  PACKET_TYPE_CLIENT_JOIN = 5003,
  /** @brief Clean disconnect notification */
  PACKET_TYPE_CLIENT_LEAVE = 5004,
  /** @brief Client requests to start sending video/audio */
  PACKET_TYPE_STREAM_START = 5005,
  /** @brief Client stops sending media */
  PACKET_TYPE_STREAM_STOP = 5006,
  /** @brief Server tells client to clear console */
  PACKET_TYPE_CLEAR_CONSOLE = 5007,
  /** @brief Server sends current state to clients */
  PACKET_TYPE_SERVER_STATE = 5008,
  /** @brief Server advises a sender of the required upload sampling size */
  PACKET_TYPE_VIDEO_UPLOAD_TARGET = 5009,
  /** Geometry for the immediately following ASCII frame. */
  PACKET_TYPE_RENDER_DIMENSIONS = 5010,

  // ============================================================================
  // Discovery Service Protocol (ACDS) (Types 6000+)
  // ============================================================================
  // ACIP packets use range 6000+ for discovery mode operations
  // See network/acip/protocol.h for protocol overview and utility functions
  // See network/acip/acds.h for ACDS message structures and detailed
  // documentation

  /** @brief Create new session (Client -> Discovery Server) */
  PACKET_TYPE_ACIP_SESSION_CREATE = 6000,
  /** @brief Session created response (Discovery Server -> Client) */
  PACKET_TYPE_ACIP_SESSION_CREATED = 6001,
  /** @brief Lookup session by string (Client -> Discovery Server) */
  PACKET_TYPE_ACIP_SESSION_LOOKUP = 6002,
  /** @brief Session info response (Discovery Server -> Client) */
  PACKET_TYPE_ACIP_SESSION_INFO = 6003,
  /** @brief Join existing session (Client -> Discovery Server) */
  PACKET_TYPE_ACIP_SESSION_JOIN = 6004,
  /** @brief Session joined response (Discovery Server -> Client) */
  PACKET_TYPE_ACIP_SESSION_JOINED = 6005,
  /** @brief Leave session (Client -> Discovery Server) */
  PACKET_TYPE_ACIP_SESSION_LEAVE = 6006,
  /** @brief End session (Host -> Discovery Server) */
  PACKET_TYPE_ACIP_SESSION_END = 6007,
  /** @brief Reconnect to session (Client -> Discovery Server) */
  PACKET_TYPE_ACIP_SESSION_RECONNECT = 6008,

  /** @brief WebRTC SDP offer/answer (bidirectional) */
  PACKET_TYPE_ACIP_WEBRTC_SDP = 6009,
  /** @brief WebRTC ICE candidate (bidirectional) */
  PACKET_TYPE_ACIP_WEBRTC_ICE = 6010,

  /** @brief Reserve session string (Client -> Discovery Server) */
  PACKET_TYPE_ACIP_STRING_RESERVE = 6020,
  /** @brief String reserved response (Discovery Server -> Client) */
  PACKET_TYPE_ACIP_STRING_RESERVED = 6021,
  /** @brief Renew string reservation (Client -> Discovery Server) */
  PACKET_TYPE_ACIP_STRING_RENEW = 6022,
  /** @brief Release string reservation (Client -> Discovery Server) */
  PACKET_TYPE_ACIP_STRING_RELEASE = 6023,

  // ============================================================================
  // Ring Consensus Protocol (6050-6051)
  // ============================================================================
  // Used for proactive future host election every 5 minutes

  /** @brief Participant list with ring order (ACDS -> Participants) */
  PACKET_TYPE_ACIP_PARTICIPANT_LIST = 6050,
  /** @brief Ring collect request (Participant -> Next Participant) */
  PACKET_TYPE_ACIP_RING_COLLECT = 6051,

  // ============================================================================
  // Host Negotiation & Migration Protocol (6060-6069)
  // ============================================================================
  // Used by discovery mode for dynamic host selection and failover

  /** @brief NETWORK_QUALITY exchange (unified packet for all quality metrics)
   */
  PACKET_TYPE_ACIP_NETWORK_QUALITY = 6060,
  /** @brief Host announcement (Participant -> ACDS, "I won negotiation") */
  PACKET_TYPE_ACIP_HOST_ANNOUNCEMENT = 6061,
  /** @brief Host designated (ACDS -> All Participants) */
  PACKET_TYPE_ACIP_HOST_DESIGNATED = 6062,
  /** @brief Settings sync (Initiator -> Host -> All Participants) */
  PACKET_TYPE_ACIP_SETTINGS_SYNC = 6063,
  /** @brief Settings acknowledgment (Participant -> Initiator) */
  PACKET_TYPE_ACIP_SETTINGS_ACK = 6064,
  /** @brief Host lost notification - lightweight (Participant -> ACDS) */
  PACKET_TYPE_ACIP_HOST_LOST = 6065,
  /** @brief Future host elected announcement (Quorum Leader -> ACDS -> All
     Participants) */
  PACKET_TYPE_ACIP_FUTURE_HOST_ELECTED = 6066,
  /** @brief Participant joined notification (ACDS -> Existing Participants) */
  PACKET_TYPE_ACIP_PARTICIPANT_JOINED = 6067,
  /** @brief Participant left notification (ACDS -> Remaining Participants) */
  PACKET_TYPE_ACIP_PARTICIPANT_LEFT = 6068,

  // ============================================================================
  // Bandwidth Testing (6070-6071)
  // ============================================================================
  // Used for measuring network bandwidth during NAT quality detection

  /** @brief Bandwidth test request (Client -> ACDS) */
  PACKET_TYPE_ACIP_BANDWIDTH_TEST = 6070,
  /** @brief Bandwidth test results (ACDS -> Client) */
  PACKET_TYPE_ACIP_BANDWIDTH_RESULT = 6071,

  /** @brief Broadcast acknowledgment for reliable delivery */
  PACKET_TYPE_ACIP_BROADCAST_ACK = 6075,

  // ============================================================================
  // Ring Consensus Protocol (6100-6104)
  // ============================================================================
  // Used for collecting statistics and coordinating ring-based consensus

  /** @brief Ring member list announcement (ACDS -> All Participants) */
  PACKET_TYPE_RING_MEMBERS = 6100,
  /** @brief Start statistics collection phase (Coordinator -> All Participants)
   */
  PACKET_TYPE_STATS_COLLECTION_START = 6101,
  /** @brief Statistics update during collection phase (Participant -> Next
     Participant) */
  PACKET_TYPE_STATS_UPDATE = 6102,
  /** @brief Final election result (Quorum Leader -> All Participants) */
  PACKET_TYPE_RING_ELECTION_RESULT = 6103,
  /** @brief Acknowledgment of statistics update (Participant -> Sender) */
  PACKET_TYPE_STATS_ACK = 6104,

  // ============================================================================
  // Discovery Service Keepalive (6190-6199)
  // ============================================================================

  /** @brief Discovery server ping (keepalive) */
  PACKET_TYPE_ACIP_DISCOVERY_PING = 6190,
  /** @brief Generic error response (Discovery Server -> Client) */
  PACKET_TYPE_ACIP_ERROR = 6199
} packet_type_t;

/**
 * @brief Determine if packet type is a handshake packet (must NEVER be
 * encrypted)
 * @param type Packet type to check
 * @return true if packet is a handshake/rekey packet, false otherwise
 *
 * Identifies handshake packets that must be sent unencrypted. This includes:
 * - Initial crypto handshake packets (types 14-23)
 * - Session rekeying packets (types 25-27)
 *
 * Important Handling:
 * - Handshake packets are always sent in plaintext
 * - This includes all crypto negotiation packets
 * - PACKET_TYPE_ENCRYPTED (24) is NOT a handshake packet
 * - PACKET_TYPE_CRYPTO_REKEY_COMPLETE (27) is encrypted with NEW key,
 *   but still considered handshake for routing purposes
 *
 * @note This function should be used BEFORE encryption to prevent
 *       accidentally encrypting handshake packets.
 *
 * @note Packet handling logic must account for REKEY_COMPLETE being
 *       encrypted with NEW key rather than current session key.
 *
 * @warning Encrypting handshake packets will break the crypto handshake.
 *
 * @ingroup packet_types
 */
static inline bool packet_is_handshake_type(packet_type_t type) {
  // Client hello for multi-key selection (type 1000)
  if (type == PACKET_TYPE_CRYPTO_CLIENT_HELLO) {
    return true;
  }
  // Crypto handshake packets (1100-1109)
  if (type >= PACKET_TYPE_CRYPTO_CAPABILITIES &&
      type <= PACKET_TYPE_CRYPTO_NO_ENCRYPTION) {
    return true;
  }
  // Crypto rekey packets (1201-1203)
  if (type >= PACKET_TYPE_CRYPTO_REKEY_REQUEST &&
      type <= PACKET_TYPE_CRYPTO_REKEY_COMPLETE) {
    return true;
  }
  return false;
}

/** Initial negotiation stays plaintext; rotation is authenticated session
 * traffic. */
static inline bool packet_is_initial_handshake_type(packet_type_t type) {
  return packet_is_handshake_type(type) &&
         !(type >= PACKET_TYPE_CRYPTO_REKEY_REQUEST &&
           type <= PACKET_TYPE_CRYPTO_REKEY_COMPLETE);
}

/**
 * @brief Check if packet type contains already-compressed data
 *
 * Returns true for packet types that contain pre-compressed data that should
 * NOT be compressed again (double-compression is wasteful and
 * counterproductive).
 *
 * Currently includes:
 * - PACKET_TYPE_AUDIO_OPUS_BATCH (33): Batched Opus-encoded audio (already
 * compressed)
 *
 * @param type Packet type to check
 * @return true if packet contains pre-compressed data, false otherwise
 *
 * @note Opus codec compresses audio from ~3528 bytes (20ms raw) to ~30-100
 * bytes. Attempting to compress this further with zstd provides no benefit and
 *       wastes CPU cycles.
 *
 * @ingroup packet_types
 */
static inline bool packet_is_precompressed(packet_type_t type) {
  // Opus audio packets are already compressed by Opus codec
  return (type == PACKET_TYPE_AUDIO_OPUS_BATCH);
}

/**
 * @brief Fixed prefix shared by every ACIP packet on the wire
 *
 * Standard header for all network packets. Contains magic number for
 * validation, packet type, payload length, CRC32 checksum, and client ID.
 *
 * PACKET HEADER FIELDS:
 * - magic: PACKET_MAGIC constant for packet detection/validation
 * - type: Packet type enumeration (packet_type_t)
 * - length: Payload data length in bytes (0 for header-only packets)
 * - crc32: CRC32 checksum of payload data (0 if length == 0)
 * - client_id: Client identifier (0 = server, >0 = client ID)
 *
 * @note Structure is packed for wire format compatibility (no padding).
 *
 * @note Magic number must be PACKET_MAGIC or packet is considered invalid.
 *
 * @note CRC32 is computed over payload data, not including header.
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Magic number (PACKET_MAGIC = 0xA5C11C4A1 "ASCIICHAT" in hex) for
   * packet validation */
  uint64_t magic;
  /** @brief Packet type (packet_type_t enumeration) */
  uint16_t type;
  /** @brief Payload data length in bytes (0 for header-only packets) */
  uint32_t length;
  /** @brief CRC32 checksum of payload data (0 if length == 0) */
  uint32_t crc32;
  /** @brief Client ID (0 = server, >0 = client identifier) */
  uint32_t client_id;
} /** @cond */
PACKED_ATTR /** @endcond */ packet_header_t;

/** Shared ACIP wire codec. Headers are returned in network byte order. */
/** Build the canonical v3 encrypted envelope header that is authenticated as AAD. */
packet_header_t packet_encrypted_header(size_t length);

asciichat_error_t packet_header_build(packet_header_t *header,
                                      packet_type_t type,
                                      const socket_buffer_t *payload,
                                      size_t count, uint32_t client_id);
asciichat_error_t packet_encode(packet_type_t type, const void *payload,
                                size_t length, uint32_t client_id, void *output,
                                size_t capacity, size_t *written);
/** Validate exactly one complete packet, including the empty-payload checksum.
 * A zero limit uses MAX_PACKET_SIZE. The optional header output is a copy. */
asciichat_error_t packet_validate(const void *packet, size_t length,
                                  size_t limit, packet_header_t *header);

/**
 * @name Multi-User Protocol Constants
 * @{
 * @ingroup packet_types
 */

/**
 * @brief Default display name for clients without a custom name
 *
 * Used when a client connects without specifying a display name.
 *
 * @ingroup packet_types
 */
#define ASCIICHAT_DEFAULT_DISPLAY_NAME "AsciiChatter"

/** @} */

/**
 * @brief Terminal size update packet
 *
 * Packet structure for notifying server/client of terminal dimension changes.
 * Used when terminal is resized to update rendering dimensions.
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Terminal width in characters */
  uint32_t width;
  /** @brief Terminal height in characters */
  uint32_t height;
} /** @cond */
PACKED_ATTR /** @endcond */ size_packet_t;

/**
 * @brief Client information packet structure
 *
 * Contains client identification and capability information.
 * Used in multi-user protocol for client join/leave notifications.
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Unique client identifier (1-9, 0 = server) */
  uint32_t client_id;
  /** @brief User display name (null-terminated, max MAX_DISPLAY_NAME_LEN bytes)
   */
  char display_name[MAX_DISPLAY_NAME_LEN];
  /** @brief Client capabilities bitmask (CLIENT_CAP_VIDEO | CLIENT_CAP_AUDIO |
   * CLIENT_CAP_COLOR | CLIENT_CAP_STRETCH)
   */
  uint32_t capabilities;
} /** @cond */
PACKED_ATTR /** @endcond */ client_info_packet_t;

/**
 * @brief Stream header packet structure
 *
 * Header prepended to media streams (video/audio) to identify source client
 * and stream characteristics. Used when multiple clients are streaming.
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Client ID that this stream originates from (1-9) */
  uint32_t client_id;
  /** @brief Stream type bitmask (STREAM_TYPE_VIDEO | STREAM_TYPE_AUDIO) */
  uint32_t stream_type;
  /** @brief Timestamp when frame/audio was captured (milliseconds since epoch)
   */
  uint32_t timestamp;
} /** @cond */
PACKED_ATTR /** @endcond */ stream_header_t;

/**
 * @brief Snapshot of the clients currently known to the server
 *
 * `client_count` says how many entries in `clients` are valid. The server
 * sends this fixed-size packet when membership changes so each recipient can
 * rebuild its participant list; unused array slots are ignored.
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Number of clients in the list (0 to MAX_CLIENTS) */
  uint32_t client_count;
  /** @brief Array of client information structures */
  client_info_packet_t clients[MAX_CLIENTS];
} /** @cond */
PACKED_ATTR /** @endcond */ client_list_packet_t;

/**
 * @brief Server state packet structure
 *
 * Server broadcasts current connection state to all clients.
 * Sent when client count or active stream count changes.
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Total number of currently connected clients */
  uint32_t connected_client_count;
  /** @brief Number of clients actively sending video/audio streams */
  uint32_t active_client_count;
  /** @brief Network-order VIDEO_CODEC_CAP_* receive mask. Raw video support is
   * required. */
  uint32_t video_decode_capabilities;
  /** @brief Reserved fields for future use (must be zero) */
  uint32_t reserved[5];
} /** @cond */
PACKED_ATTR /** @endcond */ server_state_packet_t;

/**
 * @brief Error packet structure carrying error code and textual description
 *
 * Error packets allow either side of the connection to report a specific
 * `asciichat_error_t` along with a human-readable message describing the
 * failure. The message payload follows the structure in the packet and is not
 * guaranteed to be null-terminated on the wire. Consumers should rely on the
 * `message_length` field when copying. Error packets may be transmitted in
 * plaintext before the crypto handshake completes (and whenever encryption is
 * disabled), but MUST be encrypted once a session key is active.
 */
typedef struct {
  /** @brief Error code from asciichat_error_t enumeration */
  uint32_t error_code;
  /** @brief Length of message payload in bytes (0-512) */
  uint32_t message_length;
} /** @cond */
PACKED_ATTR /** @endcond */ error_packet_t;

/** @brief Remote log packet flag definitions */
#define REMOTE_LOG_FLAG_TRUNCATED                                              \
  0x0001U /**< @brief Message payload was truncated to fit the maximum length  \
           */

/**
 * @brief Remote log packet structure carrying log level and message text
 */
typedef struct {
  /** @brief Log level associated with the message (log_level_t cast to uint8_t)
   */
  uint8_t log_level;
  /** @brief Direction hint so receivers can annotate origin */
  uint8_t direction;
  /** @brief Additional flags (REMOTE_LOG_FLAG_*) */
  uint16_t flags;
  /** @brief Message payload length in bytes (0-512) */
  uint32_t message_length;
} /** @cond */
PACKED_ATTR /** @endcond */ remote_log_packet_t;

/**
 * @brief Authentication failure reason flags
 *
 * Bitmask enumeration for authentication failure reasons.
 * Multiple flags can be combined to indicate multiple failure causes.
 *
 * @ingroup packet_types
 */
typedef enum {
  /** @brief Server requires password but client didn't provide one */
  AUTH_FAIL_PASSWORD_REQUIRED = 0x01,
  /** @brief Password verification failed (incorrect password) */
  AUTH_FAIL_PASSWORD_INCORRECT = 0x02,
  /** @brief Server requires client key but client didn't provide one */
  AUTH_FAIL_CLIENT_KEY_REQUIRED = 0x04,
  /** @brief Client key not in whitelist (access denied) */
  AUTH_FAIL_CLIENT_KEY_REJECTED = 0x08,
  /** @brief Client signature verification failed (invalid signature) */
  AUTH_FAIL_SIGNATURE_INVALID = 0x10
} auth_failure_reason_t;

/**
 * @brief Authentication failure packet structure
 *
 * Sent by server to client when authentication fails during crypto handshake.
 * Contains reason flags explaining why authentication was rejected.
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Bitmask of auth_failure_reason_t values indicating failure causes
   */
  uint8_t reason_flags;
  /** @brief Reserved bytes for future use (must be zero) */
  uint8_t reserved[7];
} /** @cond */
PACKED_ATTR /** @endcond */ auth_failure_packet_t;

/**
 * @name Protocol Negotiation Constants
 * @{
 * @ingroup packet_types
 */

/**
 * @brief Feature flags for protocol_version_packet_t
 *
 * Bitmask values for optional protocol features.
 * Used in protocol negotiation to enable advanced capabilities.
 */
#define FEATURE_RLE_ENCODING 0x01 /**< @brief Run-length encoding support */
#define FEATURE_DELTA_FRAMES 0x02 /**< @brief Delta frame encoding (future) */
#define PROTOCOL_FEATURE_RECOVERABLE_ERRORS                                    \
  0x04 /**< Peer accepts nonfatal audio error notifications */
#define PROTOCOL_FEATURE_IDENTITY_SET                                          \
  0x08 /**< CLIENT_HELLO accepts a bounded set of pinned Ed25519 keys */

/** @} */

/**
 * @brief Protocol version negotiation packet structure (Packet Type 1)
 *
 * Initial handshake packet sent by both client and server to negotiate
 * protocol capabilities, version, compression, and optional features.
 *
 * @note This is the first packet exchanged in every connection.
 * @note Structure is 16 bytes total (packed).
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Major protocol version (must match for compatibility) */
  uint16_t protocol_version;
  /** @brief Minor protocol revision (server can be newer) */
  uint16_t protocol_revision;
  /** @brief Patch protocol revision */
  uint16_t protocol_patch;
  /** @brief Encryption & authentication mode bitmask (ACIP_CRYPTO_* constants:
   * NONE, ENCRYPT, AUTH, or FULL) */
  uint8_t supports_encryption;
  /** @brief Supported compression algorithms bitmask (COMPRESS_ALGO_*) */
  uint8_t compression_algorithms;
  /** @brief Compression threshold percentage (0-100, e.g., 80 = compress if
   * >80% size reduction) */
  uint8_t compression_threshold;
  /** @brief Feature flags bitmask (FEATURE_RLE_ENCODING, etc.) */
  uint16_t feature_flags;
  /** @brief Reserved bytes for future expansion (must be zero) */
  uint8_t reserved[5];
} /** @cond */
PACKED_ATTR /** @endcond */ protocol_version_packet_t;

#ifdef __cplusplus
static_assert(sizeof(protocol_version_packet_t) == 16,
              "protocol version packet wire size must remain 16 bytes");
#else
_Static_assert(sizeof(protocol_version_packet_t) == 16,
               "protocol version packet wire size must remain 16 bytes");
#endif

/**
 * @brief Initialize a protocol version packet with the current wire version.
 * @param version Packet to initialize.
 * @param supports_encryption ACIP encryption/authentication capability mask.
 */
void protocol_version_packet_init(protocol_version_packet_t *version,
                                  uint8_t supports_encryption);

/**
 * @brief The wire metadata for one rendered ASCII frame. `width` and `height`
 * describe the terminal grid, `original_size` and `compressed_size` bound the
 * encoded text, and `checksum` detects corruption; flags carry frame-specific
 * options. The variable text follows this fixed prefix and is owned by the
 * packet storage until decoding completes.
 * @brief ASCII frame packet structure (Packet Type 2)
 *
 * Contains complete ASCII art frame with metadata for terminal rendering.
 * Used for both client->server (camera input) and server->client (mixed output)
 * transmission.
 *
 * @note ASCII frame data follows this header in the packet payload.
 * @note If compressed_size > 0, data is zstd compressed.
 * @note Format: char data[original_size] or compressed_data[compressed_size]
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Terminal width in characters */
  uint32_t width;
  /** @brief Terminal height in characters */
  uint32_t height;
  /** @brief Size of original uncompressed ASCII data in bytes */
  uint32_t original_size;
  /** @brief Size of compressed data (0 = not compressed) */
  uint32_t compressed_size;
  /** @brief CRC32 checksum of original ASCII data */
  uint32_t checksum;
  /** @brief Frame flags bitmask (HAS_COLOR, IS_COMPRESSED, etc.) */
  uint32_t flags;
} /** @cond */
PACKED_ATTR /** @endcond */ ascii_frame_packet_t;

/**
 * @brief Describes one compressed image sent through ACIP. `width`, `height`,
 * and `pixel_format` tell the decoder how to interpret the payload;
 * `compressed_size` bounds the following bytes, and `checksum` plus `timestamp`
 * support validation and frame ordering. The packet header is fixed-size, but
 * the image bytes are variable-length and owned by the packet buffer.
 * @brief Image frame packet structure (Packet Type 3)
 *
 * Contains raw RGB image with dimensions from camera/webcam.
 * Used when client sends camera frames to server for ASCII conversion.
 *
 * @note Pixel data follows this header in the packet payload.
 * @note Format: rgb_pixel_t pixels[width * height] or compressed data
 * @note Pixel formats are defined in common.h
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Image width in pixels */
  uint32_t width;
  /** @brief Image height in pixels */
  uint32_t height;
  /** @brief Pixel format enum (1=RGB24, 2=RGBA32, 3=BGR24, 4=BGRA32) */
  uint32_t pixel_format;
  /** @brief Compressed data size (0 = not compressed, >0 = compressed) */
  uint32_t compressed_size;
  /** @brief CRC32 checksum of pixel data */
  uint32_t checksum;
  /** @brief Capture timestamp, or target generation when upload sizing was
   * negotiated. */
  uint32_t timestamp;
} /** @cond */
PACKED_ATTR /** @endcond */ image_frame_packet_t;

/**
 * @brief The metadata prefix for a batch of encoded audio samples.
 * `batch_count`, `total_samples`, `sample_rate`, and `channels` let the
 * receiver allocate or route the batch correctly before it touches the encoded
 * payload. The header is serialized with the packet; the audio bytes remain in
 * the enclosing packet buffer.
 * @brief Audio batch packet structure (Packet Type 28)
 *
 * Contains multiple audio chunks batched together for efficiency.
 * Reduces packet overhead by aggregating 32 chunks (8192 samples) per packet.
 *
 * @note Audio samples follow this header in the packet payload.
 * @note Format: float samples[total_samples] (interleaved if stereo)
 * @note At 44.1kHz, this represents ~186ms of audio per batch.
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Number of audio chunks in this batch (usually AUDIO_BATCH_COUNT =
   * 32) */
  uint32_t batch_count;
  /** @brief Total audio samples across all chunks (typically 8192) */
  uint32_t total_samples;
  /** @brief Sample rate in Hz (e.g., 44100, 48000) */
  uint32_t sample_rate;
  /** @brief Number of audio channels (1=mono, 2=stereo) */
  uint32_t channels;
} /** @cond */
PACKED_ATTR /** @endcond */ audio_batch_packet_t;

/**
 * @name Client Capability Flags
 * @{
 * @ingroup packet_types
 *
 * Bitmask flags for client capabilities in multi-user protocol.
 */
/* Optional upload sizing advertised in
 * terminal_capabilities_packet_t.capabilities. */
#define ACIP_CAP_VIDEO_UPLOAD_TARGET UINT32_C(0x80000000)
#define ACIP_CAP_ORDERED_RENDER_DIMENSIONS UINT32_C(0x40000000)

/** Big-endian geometry, delivered immediately before a first or changed ASCII
 * frame. */
typedef struct {
  uint32_t width;
  uint32_t height;
} render_dimensions_packet_t;

/** Reliable upload target. All fields are big endian. A zero pair clears the
 * target. */
typedef struct {
  uint32_t width;  ///< Horizontal sampling pixels.
  uint32_t height; ///< Vertical sampling pixels.
  uint32_t fit;    ///< 0 for contain (grid tiles), 1 for cover (single source).
  uint32_t generation; ///< Nonzero and increasing within this connection.
} video_upload_target_packet_t;

/** An encoded upload ends with a big-endian uint32_t target generation. */
#define VIDEO_UPLOAD_GENERATION_FLAG 0x04

#define CLIENT_CAP_VIDEO 0x01 /**< @brief Client can send/receive video */
#define CLIENT_CAP_AUDIO 0x02 /**< @brief Client can send/receive audio */
#define CLIENT_CAP_COLOR 0x04 /**< @brief Client supports color rendering */
#define CLIENT_CAP_STRETCH                                                     \
  0x08 /**< @brief Client can stretch frames to fill terminal */

/** @} */

/**
 * @name Stream Type Flags
 * @{
 * @ingroup packet_types
 *
 * Bitmask flags for stream types in multi-user protocol.
 */
#define STREAM_TYPE_VIDEO 0x01 /**< @brief Video stream */
#define STREAM_TYPE_AUDIO 0x02 /**< @brief Audio stream */

/** @} */

/**
 * @brief Crypto capabilities packet structure (Packet Type 14)
 *
 * Sent by client to server during crypto handshake to advertise
 * supported cryptographic algorithms and preferences.
 *
 * @note This packet must be sent UNENCRYPTED (handshake packet).
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Supported key exchange algorithms bitmask (KEX_ALGO_*) */
  uint16_t supported_kex_algorithms;
  /** @brief Supported authentication algorithms bitmask (AUTH_ALGO_*) */
  uint16_t supported_auth_algorithms;
  /** @brief Supported cipher algorithms bitmask (CIPHER_ALGO_*) */
  uint16_t supported_cipher_algorithms;
  /** @brief Server verification requirement flag (1=required, 0=optional) */
  uint8_t requires_verification;
  /** @brief Preferred key exchange algorithm (KEX_ALGO_*) */
  uint8_t preferred_kex;
  /** @brief Preferred authentication algorithm (AUTH_ALGO_*) */
  uint8_t preferred_auth;
  /** @brief Preferred cipher algorithm (CIPHER_ALGO_*) */
  uint8_t preferred_cipher;
} /** @cond */
PACKED_ATTR /** @endcond */ crypto_capabilities_packet_t;

/**
 * @brief Crypto parameters packet structure (Packet Type 15)
 *
 * Sent by server to client during crypto handshake to communicate
 * chosen algorithms and algorithm-specific data sizes for handshake.
 *
 * @note This packet must be sent UNENCRYPTED (handshake packet).
 * @note Structure is 24 bytes total (packed).
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Selected key exchange algorithm (KEX_ALGO_*) */
  uint8_t selected_kex;
  /** @brief Selected authentication algorithm (AUTH_ALGO_*) */
  uint8_t selected_auth;
  /** @brief Selected cipher algorithm (CIPHER_ALGO_*) */
  uint8_t selected_cipher;
  /** @brief Server verification enabled flag (1=enabled, 0=disabled) */
  uint8_t verification_enabled;
  /** @brief Key exchange public key size in bytes (e.g., 32 for X25519, 1568
   * for Kyber1024) */
  uint16_t kex_public_key_size;
  /** @brief Authentication public key size in bytes (e.g., 32 for Ed25519, 1952
   * for Dilithium3) */
  uint16_t auth_public_key_size;
  /** @brief Signature size in bytes (e.g., 64 for Ed25519, 3309 for Dilithium3)
   */
  uint16_t signature_size;
  /** @brief Shared secret size in bytes (e.g., 32 for X25519) */
  uint16_t shared_secret_size;
  /** @brief Nonce size in bytes (e.g., 24 for XSalsa20) */
  uint8_t nonce_size;
  /** @brief MAC size in bytes (e.g., 16 for Poly1305) */
  uint8_t mac_size;
  /** @brief HMAC size in bytes (e.g., 32 for HMAC-SHA256) */
  uint8_t hmac_size;
  /** @brief Reserved bytes for future use (must be zero) */
  uint8_t reserved[3];
} /** @cond */
PACKED_ATTR /** @endcond */ crypto_parameters_packet_t;

/**
 * @brief Terminal capabilities packet structure (Packet Type 5)
 *
 * Sent by client to server to report terminal capabilities, dimensions,
 * color support, rendering preferences, and supported codecs for optimal
 * frame delivery.
 *
 * @ingroup packet_types
 */
typedef struct {
  /** @brief Terminal capabilities bitmask (TERM_CAP_* flags) */
  uint32_t capabilities;
  /** @brief Color level enum value (terminal_color_mode_t) */
  uint32_t color_level;
  /** @brief Actual color count (16, 256, or 16777216) */
  uint32_t color_count;
  /** @brief Render mode enum value (foreground/background/half-block) */
  uint32_t render_mode;
  /** @brief Terminal width in characters */
  uint16_t width;
  /** @brief Terminal height in characters */
  uint16_t height;
  /** @brief $TERM environment variable value (for debugging) */
  char term_type[NETWORK_PACKET_TERM_TYPE_BUFFER_SIZE];
  /** @brief $COLORTERM environment variable value (for debugging) */
  char colorterm[NETWORK_PACKET_COLORTERM_BUFFER_SIZE];
  /** @brief Detection reliability flag (1=reliable detection, 0=best guess) */
  uint8_t detection_reliable;
  /** @brief UTF-8 support flag (0=no UTF-8, 1=UTF-8 supported) */
  uint32_t utf8_support;
  /** @brief Palette type enum value (palette_type_t) */
  uint32_t palette_type;
  /** @brief Custom palette characters (if palette_type == PALETTE_CUSTOM) */
  char palette_custom[NETWORK_PACKET_PALETTE_CUSTOM_BUFFER_SIZE];
  /** @brief Client's desired frame rate (1-144 FPS) */
  uint8_t desired_fps;
  /** @brief Monochromatic color filter enum value (color_filter_t) */
  uint8_t color_filter;
  /** @brief Whether client wants frame padding (1=padding enabled, 0=no padding
   * for snapshot/piped modes) */
  uint8_t wants_padding;
  /** @brief Video codec capabilities bitmask (VIDEO_CODEC_CAP_*) */
  uint32_t codec_capabilities_video;
  /** @brief Audio codec capabilities bitmask (AUDIO_CODEC_CAP_*) */
  uint32_t codec_capabilities_audio;
} /** @cond */
PACKED_ATTR /** @endcond */ terminal_capabilities_packet_t;

/**
 * @name Crypto Algorithm Constants
 * @{
 * @ingroup packet_types
 *
 * Algorithm identifiers for key exchange, authentication, and encryption.
 * Used in crypto handshake packet negotiation.
 */
#define KEX_ALGO_X25519 0x01 /**< @brief X25519 key exchange (Curve25519) */
#define AUTH_ALGO_ED25519                                                      \
  0x01 /**< @brief Ed25519 authentication (Edwards-curve signatures) */
#define AUTH_ALGO_NONE 0x00 /**< @brief No authentication (plaintext mode) */
#define CIPHER_ALGO_XSALSA20_POLY1305                                          \
  0x01 /**< @brief XSalsa20-Poly1305 authenticated encryption */
#define CIPHER_ALGO_XCHACHA20_POLY1305                                       \
  0x02 /**< @brief XChaCha20-Poly1305 authenticated ACIP v3 records */
#define CIPHER_ALGO_NONE 0x00 /**< @brief No encryption (plaintext mode) */

/**
 * @name Crypto Mode Bitmasks
 * @{
 * @brief 2-bit bitmask for encryption and authentication modes
 *
 * These constants define all valid combinations of encryption and
 * authentication in the crypto protocol. The `supports_encryption` field in
 * protocol_version_packet_t uses these values to negotiate capabilities:
 *
 * - Bit 0 (0x01): ACIP_CRYPTO_ENCRYPT - payload encryption enabled
 * - Bit 1 (0x02): ACIP_CRYPTO_AUTH - identity authentication enabled
 */
#define ACIP_CRYPTO_NONE                                                       \
  0x00 /**< @brief No encryption, no authentication (plaintext only) */
#define ACIP_CRYPTO_ENCRYPT                                                    \
  0x01 /**< @brief Encryption only (no identity verification) */
#define ACIP_CRYPTO_AUTH                                                       \
  0x02 /**< @brief Authentication only (no payload encryption) */
#define ACIP_CRYPTO_FULL                                                       \
  0x03 /**< @brief Full crypto: encryption + authentication */

/**
 * @brief Check if crypto mode includes payload encryption
 * @param mode Crypto mode bitmask (ACIP_CRYPTO_*)
 * @return true if payload encryption is enabled, false otherwise
 */
#define ACIP_CRYPTO_HAS_ENCRYPT(mode) (((mode) & ACIP_CRYPTO_ENCRYPT) != 0)

/**
 * @brief Check if crypto mode includes authentication
 * @param mode Crypto mode bitmask (ACIP_CRYPTO_*)
 * @return true if authentication is enabled, false otherwise
 */
#define ACIP_CRYPTO_HAS_AUTH(mode) (((mode) & ACIP_CRYPTO_AUTH) != 0)

/** @} */

/** @} */

#ifdef _WIN32
#pragma pack(pop)
#endif

/**
 * @brief Packet envelope containing received packet data
 *
 * Represents a complete received packet with all metadata. The envelope
 * includes packet type, payload data, encryption status, and buffer
 * ownership information for proper memory management.
 *
 * MEMORY MANAGEMENT:
 * - allocated_buffer points to buffer that needs to be freed
 * - allocated_size indicates size of allocated buffer
 * - Caller must free allocated_buffer when done with packet
 *
 * @note If was_encrypted is true, data has already been decrypted
 *       before being placed in the envelope.
 *
 * @note allocated_buffer may be different from data if packet
 *       was encrypted/compressed (data points into allocated_buffer).
 *
 * @ingroup network
 */
typedef struct {
  /** @brief Packet type (from packet_types.h) */
  packet_type_t type;
  /** @brief Packet payload data (decrypted and decompressed if applicable) */
  void *data;
  /** @brief Length of payload data in bytes */
  size_t len;
  /** @brief True if packet was encrypted (decrypted before envelope creation)
   */
  bool was_encrypted;
  bool
      consumed; ///< Shared security control; never dispatch to the application.
  /** @brief Buffer that needs to be freed by caller (may be NULL if not
   * allocated) */
  void *allocated_buffer;
  /** @brief Size of allocated buffer in bytes */
  size_t allocated_size;
} packet_envelope_t;

/**
 * @brief packet envelope is intentionally a small, concrete record. Fields such
 * as `type`, `data`, `len`, `was_encrypted` give callers the identity and
 * current value they need. It is normally borrowed from, or owned by, the
 * surrounding subsystem—not independently managed.
 * @brief Packet reception result codes
 *
 * Result codes for packet reception operations. Negative values indicate
 * errors, zero indicates success.
 *
 * @ingroup network
 */
typedef enum {
  /** @brief Packet received successfully */
  PACKET_RECV_SUCCESS = 0,
  /** @brief Connection closed (EOF) */
  PACKET_RECV_EOF = -1,
  /** @brief Network error occurred */
  PACKET_RECV_ERROR = -2,
  /** @brief Encryption policy violation (e.g., unencrypted packet when
     encryption required) */
  PACKET_RECV_SECURITY_VIOLATION = -3
} packet_recv_result_t;

/**
 * @name Basic Packet I/O Functions
 * @{
 * @ingroup network
 */

/**
 * @brief Send a packet with header and CRC32 checksum
 * @param sockfd Socket file descriptor
 * @param type Packet type (from packet_types.h)
 * @param data Packet payload data (can be NULL for header-only packets)
 * @param len Payload data length in bytes
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Sends a complete packet with header (magic, type, length, CRC32) and
 * optional payload. CRC32 is computed automatically and included in header.
 *
 * @note Packet header is constructed with all required fields including
 *       magic number, type, length, CRC32, and client ID.
 *
 * @note CRC32 is computed over payload data (or zero if data is NULL).
 *
 * @ingroup network
 */
asciichat_error_t packet_send(socket_t sockfd, packet_type_t type,
                              const void *data, size_t len);

/**
 * @brief Receive a packet with header validation and CRC32 checking
 * @param sockfd Socket file descriptor
 * @param type Output: Packet type
 * @param data Output: Packet payload data (allocated by function, freed by
 * caller)
 * @param len Output: Payload data length in bytes
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Receives a complete packet, validates header, and verifies CRC32 checksum.
 * Allocates buffer for payload data which must be freed by caller.
 *
 * @note Allocates buffer for payload data - caller must free when done.
 *
 * @note Validates magic number and CRC32 checksum before returning data.
 *
 * @warning Allocated data buffer must be freed by caller to prevent memory
 * leaks.
 *
 * @ingroup network
 */
asciichat_error_t packet_receive(socket_t sockfd, packet_type_t *type,
                                 void **data, size_t *len);

/** @} */

/**
 * @name Secure Packet I/O Functions
 * @{
 * @ingroup network
 */

/**
 * @brief Send a packet with encryption and compression support
 * @param sockfd Socket file descriptor
 * @param type Packet type (from packet_types.h)
 * @param data Packet payload data
 * @param len Payload data length in bytes
 * @param crypto_ctx Cryptographic context for encryption (NULL for plaintext)
 * @return 0 on success, negative on error
 *
 * Sends a packet with automatic encryption (if crypto context provided) and
 * compression (if packet is large enough). Handshake packets are never
 * encrypted.
 *
 * @note Encryption is applied automatically when crypto_ctx is provided and
 *       packet type is not a handshake packet.
 *
 * @note Compression is applied automatically to large packets based on
 *       size thresholds and compression ratios.
 *
 * @note Handshake packets (packet_is_handshake_type(type) == true) are
 *       always sent unencrypted, even when crypto_ctx is provided.
 *
 * @ingroup network
 */
asciichat_error_t send_packet_secure(socket_t sockfd, packet_type_t type,
                                     const void *data, size_t len,
                                     crypto_context_t *crypto_ctx);

/**
 * @brief Receive a packet with decryption and decompression support
 * @param sockfd Socket file descriptor
 * @param crypto_ctx Cryptographic context for decryption (NULL for plaintext)
 * @param enforce_encryption If true, reject unencrypted packets (except
 * handshake)
 * @param envelope Output: Received packet envelope with all metadata
 * @return PACKET_RECV_SUCCESS on success, error code on failure
 *
 * Receives a packet with automatic decryption (if encrypted) and decompression
 * (if compressed). Validates encryption policy and packet integrity.
 *
 * @note Decryption is applied automatically when packet is encrypted and
 *       crypto_ctx is provided.
 *
 * @note Decompression is applied automatically when packet is compressed.
 *
 * @note If enforce_encryption is true, unencrypted packets (except handshake
 *       packets) cause PACKET_RECV_SECURITY_VIOLATION.
 *
 * @warning Envelope's allocated_buffer must be freed by caller to prevent
 *          memory leaks.
 *
 * @ingroup network
 */
packet_recv_result_t receive_packet_secure(socket_t sockfd, void *crypto_ctx,
                                           bool enforce_encryption,
                                           packet_envelope_t *envelope);
packet_recv_result_t receive_packet_secure_with_timeout(
    socket_t sockfd, void *crypto_ctx, bool enforce_encryption,
    packet_envelope_t *envelope, uint64_t timeout_ns);

/**
 * @brief Decrypt a PACKET_TYPE_ENCRYPTED envelope and extract inner packet
 *
 * If the envelope contains PACKET_TYPE_ENCRYPTED, decrypts the payload and
 * updates the envelope with the inner packet (type, data, length).
 * Used by both TCP and non-socket (WebRTC) transports to handle encryption
 * uniformly.
 *
 * @param envelope Packet envelope to decrypt (will be modified if encrypted)
 * @param crypto_ctx Crypto context for decryption (required if envelope is
 * encrypted)
 * @return ASCIICHAT_OK on success, error code otherwise
 *
 * @note Updates envelope->type, envelope->data, envelope->len, and
 *       envelope->allocated_buffer to point to decrypted plaintext
 * @note Caller must free the updated envelope->allocated_buffer
 *
 * @ingroup network
 */
asciichat_error_t packet_decrypt_envelope(packet_envelope_t *envelope,
                                          void *crypto_ctx);

/**
 * @brief Parse one complete wire packet using the shared client receive path.
 *
 * Copies the wire packet into an owned buffer, validates it, and decrypts an
 * encrypted envelope through the shared ACIP security implementation. The
 * caller owns `out->allocated_buffer` and must release it with buffer_release.
 */
asciichat_error_t packet_parse_envelope(const void *wire, size_t length,
                                        void *crypto_ctx,
                                        packet_envelope_t *out);

/** Wipe and release an envelope allocation, then clear the envelope. */
void packet_envelope_release(packet_envelope_t *envelope);

/** @} */

/**
 * @name Legacy Packet I/O Functions
 * @{
 * @ingroup network
 *
 * These functions provide basic packet I/O without encryption support.
 * Use send_packet_secure() and receive_packet_secure() for encryption support.
 */

/**
 * @brief Send a basic packet without encryption
 * @param sockfd Socket file descriptor
 * @param type Packet type (from packet_types.h)
 * @param data Packet payload data
 * @param len Payload data length in bytes
 * @return 0 on success, -1 on error
 *
 * Sends a plaintext packet without encryption. Equivalent to packet_send()
 * but returns int instead of asciichat_error_t for compatibility.
 *
 * @note Use send_packet_secure() if encryption support is needed.
 *
 * @ingroup network
 */
int send_packet(socket_t sockfd, packet_type_t type, const void *data,
                size_t len);

/**
 * @brief Receive a basic packet without encryption
 * @param sockfd Socket file descriptor
 * @param type Output: Packet type
 * @param data Output: Packet payload data (allocated by function)
 * @param len Output: Payload data length in bytes
 * @return 0 on success, -1 on error
 *
 * Receives a plaintext packet without decryption. Allocates buffer for
 * payload data which must be freed by caller.
 *
 * @note Use receive_packet_secure() if decryption support is needed.
 *
 * @warning Allocated data buffer must be freed by caller.
 *
 * @ingroup network
 */
int receive_packet(socket_t sockfd, packet_type_t *type, void **data,
                   size_t *len);

/** @} */

/**
 * @name Protocol Packet Functions
 * @{
 * @ingroup network
 *
 * Convenience functions for sending specific protocol packets.
 * These functions construct the appropriate packet structure and
 * send it over the socket.
 */

/**
 * @brief Send a ping packet (keepalive)
 * @param sockfd Socket file descriptor
 * @return 0 on success, -1 on error
 *
 * Sends a PACKET_TYPE_PING packet to keep connection alive.
 * Server/client responds with PACKET_TYPE_PONG.
 *
 * @note Ping packets are always sent unencrypted (handshake packets).
 *
 * @ingroup network
 */
int send_ping_packet(socket_t sockfd);

/**
 * @brief Send a pong packet (keepalive response)
 * @param sockfd Socket file descriptor
 * @return 0 on success, -1 on error
 *
 * Sends a PACKET_TYPE_PONG packet in response to PACKET_TYPE_PING.
 * Indicates that connection is alive and responsive.
 *
 * @note Pong packets are always sent unencrypted (handshake packets).
 *
 * @ingroup network
 */
int send_pong_packet(socket_t sockfd);

/**
 * @brief Send an error packet with optional encryption context
 * @param sockfd Socket file descriptor
 * @param crypto_ctx Crypto context for encryption (NULL or not ready sends
 * plaintext)
 * @param error_code Error code from asciichat_error_t enumeration
 * @param message Legacy argument; fixed public text is sent for the allowlisted
 * error code
 * @return ASCIICHAT_OK on success, error code otherwise
 *
 * When the crypto context is ready, the packet is encrypted automatically.
 * During the handshake (or when encryption is disabled), the packet is sent
 * in plaintext so protocol errors can be delivered before encryption is active.
 */
asciichat_error_t packet_send_error(socket_t sockfd,
                                    const crypto_context_t *crypto_ctx,
                                    asciichat_error_t error_code,
                                    const char *message);

/**
 * @brief Format the current thread's error stack for transport to a peer
 * @param buffer Destination buffer
 * @param size Destination buffer size
 * @return Number of bytes written, excluding the null terminator
 */
size_t packet_format_error_stack(char *buffer, size_t size);

/**
 * @brief Parse an error packet payload into components
 * @param data Packet payload buffer
 * @param len Payload length in bytes
 * @param out_error_code Output pointer for asciichat_error_t value (must not be
 * NULL)
 * @param message_buffer Destination buffer for message string (must not be
 * NULL)
 * @param message_buffer_size Size of destination buffer in bytes (must be > 0)
 * @param out_message_length Optional output for message length reported by
 * sender
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t packet_parse_error_message(const void *data, size_t len,
                                             asciichat_error_t *out_error_code,
                                             char *message_buffer,
                                             size_t message_buffer_size,
                                             size_t *out_message_length);

/**
 * @brief Send a remote log packet with optional encryption context
 * @param sockfd Socket file descriptor
 * @param crypto_ctx Crypto context for encryption (NULL or not ready sends
 * plaintext)
 * @param level Log level to transmit
 * @param direction Direction flag (REMOTE_LOG_DIRECTION_*)
 * @param flags Additional flags (REMOTE_LOG_FLAG_*)
 * @param message Log message text
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t packet_send_remote_log(socket_t sockfd,
                                         const crypto_context_t *crypto_ctx,
                                         log_level_t level,
                                         remote_log_direction_t direction,
                                         uint16_t flags, const char *message);

/**
 * @brief Parse a remote log packet payload into components
 * @param data Packet payload buffer
 * @param len Payload length in bytes
 * @param out_level Output pointer for log level (must not be NULL)
 * @param out_direction Output pointer for direction (must not be NULL)
 * @param out_flags Output pointer for flags (must not be NULL)
 * @param message_buffer Destination buffer for message string (must not be
 * NULL)
 * @param message_buffer_size Size of destination buffer in bytes (must be > 0)
 * @param out_message_length Optional output for message length reported by
 * sender
 * @return ASCIICHAT_OK on success, error code on failure
 */
asciichat_error_t
packet_parse_remote_log(const void *data, size_t len, log_level_t *out_level,
                        remote_log_direction_t *out_direction,
                        uint16_t *out_flags, char *message_buffer,
                        size_t message_buffer_size, size_t *out_message_length);

/**
 * @brief Send protocol version negotiation packet
 * @param sockfd Socket file descriptor
 * @param version Protocol version packet structure
 * @return 0 on success, -1 on error
 *
 * Sends a PACKET_TYPE_PROTOCOL_VERSION packet for protocol capability
 * negotiation. Both client and server send this during handshake.
 *
 * @note Protocol version packets are always sent unencrypted (handshake
 * packets).
 *
 * @ingroup network
 */
int send_protocol_version_packet(socket_t sockfd,
                                 const protocol_version_packet_t *version);

/**
 * @brief Send crypto capabilities packet
 * @param sockfd Socket file descriptor
 * @param caps Crypto capabilities packet structure
 * @return 0 on success, -1 on error
 *
 * Sends a PACKET_TYPE_CRYPTO_CAPABILITIES packet to advertise supported
 * cryptographic algorithms (key exchange, authentication, cipher).
 *
 * @note Crypto capabilities packets are always sent unencrypted (handshake
 * packets).
 *
 * @ingroup network
 */
int send_crypto_capabilities_packet(socket_t sockfd,
                                    const crypto_capabilities_packet_t *caps);

/**
 * @brief Send crypto parameters packet
 * @param sockfd Socket file descriptor
 * @param params Crypto parameters packet structure
 * @return 0 on success, -1 on error
 *
 * Sends a PACKET_TYPE_CRYPTO_PARAMETERS packet containing chosen cryptographic
 * algorithms and data sizes for handshake continuation.
 *
 * @note Crypto parameters packets are always sent unencrypted (handshake
 * packets).
 *
 * @ingroup network
 */
int send_crypto_parameters_packet(socket_t sockfd,
                                  const crypto_parameters_packet_t *params);

/**
 * @brief Send Opus-encoded audio batch packet with encryption support
 * @param sockfd Socket file descriptor
 * @param opus_data Opus-encoded audio data buffer
 * @param opus_size Size of Opus-encoded data in bytes
 * @param frame_sizes Array of frame sizes (one per Opus frame)
 * @param sample_rate Sample rate in Hz (e.g., 48000)
 * @param frame_duration Frame duration in milliseconds (e.g., 20)
 * @param frame_count Number of Opus frames in batch
 * @param crypto_ctx Cryptographic context for encryption (NULL for plaintext)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Sends PACKET_TYPE_AUDIO_OPUS_BATCH with multiple Opus-encoded frames.
 * Opus provides better compression than raw audio (30-100 bytes per 20ms
 * frame).
 *
 * @note Opus packets are NOT compressed again (already compressed by Opus
 * codec).
 * @note Encryption is applied automatically when crypto_ctx is provided.
 *
 * @ingroup network
 */
asciichat_error_t
av_send_audio_opus_batch(socket_t sockfd, const uint8_t *opus_data,
                         size_t opus_size, const uint16_t *frame_sizes,
                         int sample_rate, int frame_duration, int frame_count,
                         crypto_context_t *crypto_ctx);

/**
 * @brief Send image frame packet
 * @param sockfd Socket file descriptor
 * @param image_data Image pixel data buffer
 * @param width Image width in pixels
 * @param height Image height in pixels
 * @param format Pixel format (0=RGB24)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Sends PACKET_TYPE_IMAGE_FRAME with RGB image data.
 * Used for transmitting camera frames or video input.
 *
 * @note Maximum dimensions: 4096x4096 pixels (~25MB per frame).
 * @note Pixel data must be in RGB24 format (3 bytes per pixel).
 *
 * @ingroup network
 */
asciichat_error_t send_image_frame_packet(socket_t sockfd,
                                          const void *image_data,
                                          uint16_t width, uint16_t height,
                                          uint8_t format);

/** @} */

/** Shared size-adjusted packet I/O budget, in nanoseconds. */
uint64_t packet_send_timeout_ns(size_t packet_size);

#ifdef __cplusplus
}
#endif
