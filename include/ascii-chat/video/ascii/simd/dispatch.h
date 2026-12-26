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
#include <libplatform/cpu.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** RGB24 to rounded BT.601 luminance. Exactly count pixels are read/written. */
typedef void (*simd_luminance_fn)(const uint8_t *rgb, uint8_t *out,
                                  size_t count);
/**
 * @brief simd backend keeps the values that move through the subsystem: `name`,
 * `required_features`, `luminance`. Some members are pointers into caller- or
 * subsystem-owned memory, so lifetime follows the API that populated them
 * rather than the struct copy itself.
 */
typedef struct {
  const char *name;
  uint32_t required_features;
  simd_luminance_fn luminance;
} simd_backend_t;

/** Select only from compiled implementations whose requirements are satisfied.
 */
const simd_backend_t *simd_select_backend(uint32_t features);
/** Immutable dispatch table cached per thread; no startup constructors
 * required. */
ASCIICHAT_API const simd_backend_t *simd_backend(void);
void simd_luminance_scalar(const uint8_t *rgb, uint8_t *out, size_t count);
void simd_luminance_sse2(const uint8_t *rgb, uint8_t *out, size_t count);
void simd_luminance_ssse3(const uint8_t *rgb, uint8_t *out, size_t count);
void simd_luminance_avx2(const uint8_t *rgb, uint8_t *out, size_t count);
void simd_luminance_neon(const uint8_t *rgb, uint8_t *out, size_t count);
void simd_luminance_sve(const uint8_t *rgb, uint8_t *out, size_t count);

#ifdef __cplusplus
}
#endif

/** @} */
