/* Editor fallback from gen_dispatch.config.json. CMake regenerates the build
 * and SDK copy. */
#pragma once

#include <ascii-chat/network/packet/types.h> // IWYU pragma: export

#define CLIENT_DISPATCH_EDITOR_FALLBACK 1
#define CLIENT_DISPATCH_HASH_SIZE 32
#define CLIENT_DISPATCH_HANDLER_COUNT 14

/* Each entry is (packet, number, handler, index, hash slot). */
#define CLIENT_DISPATCH_ENTRIES(X)                                             \
  X(PACKET_TYPE_PROTOCOL_VERSION, 1, handle_protocol_version_packet, 0, 1)     \
  X(PACKET_TYPE_IMAGE_FRAME, 3001, handle_image_frame_packet, 1, 25)           \
  X(PACKET_TYPE_AUDIO_BATCH, 4000, handle_audio_batch_packet, 2, 0)            \
  X(PACKET_TYPE_AUDIO_OPUS_BATCH, 4001, handle_audio_opus_batch_packet, 3, 2)  \
  X(PACKET_TYPE_CLIENT_JOIN, 5003, handle_client_join_packet, 4, 11)           \
  X(PACKET_TYPE_CLIENT_LEAVE, 5004, handle_client_leave_packet, 5, 12)         \
  X(PACKET_TYPE_STREAM_START, 5005, handle_stream_start_packet, 6, 13)         \
  X(PACKET_TYPE_STREAM_STOP, 5006, handle_stream_stop_packet, 7, 14)           \
  X(PACKET_TYPE_CLIENT_CAPABILITIES, 5000, handle_client_capabilities_packet,  \
    8, 8)                                                                      \
  X(PACKET_TYPE_PING, 5001, handle_ping_packet, 9, 9)                          \
  X(PACKET_TYPE_PONG, 5002, handle_pong_packet, 10, 10)                        \
  X(PACKET_TYPE_REMOTE_LOG, 2004, handle_remote_log_packet_from_client, 11,    \
    20)                                                                        \
  X(PACKET_TYPE_IMAGE_FRAME_H265, 3002, handle_image_frame_h265_packet, 12,    \
    26)                                                                        \
  X(PACKET_TYPE_IMAGE_FRAME_H264, 3003, handle_image_frame_h264_packet, 13, 27)
