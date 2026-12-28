/**
 * @weakgroup wasm_bindings
 * @{
 */

/**
 * @file
 * @ingroup wasm_bindings
 */

/** Browser-facing C interface implemented in mirror.c. */
#pragma once

#include <ascii-chat/video/anim/digital_rain.h>
#include <ascii-chat/video/ascii/render/render.h>
#include <ascii-chat/video/face_follow.h>
#include <ascii-chat/video/rgba/image.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mirror_render_context {
  digital_rain_t *digital_rain;
  double last_rain_update_time;
  uint32_t frame_count;
  ascii_stabilizer_t stabilizer;
  image_t *resize_workspace;
  rgb_pixel_t *rgb_workspace;
  size_t rgb_workspace_pixels;
  unsigned char *rain_face_results;
  unsigned char *rain_face_bgr;
  face_follow_rect_t rain_faces[FACE_FOLLOW_MAX_DETECTIONS];
  size_t rain_face_count;
  uint32_t rain_face_frame_counter;
  int source_width, source_height, output_width, output_height;
  int renderer_mode, render_mode, palette_type, contain;
  int color_filter;
  uint64_t palette_hash;
  bool palette_explicit, flip_x, flip_y;
  bool has_frame;
} mirror_render_context_t;

mirror_render_context_t *mirror_render_context_create(void);
void mirror_render_context_destroy(mirror_render_context_t *context);
void mirror_render_context_reset(mirror_render_context_t *context);
int mirror_init(void);
char *mirror_convert_frame(mirror_render_context_t *context, uint8_t *rgba_data,
                           int src_width, int src_height, int contain);
void mirror_submit_audio_samples(mirror_render_context_t *context,
                                 const float *samples, int count, int source);
char *mirror_render_audio_visualization(mirror_render_context_t *context,
                                        unsigned int width, unsigned int height,
                                        int source);

void mirror_cleanup(void);

#ifdef __cplusplus
}
#endif

/** @} */
