#pragma once

#include <ascii-chat/video/rgba/image.h>

/* Resize to a terminal viewport with two-to-one cell aspect correction.
 * Contain preserves the destination's letterbox pixels. Cover crops the source.
 */
void ascii_resize_viewport(const image_t *source, image_t *dest, ssize_t cols,
                           ssize_t rows, bool contain);
