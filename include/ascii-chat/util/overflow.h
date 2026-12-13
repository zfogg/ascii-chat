#pragma once

/**
 * @file
 * @ingroup util
 */

/**
 * @brief ✅ Safe Integer Arithmetic and Overflow Detection
 * @addtogroup util
 * @{
 *
 * Safe arithmetic operations that detect and handle integer overflow/underflow
 * without undefined behavior. Essential for buffer size calculations and
 * dimension validations to prevent security issues and crashes.
 *
 * CORE FEATURES:
 * ==============
 * - Safe multiplication with overflow detection
 * - Safe addition with overflow detection
 * - Checked size calculations (width * height * depth)
 * - Clear error reporting
 *
 * MOTIVATION:
 * ===========
 * Integer overflow in buffer size calculations is a common source of:
 * - Buffer overflows (security vulnerability)
 * - Crashes due to undersized allocations
 * - Silent memory corruption
 *
 * USAGE:
 * ======
 * // Safe multiplication
 * size_t result;
 * if (checked_size_mul(width, height, &result) != ASCIICHAT_OK) {
 *     log_error("Dimension overflow: %zu x %zu", width, height);
 *     return ERROR_OVERFLOW;
 * }
 * uint8_t *buffer = SAFE_MALLOC(result, uint8_t *);
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date December 2025
 */

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
#include <stdckdint.h>
#endif

#include "../common.h"
#include "bytes.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Overflow Prediction Functions
 * ============================================================================
 */

/**
 * @brief Predict if multiplication would overflow
 * @param a First operand
 * @param b Second operand
 * @return true if a * b would overflow size_t, false otherwise
 *
 * Reports whether the mathematical product fits in size_t.
 *
 * @par Example
 * @code
 * if (size_mul_would_overflow(1920, 1080)) {
 *     log_error("Image too large");
 *     return ERROR_OVERFLOW;
 * }
 * @endcode
 *
 * @ingroup util
 */
static inline bool size_mul_would_overflow(size_t a, size_t b) {
  size_t product;
  return bytes_safe_size_mul(a, b, &product);
}

/**
 * @brief Predict if addition would overflow
 * @param a First operand
 * @param b Second operand
 * @return true if a + b would overflow size_t, false otherwise
 *
 * Reports whether the mathematical sum fits in size_t.
 *
 * @par Example
 * @code
 * if (size_add_would_overflow(buffer_size, extra_bytes)) {
 *     log_error("Total size too large");
 *     return ERROR_OVERFLOW;
 * }
 * @endcode
 *
 * @ingroup util
 */
static inline bool size_add_would_overflow(size_t a, size_t b) {
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
  size_t sum;
  return ckd_add(&sum, a, b);
#else
  return b > SIZE_MAX - a;
#endif
}

/* ============================================================================
 * Checked Arithmetic Operations
 * ============================================================================
 */

/**
 * @brief Safely multiply two size_t values
 * @param a First operand
 * @param b Second operand
 * @param result Pointer to store result (only valid if function returns
 * ASCIICHAT_OK)
 * @return ASCIICHAT_OK on success, nonzero on overflow
 *
 * Multiplies two size_t values, returning the result through the output
 * parameter and an error code indicating success or overflow.
 *
 * @par Example
 * @code
 * size_t buffer_size;
 * asciichat_error_t err = checked_size_mul(width, height, &buffer_size);
 * if (err != ASCIICHAT_OK) {
 *     return err;  // Overflow detected
 * }
 * uint8_t *buffer = SAFE_MALLOC(buffer_size, uint8_t *);
 * @endcode
 *
 * @note result is only valid when function returns ASCIICHAT_OK
 *
 * @ingroup util
 */
static inline asciichat_error_t checked_size_mul(size_t a, size_t b,
                                                 size_t *result) {
  size_t product;
  if (bytes_safe_size_mul(a, b, &product))
    return 1;
  *result = product;
  return 0;
}

/**
 * @brief Safely add two size_t values
 * @param a First operand
 * @param b Second operand
 * @param result Pointer to store result (only valid if function returns
 * ASCIICHAT_OK)
 * @return ASCIICHAT_OK on success, nonzero on overflow
 *
 * Adds two size_t values, returning the result through the output
 * parameter and an error code indicating success or overflow.
 *
 * @par Example
 * @code
 * size_t total_size;
 * asciichat_error_t err = checked_size_add(header_size, payload_size,
 * &total_size); if (err != ASCIICHAT_OK) { return err;  // Overflow detected
 * }
 * @endcode
 *
 * @ingroup util
 */
static inline asciichat_error_t checked_size_add(size_t a, size_t b,
                                                 size_t *result) {
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
  size_t sum;
  if (ckd_add(&sum, a, b))
    return 1;
  *result = sum;
#else
  if (size_add_would_overflow(a, b))
    return 1;
  *result = a + b;
#endif
  return 0;
}

/**
 * @brief Safely multiply three size_t values (common for 3D calculations)
 * @param width First dimension
 * @param height Second dimension
 * @param depth Third dimension (bytes per pixel, etc.)
 * @param result Pointer to store result (only valid if function returns
 * ASCIICHAT_OK)
 * @return ASCIICHAT_OK on success, nonzero on overflow
 *
 * Common operation for calculating buffer sizes from dimensions:
 * buffer_size = width * height * depth
 *
 * @par Example
 * @code
 * // Calculate RGB image buffer size: width * height * 3
 * size_t buffer_size;
 * asciichat_error_t err = checked_size_mul3(width, height, 3, &buffer_size);
 * if (err != ASCIICHAT_OK) {
 *     log_error("Image dimensions %zu x %zu x 3 too large", width, height);
 *     return err;
 * }
 * @endcode
 *
 * @ingroup util
 */
static inline asciichat_error_t
checked_size_mul3(size_t width, size_t height, size_t depth, size_t *result) {
  size_t intermediate;
  if (bytes_safe_size_mul(width, height, &intermediate))
    return 1;
  return checked_size_mul(intermediate, depth, result);
}

/* ============================================================================
 * Unchecked Variants (For Performance-Critical Code)
 * ============================================================================
 */

/**
 * @brief Multiply with overflow check inline (macro form for tight loops)
 * @param a First operand
 * @param b Second operand
 * @return Product if no overflow, SIZE_MAX if would overflow
 *
 * Macro version of checked multiplication that returns SIZE_MAX on overflow.
 * Useful in performance-critical loops where you want to avoid function calls.
 *
 * @warning The result SIZE_MAX might be a valid product. Use the function
 *          version (checked_size_mul) for proper error handling in most code.
 *
 * @ingroup util
 */
static inline size_t size_mul_or_max(size_t a, size_t b) {
  size_t product;
  return checked_size_mul(a, b, &product) ? SIZE_MAX : product;
}
#define SIZE_MUL_SAFE(a, b) size_mul_or_max((a), (b))

/**
 * @brief Add with overflow check inline (macro form for tight loops)
 * @param a First operand
 * @param b Second operand
 * @return Sum if no overflow, SIZE_MAX if would overflow
 *
 * Macro version of checked addition that returns SIZE_MAX on overflow.
 *
 * @warning The result SIZE_MAX might be a valid sum. Use the function
 *          version (checked_size_add) for proper error handling in most code.
 *
 * @ingroup util
 */
static inline size_t size_add_or_max(size_t a, size_t b) {
  size_t sum;
  return checked_size_add(a, b, &sum) ? SIZE_MAX : sum;
}
#define SIZE_ADD_SAFE(a, b) size_add_or_max((a), (b))

/** @} */

#ifdef __cplusplus
}
#endif
