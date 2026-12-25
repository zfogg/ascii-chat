#pragma once

/**
 * @file types.h
 * @brief Packet wire identifiers and receive routes by
 * protocol role.
 * @ingroup packet_types
 */
/* Columns: packet ID, wire value, legacy server, ACIP client, ACIP server,
 * discovery. NULL or CLIENT_UNHANDLED means that layer has no handler. */
#define ASCIICHAT_PACKET_ROUTES(X)                                             \
  /** @brief Protocol version and capabilities negotiation */                  \
  X(PACKET_TYPE_PROTOCOL_VERSION, 1, handle_protocol_version_packet,           \
    CLIENT_UNHANDLED, handle_server_protocol_version, NULL)                    \
  /* Cryptographic Operations (Types 1000-1999) */                             \
  /* Cryptographic Client Hello (Types 1000-1099) */                           \
                                                                               \
  /** @brief Client -> Server: Expected server key fingerprint for multi-key   \
     selection (UNENCRYPTED) */                                                \
  X(PACKET_TYPE_CRYPTO_CLIENT_HELLO, 1000, NULL, CLIENT_UNHANDLED, NULL, NULL) \
  /* Cryptographic Handshake (Types 1100-1199) */                              \
  /* ALWAYS UNENCRYPTED (except ENCRYPTED which wraps encrypted data) */       \
                                                                               \
  /** @brief Client -> Server: Supported crypto algorithms (UNENCRYPTED) */    \
  X(PACKET_TYPE_CRYPTO_CAPABILITIES, 1100, NULL, CLIENT_UNHANDLED, NULL, NULL) \
  /** @brief Server -> Client: Chosen algorithms + data sizes (UNENCRYPTED) */ \
  X(PACKET_TYPE_CRYPTO_PARAMETERS, 1101, NULL,                                 \
    CLIENT_HANDLER(handle_client_crypto_parameters), NULL, NULL)               \
  /** @brief Server -> Client: {server_pubkey[32]} (UNENCRYPTED) */            \
  X(PACKET_TYPE_CRYPTO_KEY_EXCHANGE_INIT, 1102, NULL,                          \
    CLIENT_HANDLER(handle_client_crypto_key_exchange_init), NULL, NULL)        \
  /** @brief Client -> Server: {client_pubkey[32]} (UNENCRYPTED) */            \
  X(PACKET_TYPE_CRYPTO_KEY_EXCHANGE_RESP, 1103, NULL, CLIENT_UNHANDLED,        \
    handle_server_crypto_key_exchange_resp, NULL)                              \
  /** @brief Server -> Client: {nonce[32]} (UNENCRYPTED) */                    \
  X(PACKET_TYPE_CRYPTO_AUTH_CHALLENGE, 1104, NULL,                             \
    CLIENT_HANDLER(handle_client_crypto_auth_challenge), NULL, NULL)           \
  /** @brief Client -> Server: {HMAC[32]} (UNENCRYPTED) */                     \
  X(PACKET_TYPE_CRYPTO_AUTH_RESPONSE, 1105, NULL, CLIENT_UNHANDLED,            \
    handle_server_crypto_auth_response, NULL)                                  \
  /** @brief Server -> Client: "authentication failed" (UNENCRYPTED) */        \
  X(PACKET_TYPE_CRYPTO_AUTH_FAILED, 1106, NULL,                                \
    CLIENT_HANDLER(handle_client_crypto_auth_failed), NULL, NULL)              \
  /** @brief Server -> Client: {HMAC[32]} server proves knowledge              \
   * (UNENCRYPTED)                                                             \
   */                                                                          \
  X(PACKET_TYPE_CRYPTO_SERVER_AUTH_RESP, 1107, NULL,                           \
    CLIENT_HANDLER(handle_client_crypto_server_auth_resp), NULL, NULL)         \
  /** @brief Server -> Client: "encryption ready" (UNENCRYPTED) */             \
  X(PACKET_TYPE_CRYPTO_HANDSHAKE_COMPLETE, 1108, NULL,                         \
    CLIENT_HANDLER(handle_client_crypto_handshake_complete), NULL, NULL)       \
  /** @brief Client -> Server: "I want to proceed without encryption"          \
     (UNENCRYPTED) */                                                          \
  X(PACKET_TYPE_CRYPTO_NO_ENCRYPTION, 1109, NULL, CLIENT_UNHANDLED,            \
    handle_server_crypto_no_encryption, NULL)                                  \
  /** @brief Internal authenticated readiness barrier for ACIP over QUIC */    \
  X(PACKET_TYPE_QUIC_READY, 1110, NULL, CLIENT_UNHANDLED, NULL, NULL)          \
  /** @brief Internal authenticated request for a QUIC encoded-video keyframe  \
   */                                                                          \
  X(PACKET_TYPE_QUIC_KEYFRAME_REQUEST, 1111, NULL, CLIENT_UNHANDLED, NULL,     \
    NULL)                                                                      \
  X(PACKET_TYPE_CRYPTO_EPOCH_MARKER, 1112, NULL, CLIENT_UNHANDLED, NULL, NULL) \
  X(PACKET_TYPE_CRYPTO_REKEY_NEEDED, 1113, NULL, CLIENT_UNHANDLED, NULL, NULL) \
  X(PACKET_TYPE_CRYPTO_EPOCH_ACK, 1114, NULL, CLIENT_UNHANDLED, NULL, NULL)    \
  /* Cryptographic Rekeying (Types 1200-1299) */                               \
  /* Rekey messages are carried inside authenticated records. */               \
                                                                               \
  /** @brief ACIP v3 authenticated ACR3 record envelope */                     \
  X(PACKET_TYPE_ENCRYPTED, 1200, NULL, CLIENT_UNHANDLED, NULL, NULL)           \
  /** @brief Initiator -> Responder: new ephemeral key (32 bytes),             \
     sealed under the current epoch */                                         \
  X(PACKET_TYPE_CRYPTO_REKEY_REQUEST, 1201, NULL, CLIENT_UNHANDLED, NULL,      \
    NULL)                                                                      \
  /** @brief Responder -> Initiator: new ephemeral key (32 bytes),             \
     sealed under the current epoch */                                         \
  X(PACKET_TYPE_CRYPTO_REKEY_RESPONSE, 1202, NULL, CLIENT_UNHANDLED, NULL,     \
    NULL)                                                                      \
  /** @brief Initiator -> Responder: a zero byte sealed under the new          \
     epoch */                                                                  \
  X(PACKET_TYPE_CRYPTO_REKEY_COMPLETE, 1203, NULL, CLIENT_UNHANDLED, NULL,     \
    NULL)                                                                      \
  /* Message Packets (Types 2000-2999) */                                      \
                                                                               \
  /** @brief Terminal size message */                                          \
  X(PACKET_TYPE_SIZE_MESSAGE, 2000, NULL, CLIENT_UNHANDLED, NULL, NULL)        \
  /** @brief Audio message */                                                  \
  X(PACKET_TYPE_AUDIO_MESSAGE, 2001, NULL, CLIENT_UNHANDLED, NULL, NULL)       \
  /** @brief Text message */                                                   \
  X(PACKET_TYPE_TEXT_MESSAGE, 2002, NULL, CLIENT_UNHANDLED, NULL, NULL)        \
  /** @brief Error packet with asciichat_error_t code and human-readable       \
   * message                                                                   \
   */                                                                          \
  X(PACKET_TYPE_ERROR_MESSAGE, 2003, NULL,                                     \
    CLIENT_HANDLER(handle_client_error_message), handle_server_error_message,  \
    NULL)                                                                      \
  /** @brief Bidirectional remote logging packet */                            \
  X(PACKET_TYPE_REMOTE_LOG, 2004, handle_remote_log_packet_from_client,        \
    CLIENT_HANDLER(handle_client_remote_log), handle_server_remote_log, NULL)  \
  /* Media Frames (Types 3000-3999) */                                         \
                                                                               \
  /** @brief Complete ASCII frame with all metadata */                         \
  X(PACKET_TYPE_ASCII_FRAME, 3000, NULL,                                       \
    CLIENT_HANDLER(handle_client_ascii_frame), NULL, NULL)                     \
  /** @brief Complete RGB image with dimensions */                             \
  X(PACKET_TYPE_IMAGE_FRAME, 3001, handle_image_frame_packet,                  \
    CLIENT_UNHANDLED, handle_server_image_frame, NULL)                         \
  /** @brief H.265-encoded frame from client (HEVC/H.265 codec) */             \
  X(PACKET_TYPE_IMAGE_FRAME_H265, 3002, handle_image_frame_h265_packet,        \
    CLIENT_UNHANDLED, handle_server_image_frame_h265, NULL)                    \
  /** H.264 Annex B access unit: flags:u8, width:u16be, height:u16be, data. */ \
  X(PACKET_TYPE_IMAGE_FRAME_H264, 3003, handle_image_frame_h264_packet,        \
    CLIENT_UNHANDLED, handle_server_image_frame_h264, NULL)                    \
  /* Audio Packets (Types 4000-4999) */                                        \
                                                                               \
  /** @brief Batched audio packets for efficiency */                           \
  X(PACKET_TYPE_AUDIO_BATCH, 4000, handle_audio_batch_packet,                  \
    CLIENT_HANDLER(handle_client_audio_batch), handle_server_audio_batch,      \
    NULL)                                                                      \
  /** @brief Batched Opus-encoded audio frames */                              \
  X(PACKET_TYPE_AUDIO_OPUS_BATCH, 4001, handle_audio_opus_batch_packet,        \
    CLIENT_HANDLER(handle_client_audio_opus_batch),                            \
    handle_server_audio_opus_batch, NULL)                                      \
  /* Control/State Packets (Types 5000-5999) */                                \
                                                                               \
  /** @brief Client reports terminal capabilities */                           \
  X(PACKET_TYPE_CLIENT_CAPABILITIES, 5000, handle_client_capabilities_packet,  \
    CLIENT_UNHANDLED, handle_server_capabilities, NULL)                        \
  /** @brief Keepalive ping packet */                                          \
  X(PACKET_TYPE_PING, 5001, handle_ping_packet,                                \
    CLIENT_HANDLER(handle_client_ping), handle_server_ping, handle_acds_ping)  \
  /** @brief Keepalive pong response */                                        \
  X(PACKET_TYPE_PONG, 5002, handle_pong_packet,                                \
    CLIENT_HANDLER(handle_client_pong), handle_server_pong, handle_acds_pong)  \
  /** @brief Client announces capability to send media */                      \
  X(PACKET_TYPE_CLIENT_JOIN, 5003, handle_client_join_packet,                  \
    CLIENT_UNHANDLED, handle_server_client_join, NULL)                         \
  /** @brief Clean disconnect notification */                                  \
  X(PACKET_TYPE_CLIENT_LEAVE, 5004, handle_client_leave_packet,                \
    CLIENT_UNHANDLED, handle_server_client_leave, NULL)                        \
  /** @brief Client requests to start sending video/audio */                   \
  X(PACKET_TYPE_STREAM_START, 5005, handle_stream_start_packet,                \
    CLIENT_UNHANDLED, handle_server_stream_start, NULL)                        \
  /** @brief Client stops sending media */                                     \
  X(PACKET_TYPE_STREAM_STOP, 5006, handle_stream_stop_packet,                  \
    CLIENT_UNHANDLED, handle_server_stream_stop, NULL)                         \
  /** @brief Server tells client to clear console */                           \
  X(PACKET_TYPE_CLEAR_CONSOLE, 5007, NULL,                                     \
    CLIENT_HANDLER(handle_client_clear_console), NULL, NULL)                   \
  /** @brief Server sends current state to clients */                          \
  X(PACKET_TYPE_SERVER_STATE, 5008, NULL,                                      \
    CLIENT_HANDLER(handle_client_server_state), NULL, NULL)                    \
  /** @brief Server advises a sender of the required upload sampling size */   \
  X(PACKET_TYPE_VIDEO_UPLOAD_TARGET, 5009, NULL,                               \
    CLIENT_TRANSPORT_HANDLER(handle_client_video_upload_target), NULL, NULL)   \
  /** Geometry for the immediately following ASCII frame. */                   \
  X(PACKET_TYPE_RENDER_DIMENSIONS, 5010, NULL, CLIENT_UNHANDLED, NULL, NULL)   \
  /* Discovery Service Protocol (ACDS) (Types 6000+) */                        \
  /* ACIP packets use range 6000+ for discovery mode operations */             \
  /* See network/acip/protocol.h for protocol overview and utility functions   \
   */                                                                          \
  /* See network/acip/acds.h for ACDS message structures and detailed */       \
  /* documentation */                                                          \
                                                                               \
  /** @brief Create new session (Client -> Discovery Server) */                \
  X(PACKET_TYPE_ACIP_SESSION_CREATE, 6000, NULL, CLIENT_UNHANDLED, NULL,       \
    handle_acds_session_create)                                                \
  /** @brief Session created response (Discovery Server -> Client) */          \
  X(PACKET_TYPE_ACIP_SESSION_CREATED, 6001, NULL, CLIENT_UNHANDLED, NULL,      \
    NULL)                                                                      \
  /** @brief Lookup session by string (Client -> Discovery Server) */          \
  X(PACKET_TYPE_ACIP_SESSION_LOOKUP, 6002, NULL, CLIENT_UNHANDLED, NULL,       \
    handle_acds_session_lookup)                                                \
  /** @brief Session info response (Discovery Server -> Client) */             \
  X(PACKET_TYPE_ACIP_SESSION_INFO, 6003, NULL, CLIENT_UNHANDLED, NULL, NULL)   \
  /** @brief Join existing session (Client -> Discovery Server) */             \
  X(PACKET_TYPE_ACIP_SESSION_JOIN, 6004, NULL, CLIENT_UNHANDLED, NULL,         \
    handle_acds_session_join)                                                  \
  /** @brief Session joined response (Discovery Server -> Client) */           \
  X(PACKET_TYPE_ACIP_SESSION_JOINED, 6005, NULL,                               \
    CLIENT_HANDLER(handle_client_session_joined), NULL, NULL)                  \
  /** @brief Leave session (Client -> Discovery Server) */                     \
  X(PACKET_TYPE_ACIP_SESSION_LEAVE, 6006, NULL, CLIENT_UNHANDLED, NULL,        \
    handle_acds_session_leave)                                                 \
  /** @brief End session (Host -> Discovery Server) */                         \
  X(PACKET_TYPE_ACIP_SESSION_END, 6007, NULL, CLIENT_UNHANDLED, NULL, NULL)    \
  /** @brief Reconnect to session (Client -> Discovery Server) */              \
  X(PACKET_TYPE_ACIP_SESSION_RECONNECT, 6008, NULL, CLIENT_UNHANDLED, NULL,    \
    NULL)                                                                      \
                                                                               \
  /** @brief WebRTC SDP offer/answer (bidirectional) */                        \
  X(PACKET_TYPE_ACIP_WEBRTC_SDP, 6009, NULL,                                   \
    CLIENT_HANDLER(handle_client_webrtc_sdp), NULL, handle_acds_webrtc_sdp)    \
  /** @brief WebRTC ICE candidate (bidirectional) */                           \
  X(PACKET_TYPE_ACIP_WEBRTC_ICE, 6010, NULL,                                   \
    CLIENT_HANDLER(handle_client_webrtc_ice), NULL, handle_acds_webrtc_ice)    \
                                                                               \
  /** @brief Reserve session string (Client -> Discovery Server) */            \
  X(PACKET_TYPE_ACIP_STRING_RESERVE, 6020, NULL, CLIENT_UNHANDLED, NULL, NULL) \
  /** @brief String reserved response (Discovery Server -> Client) */          \
  X(PACKET_TYPE_ACIP_STRING_RESERVED, 6021, NULL, CLIENT_UNHANDLED, NULL,      \
    NULL)                                                                      \
  /** @brief Renew string reservation (Client -> Discovery Server) */          \
  X(PACKET_TYPE_ACIP_STRING_RENEW, 6022, NULL, CLIENT_UNHANDLED, NULL, NULL)   \
  /** @brief Release string reservation (Client -> Discovery Server) */        \
  X(PACKET_TYPE_ACIP_STRING_RELEASE, 6023, NULL, CLIENT_UNHANDLED, NULL, NULL) \
  /* Ring Consensus Protocol (6050-6051) */                                    \
  /* Used for proactive future host election every 5 minutes */                \
                                                                               \
  /** @brief Participant list with ring order (ACDS -> Participants) */        \
  X(PACKET_TYPE_ACIP_PARTICIPANT_LIST, 6050, NULL, CLIENT_UNHANDLED, NULL,     \
    NULL)                                                                      \
  /** @brief Ring collect request (Participant -> Next Participant) */         \
  X(PACKET_TYPE_ACIP_RING_COLLECT, 6051, NULL, CLIENT_UNHANDLED, NULL, NULL)   \
  /* Host Negotiation & Migration Protocol (6060-6069) */                      \
  /* Used by discovery mode for dynamic host selection and failover */         \
                                                                               \
  /** @brief NETWORK_QUALITY exchange (unified packet for all quality metrics) \
   */                                                                          \
  X(PACKET_TYPE_ACIP_NETWORK_QUALITY, 6060, NULL, CLIENT_UNHANDLED, NULL,      \
    handle_acds_network_quality)                                               \
  /** @brief Host announcement (Participant -> ACDS, "I won negotiation") */   \
  X(PACKET_TYPE_ACIP_HOST_ANNOUNCEMENT, 6061, NULL, CLIENT_UNHANDLED, NULL,    \
    handle_acds_host_announcement)                                             \
  /** @brief Host designated (ACDS -> All Participants) */                     \
  X(PACKET_TYPE_ACIP_HOST_DESIGNATED, 6062, NULL, CLIENT_UNHANDLED, NULL,      \
    NULL)                                                                      \
  /** @brief Settings sync (Initiator -> Host -> All Participants) */          \
  X(PACKET_TYPE_ACIP_SETTINGS_SYNC, 6063, NULL, CLIENT_UNHANDLED, NULL, NULL)  \
  /** @brief Settings acknowledgment (Participant -> Initiator) */             \
  X(PACKET_TYPE_ACIP_SETTINGS_ACK, 6064, NULL, CLIENT_UNHANDLED, NULL, NULL)   \
  /** @brief Host lost notification - lightweight (Participant -> ACDS) */     \
  X(PACKET_TYPE_ACIP_HOST_LOST, 6065, NULL, CLIENT_UNHANDLED, NULL,            \
    handle_acds_host_lost)                                                     \
  /** @brief Future host elected announcement (Quorum Leader -> ACDS -> All    \
     Participants) */                                                          \
  X(PACKET_TYPE_ACIP_FUTURE_HOST_ELECTED, 6066, NULL, CLIENT_UNHANDLED, NULL,  \
    NULL)                                                                      \
  /** @brief Participant joined notification (ACDS -> Existing Participants)   \
   */                                                                          \
  X(PACKET_TYPE_ACIP_PARTICIPANT_JOINED, 6067, NULL, CLIENT_IGNORE, NULL,      \
    NULL)                                                                      \
  /** @brief Participant left notification (ACDS -> Remaining Participants) */ \
  X(PACKET_TYPE_ACIP_PARTICIPANT_LEFT, 6068, NULL, CLIENT_IGNORE, NULL, NULL)  \
  /* Bandwidth Testing (6070-6071) */                                          \
  /* Used for measuring network bandwidth during NAT quality detection */      \
                                                                               \
  /** @brief Bandwidth test request (Client -> ACDS) */                        \
  X(PACKET_TYPE_ACIP_BANDWIDTH_TEST, 6070, NULL, CLIENT_UNHANDLED, NULL, NULL) \
  /** @brief Bandwidth test results (ACDS -> Client) */                        \
  X(PACKET_TYPE_ACIP_BANDWIDTH_RESULT, 6071, NULL, CLIENT_UNHANDLED, NULL,     \
    NULL)                                                                      \
                                                                               \
  /** @brief Broadcast acknowledgment for reliable delivery */                 \
  X(PACKET_TYPE_ACIP_BROADCAST_ACK, 6075, NULL, CLIENT_UNHANDLED, NULL, NULL)  \
  /** @brief Consensus handoff between discovery and session hosts. */         \
  X(PACKET_TYPE_CONSENSUS_HANDOFF, 6090, NULL, CLIENT_UNHANDLED, NULL,         \
    handle_acds_handoff)                                                       \
  /* Ring Consensus Protocol (6100-6104) */                                    \
  /* Used for collecting statistics and coordinating ring-based consensus */   \
                                                                               \
  /** @brief Ring member list announcement (ACDS -> All Participants) */       \
  X(PACKET_TYPE_RING_MEMBERS, 6100, NULL, CLIENT_UNHANDLED, NULL, NULL)        \
  /** @brief Start statistics collection phase (Coordinator -> All             \
   * Participants)                                                             \
   */                                                                          \
  X(PACKET_TYPE_STATS_COLLECTION_START, 6101, NULL, CLIENT_UNHANDLED, NULL,    \
    NULL)                                                                      \
  /** @brief Statistics update during collection phase (Participant -> Next    \
     Participant) */                                                           \
  X(PACKET_TYPE_STATS_UPDATE, 6102, NULL, CLIENT_UNHANDLED, NULL, NULL)        \
  /** @brief Final election result (Quorum Leader -> All Participants) */      \
  X(PACKET_TYPE_RING_ELECTION_RESULT, 6103, NULL, CLIENT_UNHANDLED, NULL,      \
    NULL)                                                                      \
  /** @brief Acknowledgment of statistics update (Participant -> Sender) */    \
  X(PACKET_TYPE_STATS_ACK, 6104, NULL, CLIENT_UNHANDLED, NULL, NULL)           \
  /* Discovery Service Keepalive (6190-6199) */                                \
                                                                               \
  /** @brief Discovery server ping (keepalive) */                              \
  X(PACKET_TYPE_ACIP_DISCOVERY_PING, 6190, NULL, CLIENT_UNHANDLED, NULL, NULL) \
  /** @brief Generic error response (Discovery Server -> Client) */            \
  X(PACKET_TYPE_ACIP_ERROR, 6199, NULL, CLIENT_UNHANDLED, NULL, NULL)

#define ASCIICHAT_DECLARE_PACKET(name, value, legacy, client, server,          \
                                 discovery)                                    \
  name = value,
typedef enum {
  ASCIICHAT_PACKET_ROUTES(ASCIICHAT_DECLARE_PACKET)
} packet_type_t;
#undef ASCIICHAT_DECLARE_PACKET
