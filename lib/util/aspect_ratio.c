/**
 * @file
 * @ingroup util
 * @brief 📐 Terminal cell aspect ratio calculations for accurate image
 * dimension scaling
 */

/**
 * @weakgroup util
 * @{
 */

#include <ascii-chat/util/aspect_ratio.h>

#include <math.h>

#define CHAR_ASPECT 2.0 // terminal cell height divided by width

// Clamp before narrowing. The upper bound itself can round up when converted
// to double, so return the integer bound when the two compare equal.
static ssize_t bounded_dimension(double dimension, ssize_t limit) {
  if (dimension >= (double)limit)
    return limit;
  return dimension < 1.0 ? 1 : (ssize_t)dimension;
}

void aspect_ratio(ssize_t img_w, ssize_t img_h, ssize_t width, ssize_t height,
                  bool stretch, ssize_t *out_width, ssize_t *out_height) {
  if (!out_width || !out_height)
    return;
  if (img_w <= 0 || img_h <= 0 || (!stretch && (width <= 0 || height <= 0))) {
    *out_width = *out_height = 1;
    return;
  }
  if (stretch) {
    *out_width = width;
    *out_height = height;
    return;
  }

  double aspect = (double)img_w / (double)img_h * CHAR_ASPECT;
  double width_at_full_height = round((double)height * aspect);
  if (width_at_full_height <= (double)width) {
    *out_width = bounded_dimension(width_at_full_height, width);
    *out_height = height;
  } else {
    *out_width = width;
    *out_height = bounded_dimension(round((double)width / aspect), height);
  }
}

static void fit_pixels(ssize_t img_w, ssize_t img_h, ssize_t width,
                       ssize_t height, bool round_to_nearest,
                       ssize_t *out_width, ssize_t *out_height) {
  double aspect = (double)img_w / (double)img_h;
  double height_at_full_width = (double)width / aspect;
  height_at_full_width = round_to_nearest ? round(height_at_full_width)
                                          : floor(height_at_full_width);
  if (height_at_full_width <= (double)height) {
    *out_width = width;
    *out_height = bounded_dimension(height_at_full_width, height);
  } else {
    double fitted_width = (double)height * aspect;
    *out_width = bounded_dimension(
        round_to_nearest ? round(fitted_width) : fitted_width, width);
    *out_height = height;
  }
}

void aspect_ratio2(ssize_t img_w, ssize_t img_h, ssize_t target_w,
                   ssize_t target_h, ssize_t *out_width, ssize_t *out_height) {
  if (!out_width || !out_height)
    return;
  if (img_w <= 0 || img_h <= 0 || target_w <= 0 || target_h <= 0) {
    *out_width = *out_height = 1;
    return;
  }
  fit_pixels(img_w, img_h, target_w, target_h, false, out_width, out_height);
}

void calculate_fit_dimensions_pixel(int img_width, int img_height,
                                    int max_width, int max_height,
                                    int *out_width, int *out_height) {
  if (!out_width || !out_height || img_width <= 0 || img_height <= 0) {
    if (out_width)
      *out_width = max_width;
    if (out_height)
      *out_height = max_height;
    return;
  }
  if (max_width <= 0 || max_height <= 0) {
    *out_width = *out_height = 1;
    return;
  }
  ssize_t width, height;
  fit_pixels(img_width, img_height, max_width, max_height, true, &width,
             &height);
  *out_width = (int)width;
  *out_height = (int)height;
}

/** @} */
