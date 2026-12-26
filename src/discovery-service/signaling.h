/**
 * @weakgroup acds_signaling
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup acds_signaling
 * @brief 🎬 WebRTC SDP/ICE signaling relay
 *
 * Relays SDP offers/answers and ICE candidates between session participants.
 * The discovery server acts as a pure relay - no media processing.
 * Session existence is validated via SQLite lookups.
 */

#include <ascii-chat/common.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/network/acip/acds.h>
#include <ascii-chat/network/connection.h>
#include <sqlite3.h>
#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Relay SDP offer/answer to recipient
 *
 * Relays SDP packet to specific participant or broadcasts to all participants
 * in the session if recipient_id is all zeros.
 *
 * @param db SQLite database handle (for session validation)
 * @param server Shared connection registry
 * @param sdp SDP packet to relay (with variable-length SDP data following
 * struct)
 * @param total_packet_len Total packet length including variable data
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t signaling_relay_sdp(sqlite3 *db,
                                      network_server_t *network_server,
                                      const acip_webrtc_sdp_t *sdp,
                                      size_t total_packet_len);

/**
 * @brief Relay ICE candidate to recipient
 *
 * Relays ICE packet to specific participant or broadcasts to all participants
 * in the session if recipient_id is all zeros.
 *
 * @param db SQLite database handle (for session validation)
 * @param server Shared connection registry
 * @param ice ICE packet to relay (with variable-length candidate data following
 * struct)
 * @param total_packet_len Total packet length including variable data
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t signaling_relay_ice(sqlite3 *db,
                                      network_server_t *network_server,
                                      const acip_webrtc_ice_t *ice,
                                      size_t total_packet_len);

/**
 * @brief Broadcast packet to all session participants
 *
 * Sends packet to all participants in a session (optionally excluding one).
 * Used internally by SDP/ICE relay when recipient_id is all zeros.
 *
 * @param db SQLite database handle (for session validation)
 * @param server Shared connection registry
 * @param session_id Session UUID
 * @param packet_type Packet type to send
 * @param packet Packet data to broadcast
 * @param packet_len Packet length
 * @param exclude_participant_id Participant to exclude (NULL = no exclusion,
 * typically sender)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t signaling_broadcast(sqlite3 *db,
                                      network_server_t *network_server,
                                      const uint8_t session_id[SESSION_ID_SIZE],
                                      packet_type_t packet_type,
                                      const void *packet, size_t packet_len,
                                      const uint8_t *exclude_participant_id);

/** @} */
