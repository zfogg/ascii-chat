/**
 * @file
 * @ingroup wasm_bindings
 */

/**
 * @weakgroup wasm_bindings
 * @{
 */

#include "capture.h"
#include <ascii-chat/common.h>
#include <emscripten.h>
#include <options/options.h>
#include <stdckdint.h>
#include <stdint.h>

/* Uploads carry pixels, not remote flip preferences. Resolve orientation from
 * the same C option store used by local rendering, before any upload codec. */
int browser_capture_transform_required(void) {
  return GET_OPTION(flip_x) || GET_OPTION(flip_y);
}

int browser_capture_transform_rgba(uint8_t *pixels, int width, int height) {
  size_t count, bytes;
  if (!pixels || width <= 0 || height <= 0 || ckd_mul(&count, width, height) ||
      ckd_mul(&bytes, count, 4)) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Invalid browser capture pixels or dimensions");
    return -1;
  }
  bool flip_x = GET_OPTION(flip_x), flip_y = GET_OPTION(flip_y);
  if (!flip_x && !flip_y)
    return 0;
  for (size_t i = 0; i < count; ++i) {
    size_t x = i % (size_t)width, y = i / (size_t)width;
    size_t target = (flip_y ? (size_t)height - 1 - y : y) * (size_t)width +
                    (flip_x ? (size_t)width - 1 - x : x);
    if (i >= target)
      continue;
    for (size_t channel = 0; channel < 4; ++channel) {
      uint8_t value = pixels[i * 4 + channel];
      pixels[i * 4 + channel] = pixels[target * 4 + channel];
      pixels[target * 4 + channel] = value;
    }
  }
  return 0;
}

/** @} */
