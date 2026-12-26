/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/video/h265/encoder.h>

asciichat_error_t h265_encode(h265_encoder_t *, uint16_t, uint16_t,
                              const uint8_t *, uint8_t *, size_t *) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "H.265 encoding unavailable in the browser mirror");
}

void h265_encoder_destroy(h265_encoder_t *) {}

asciichat_error_t h265_encoder_flush(h265_encoder_t *, uint8_t *,
                                     size_t *output_size) {
  if (!output_size) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "H.265 encoder flush requires an output size");
  }
  *output_size = 0;
  return ASCIICHAT_OK;
}

void h265_encoder_request_keyframe(h265_encoder_t *) {}

/** @} */
