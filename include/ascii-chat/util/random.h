/**
 * @weakgroup util
 * @{
 */

/**
 * @file
 * @ingroup util
 */

#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/common/error_codes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Select a seed from UTF-8 bytes, or from the clock if text is NULL.
 * Call at startup before starting work that consumes random values.
 */
ASCIICHAT_API void ascii_random_seed(const char *text);

/** Initialize an embedded instance once. NULL selects a clock seed. */
asciichat_error_t ascii_random_seed_once(const char *text, size_t length);

/** Whether startup selected an explicit seed. */
bool ascii_random_seed_is_explicit(void);

/** Derive a key for an independent non-cryptographic stream. */
uint64_t ascii_random_stream(uint64_t domain);

/** Sample an independent stream at an index without shared mutable state. */
uint32_t ascii_random_at(uint64_t stream, uint64_t index);

/** Replace a clock timestamp with a fixed frame-based timestamp when seeded. */
uint64_t ascii_random_animation_time(uint64_t *frame, unsigned fps,
                                     uint64_t now_ns);

/** Sample a float in [0, 1) using 24 exactly representable random bits. */
static inline float ascii_random_unit(uint64_t stream, uint64_t index) {
  return (float)(ascii_random_at(stream, index) >> 8) * (1.0f / 16777216.0f);
}

#ifdef __cplusplus
}
#endif

/** @} */
