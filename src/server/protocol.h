/**
 * @weakgroup server_protocol
 * @{
 */

/**
 * @file
 * @ingroup server_protocol network
 * @brief Server packet processing and protocol implementation
 */
#pragma once

#include "client.h"

#ifdef __cplusplus
extern "C" {
#endif

// Packet handling functions
void handle_image_frame_packet(client_info_t *client, const void *data,
                               size_t len);
void handle_image_frame_h264_packet(client_info_t *client, const void *data,
                                    size_t len);
void handle_image_frame_h265_packet(client_info_t *client, const void *data,
                                    size_t len);
void handle_audio_batch_packet(client_info_t *client, const void *data,
                               size_t len);
void handle_audio_opus_batch_packet(client_info_t *client, const void *data,
                                    size_t len);
void handle_audio_opus_packet(client_info_t *client, const void *data,
                              size_t len);
void handle_audio_packet(client_info_t *client, const void *data, size_t len);
void handle_client_capabilities_packet(client_info_t *client, const void *data,
                                       size_t len);
void handle_size_packet(client_info_t *client, const void *data, size_t len);
void handle_ping_packet(client_info_t *client, const void *data, size_t len);
void handle_pong_packet(client_info_t *client, const void *data, size_t len);
void handle_client_join_packet(client_info_t *client, const void *data,
                               size_t len);
void handle_protocol_version_packet(client_info_t *client, const void *data,
                                    size_t len);
void handle_stream_start_packet(client_info_t *client, const void *data,
                                size_t len);
void handle_stream_stop_packet(client_info_t *client, const void *data,
                               size_t len);
void handle_client_leave_packet(client_info_t *client, const void *data,
                                size_t len);
void handle_remote_log_packet_from_client(client_info_t *client,
                                          const void *data, size_t len);

void disconnect_client_for_bad_data(client_info_t *client, const char *format,
                                    ...);

// Protocol utility functions
int send_server_state_to_client(client_info_t *client);
void broadcast_clear_console_to_all_clients(void);

asciichat_error_t handle_runtime_settings(client_info_t *client,
                                          const void *data, size_t length);

#ifdef __cplusplus
}
#endif

/** @} */
