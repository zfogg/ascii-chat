#pragma once

/**
 * @file
 * @ingroup util
 */

/**
 * @brief 📊 String Formatting Utilities
 * @addtogroup util
 * @{
 *
 * This header provides utilities for formatting various data types into
 * human-readable strings. Functions handle byte counts, sizes, and other
 * numeric values with appropriate units and formatting.
 *
 * CORE FEATURES:
 * ==============
 * - Byte count formatting with units (B, KB, MB, GB, TB)
 * - Human-readable size strings
 * - Automatic unit selection based on value
 * - Fixed decimal precision
 * - Buffer overflow protection
 *
 * BYTE FORMATTING:
 * ===============
 * Byte counts are formatted with appropriate binary units:
 * - Bytes (B): 0-1023 bytes
 * - Kilobytes (KB): 1024-1048575 bytes
 * - Megabytes (MB): 1048576-1073741823 bytes
 * - Gigabytes (GB): 1073741824-1099511627775 bytes
 * - Terabytes (TB): 1099511627776 and above
 *
 * @note All formatting functions ensure buffer overflow protection.
 * @note Output strings are null-terminated.
 * @note Decimal precision is fixed (2 decimal places for units >= KB).
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date October 2025
 */

#include <inttypes.h>
#include <libplatform/api.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Byte Formatting Functions
 * @{
 */

/**
 * @brief Format byte count into human-readable string
 * @param bytes Number of bytes to format
 * @param out Output buffer for formatted string (must not be NULL)
 * @param out_capacity Size of output buffer (must be > 0)
 *
 * Formats a byte count into a human-readable string with appropriate units.
 * Automatically selects the appropriate unit (B, KB, MB, GB, TB, PB, EB) based
 * on the value. Units step up at 80% of the next tier to avoid awkward
 * transitions. Uses binary units (1024-based) for calculations.
 *
 * FORMATTING RULES (threshold at 80% of next unit):
 * - 0-819 bytes: "N B" (e.g., "512 B")
 * - 819-839,339 bytes: "N.NN KB" (e.g., "0.80 KB")
 * - 839,339-858,993,459 bytes: "N.NN MB" (e.g., "0.80 MB")
 * - 858,993,459-879,609,302,015 bytes: "N.NN GB" (e.g., "0.80 GB")
 * - 879,609,302,015-900,719,925,374,591 bytes: "N.NN TB" (e.g., "0.80 TB")
 * - 900,719,925,374,591-921,737,309,184,883,711 bytes: "N.NN PB" (e.g., "0.80
 * PB")
 * - 921,737,309,184,883,711 and above: "N.NN EB" (e.g., "0.80 EB")
 *
 * @note Output buffer should be at least 32 bytes to accommodate all formats.
 * @note Function truncates output if buffer is too small.
 * @note Decimal precision is 2 places for units >= KB.
 * @note Uses binary units (1024-based), not decimal (1000-based).
 *
 * @par Example
 * @code
 * char buf[64];
 * format_bytes_pretty(512, buf, sizeof(buf));         // "512 B"
 * format_bytes_pretty(819, buf, sizeof(buf));         // "819 B" (just below KB
 * threshold) format_bytes_pretty(820, buf, sizeof(buf));         // "0.80 KB"
 * (at 80% of 1 KB) format_bytes_pretty(1048576, buf, sizeof(buf));     // "1.00
 * MB" (at 100% of 1 MB) format_bytes_pretty(838860, buf, sizeof(buf));      //
 * "0.80 MB" (at 80% of 1 MB) format_bytes_pretty(1125899906842624, buf,
 * sizeof(buf)); // "1.00 PB" format_bytes_pretty(1152921504606846976ULL, buf,
 * sizeof(buf)); // "1.00 EB"
 * @endcode
 *
 * @ingroup util
 */
PLATFORM_API void format_bytes_pretty(size_t bytes, char *out,
                                      size_t out_capacity);

/** @} */

/** Format a decimal count with lowercase k/m/b/t/p/e suffixes.
 * Uses at most one rounded decimal place, omitting a trailing .0.
 * Values below 1,000 stay exact; rounded 1,000-unit values promote a tier.
 * Output is NUL-terminated when capacity is nonzero; NULL output is ignored.
 */
static inline void format_number_compact(uint64_t value, char *out,
                                         size_t out_capacity) {
  if (!out || !out_capacity) {
    return;
  }
  static const char suffixes[] = "kmbtpe";
  if (value < 1000) {
    (void)snprintf(out, out_capacity, "%" PRIu64, value);
    return;
  }
  uint64_t scale = 1000;
  size_t unit = 0;
  while (unit + 1 < sizeof(suffixes) - 1 && value / scale >= 1000) {
    scale *= 1000;
    ++unit;
  }
  uint64_t whole = value / scale;
  uint64_t step = scale / 10;
  uint64_t fraction = (value % scale + step / 2) / step;
  if (fraction == 10) {
    ++whole;
    fraction = 0;
  }
  if (whole == 1000 && unit + 1 < sizeof(suffixes) - 1) {
    whole = 1;
    ++unit;
  }
  if (fraction) {
    (void)snprintf(out, out_capacity, "%" PRIu64 ".%" PRIu64 "%c", whole,
                   fraction, suffixes[unit]);
  } else {
    (void)snprintf(out, out_capacity, "%" PRIu64 "%c", whole, suffixes[unit]);
  }
}

#ifdef __cplusplus
}
#endif
