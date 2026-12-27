/**
 * @file
 * @ingroup session
 * @brief Server-side H.265 decoding pipeline
 */

/**
 * @weakgroup session
 * @{
 */

#include "server.h"
#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/common/limits.h>
#include <ascii-chat/debug/named.h>
#include <ascii-chat/network/packet/packet.h>
#include <ascii-chat/video/h265/decoder.h>
#include <ascii-chat/video/rgba/video_frame.h>
#include <stdlib.h>
#include <string.h>

#define H265_SERVER_MAX_DIMENSION 16384u
#define H265_RGBA_BYTES_PER_PIXEL 4u

typedef struct {
  uint32_t client_id;
  h265_decoder_t *decoder;
  uint16_t last_width;
  uint16_t last_height;
  bool in_use;
  /**
   */
} h265_client_decoder_t;

/**
 * @brief The useful part of h265 client decoder is in `client_id`, `decoder`,
 * `last_width`, `last_height`: together they describe what is pending, who owns
 * it, and how much data is valid. Keep the object with its parent operation and
 * use the parent cleanup path.
 * @brief h265 server context keeps the values that move through the subsystem:
 * `active_client_count`. Some members are pointers into caller- or
 * subsystem-owned memory, so lifetime follows the API that populated them
 * rather than the struct copy itself.
 */
typedef struct h265_server_context {
  h265_client_decoder_t clients[MAX_CLIENTS];
  uint32_t active_client_count;
} h265_server_context_t;

h265_server_context_t *h265_server_context_create(void) {
  h265_server_context_t *ctx =
      SAFE_CALLOC(1, sizeof(h265_server_context_t), h265_server_context_t *);
  if (!ctx) {
    SET_ERRNO(ERROR_MEMORY, "Failed to allocate server context");
    return NULL;
  }

  for (int i = 0; i < MAX_CLIENTS; i++) {
    ctx->clients[i].in_use = false;
  }
  ctx->active_client_count = 0;

  log_info("H.265 server context created (max %d clients)", MAX_CLIENTS);
  return ctx;
}

void h265_server_context_destroy(h265_server_context_t *ctx) {
  if (!ctx)
    return;

  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (ctx->clients[i].in_use && ctx->clients[i].decoder) {
      h265_decoder_destroy(ctx->clients[i].decoder);
    }
  }
  SAFE_FREE(ctx);
}

h265_server_client_t *h265_server_get_client_decoder(h265_server_context_t *ctx,
                                                     uint32_t client_id) {
  if (!ctx) {
    SET_ERRNO(ERROR_INTERNAL, "Invalid server context");
    return NULL;
  }

  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (ctx->clients[i].in_use && ctx->clients[i].client_id == client_id) {
      return (h265_server_client_t *)&ctx->clients[i];
    }
  }

  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (!ctx->clients[i].in_use) {
      h265_decoder_t *decoder = h265_decoder_create();
      if (!decoder) {
        SET_ERRNO(ERROR_MEDIA_INIT, "Failed to create decoder for client %u",
                  client_id);
        return NULL;
      }

      ctx->clients[i].client_id = client_id;
      ctx->clients[i].decoder = decoder;
      ctx->clients[i].in_use = true;
      ctx->clients[i].last_width = 0;
      ctx->clients[i].last_height = 0;
      ctx->active_client_count++;

      log_debug("Created H.265 decoder for client %u", client_id);
      return (h265_server_client_t *)&ctx->clients[i];
    }
  }

  SET_ERRNO(ERROR_INTERNAL, "No free decoder slots (max %d clients)",
            MAX_CLIENTS);
  return NULL;
}

asciichat_error_t
h265_server_decode_and_convert(h265_server_client_t *client,
                               const uint8_t *h265_packet, size_t packet_size,
                               uint8_t **output_rgba, uint16_t *output_width,
                               uint16_t *output_height, size_t *output_size) {
  if (!client || !h265_packet || !output_rgba || !output_width ||
      !output_height || !output_size) {
    return SET_ERRNO(ERROR_INTERNAL, "Invalid arguments to decode_and_convert");
  }

  *output_rgba = NULL;
  if (packet_size <= 5 || packet_size > MAX_PACKET_SIZE) {
    return SET_ERRNO(ERROR_NETWORK_SIZE, "Invalid H.265 packet size: %zu",
                     packet_size);
  }

  const uint16_t width =
      (uint16_t)(((uint32_t)h265_packet[1] << 8U) | (uint32_t)h265_packet[2]);
  const uint16_t height =
      (uint16_t)(((uint32_t)h265_packet[3] << 8U) | (uint32_t)h265_packet[4]);
  if (!width || !height || width > H265_SERVER_MAX_DIMENSION ||
      height > H265_SERVER_MAX_DIMENSION ||
      width >
          VIDEO_FRAME_BUFFER_MAX_SIZE / H265_RGBA_BYTES_PER_PIXEL / height) {
    return SET_ERRNO(ERROR_NETWORK_SIZE, "Unsupported H.265 frame size: %ux%u",
                     width, height);
  }

  h265_client_decoder_t *client_dec = (h265_client_decoder_t *)client;
  if (!client_dec->decoder || !client_dec->in_use) {
    return SET_ERRNO(ERROR_INTERNAL, "Invalid client decoder state");
  }

  const size_t pixels = (size_t)width * height;
  size_t luma_size = pixels;
  uint8_t *luma = buffer_alloc(NULL, luma_size);
  if (!luma)
    return ERROR_MEMORY;

  asciichat_error_t result =
      h265_decode(client_dec->decoder, h265_packet, packet_size, output_width,
                  output_height, luma, &luma_size);

  if (result != ASCIICHAT_OK) {
    buffer_release(luma);
    return result;
  }

  const size_t rgba_size = pixels * H265_RGBA_BYTES_PER_PIXEL;
  uint8_t *rgba = buffer_alloc(NULL, rgba_size);
  if (!rgba) {
    buffer_release(luma);
    return ERROR_MEMORY;
  }

  for (size_t i = 0; i < luma_size; ++i) {
    uint8_t *pixel = rgba + i * H265_RGBA_BYTES_PER_PIXEL;
    pixel[0] = luma[i];
    pixel[1] = luma[i];
    pixel[2] = luma[i];
    pixel[3] = 255;
  }
  buffer_release(luma);

  *output_rgba = rgba;
  *output_size = rgba_size;
  client_dec->last_width = *output_width;
  client_dec->last_height = *output_height;

  return ASCIICHAT_OK;
}

void h265_server_remove_client(h265_server_context_t *ctx, uint32_t client_id) {
  if (!ctx)
    return;

  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (ctx->clients[i].in_use && ctx->clients[i].client_id == client_id) {
      if (ctx->clients[i].decoder) {
        h265_decoder_destroy(ctx->clients[i].decoder);
        ctx->clients[i].decoder = NULL;
      }
      ctx->clients[i].in_use = false;
      ctx->active_client_count--;
      log_debug("Removed H.265 decoder for client %u", client_id);
      return;
    }
  }
}

void h265_server_client_get_stats(h265_server_client_t *client,
                                  uint64_t *total_frames, uint64_t *keyframes,
                                  uint16_t *last_width, uint16_t *last_height) {
  if (!client)
    return;

  h265_client_decoder_t *client_dec = (h265_client_decoder_t *)client;
  if (!client_dec->decoder)
    return;

  h265_decoder_get_stats(client_dec->decoder, total_frames, keyframes,
                         last_width, last_height);
}

/** @} */
