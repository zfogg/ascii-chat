/**
 * @weakgroup video
 * @{
 */

/**
 * @file
 * @ingroup video
 */

#pragma once
#include <ascii-chat/api.h>
#include <ascii-chat/video/rgba/image.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct test_pattern test_pattern_t;

/** Independent, reusable RGB renderer. Time is elapsed milliseconds, not frame
 * count. */
ASCIICHAT_API asciichat_error_t test_pattern_create(int width, int height,
                                                    test_pattern_t **out);
ASCIICHAT_API asciichat_error_t test_pattern_resize(test_pattern_t *pattern,
                                                    int width, int height);
ASCIICHAT_API asciichat_error_t test_pattern_render(test_pattern_t *pattern,
                                                    int index, double time_ms,
                                                    bool cadence);
/** Reusable RGBA view for browser upload; invalidated by resize/destroy. */
ASCIICHAT_API const uint8_t *test_pattern_rgba(test_pattern_t *pattern);
ASCIICHAT_API image_t *test_pattern_image(test_pattern_t *pattern);
ASCIICHAT_API void test_pattern_destroy(test_pattern_t *pattern);

#ifdef __cplusplus
}
#endif

/** @} */
