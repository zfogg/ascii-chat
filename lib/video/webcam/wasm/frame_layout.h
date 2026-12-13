#pragma once

#include <ascii-chat/util/image.h>

static inline asciichat_error_t
webcam_wasm_rgba_size(size_t width, size_t height, size_t *out_size) {
  asciichat_error_t result = image_validate_dimensions(width, height);
  if (result != ASCIICHAT_OK)
    return result;
  return image_calc_total_allocation(width, height, 0, 4, out_size);
}
