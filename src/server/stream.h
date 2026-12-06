/**
 * @weakgroup server_stream
 * @{
 */

/**
 * @file
 * @ingroup server_stream
 * @brief Multi-client video mixing and ASCII frame generation
 */
#pragma once

#include "client.h"
#include <ascii-chat/network/network.h>
#include <ascii-chat/network/packet/packet.h>
#include <libplatform/atomic.h>

#ifdef __cplusplus
extern "C" {
#endif

// Global shutdown flag
extern atomic_t g_should_exit;

// Stream mixing and sending functions
char *create_mixed_ascii_frame_for_client(const char *target_client_id, unsigned short width, unsigned short height, bool wants_stretch, size_t *out_size, bool *out_grid_changed,
                                          int *out_sources_count, acip_render_settings_t *out_rendering);

// Check if any clients are currently sending video
bool any_clients_sending_video(void);

// Queue management for streaming (video now uses double buffer directly)

// Legacy frame cache removed - using video_frame.c double buffering only

#ifdef __cplusplus
}
#endif

/** @} */
