/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/video/h265/encoder.h>

h265_encoder_t *h265_encoder_create(uint16_t, uint16_t) {
  SET_ERRNO(ERROR_NOT_SUPPORTED, "H.265 encoding unavailable in the browser");
  return NULL;
}

/** @} */
