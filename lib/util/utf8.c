/**
 * @file
 * @ingroup util
 * @brief 🔤 UTF-8 encoding and decoding with multi-byte character support
 *
 * Uses utf8proc Unicode library for accurate character-width computation
 * and UTF-8 handling.
 */

/**
 * @weakgroup util
 * @{
 */

#include <ascii-chat/util/utf8.h>

static const struct {
  uint32_t first;
  uint32_t last;
  const char *script;
} utf8_script_ranges[] = {
#include "unicode_script_data.inc"
};

const char *utf8_script(uint32_t codepoint) {
  size_t first = 0;
  size_t last = sizeof(utf8_script_ranges) / sizeof(utf8_script_ranges[0]);

  while (first < last) {
    const size_t middle = first + (last - first) / 2;
    if (codepoint < utf8_script_ranges[middle].first)
      last = middle;
    else if (codepoint > utf8_script_ranges[middle].last)
      first = middle + 1;
    else
      return utf8_script_ranges[middle].script;
  }

  return "Unknown";
}

#include "ascii-chat/asciichat_errno.h"
#include "ascii-chat/common/error_codes.h"
#include <ascii-chat-deps/utf8proc/utf8proc.h>
#include <ascii-chat/video/terminal/ansi.h>
#include <libplatform/terminal.h>
#include <limits.h>
#include <options/options.h>
#include <stdbool.h>
#include <stdckdint.h>
#include <stdio.h>
#include <string.h>

bool utf8_is_unspaced_script(uint32_t codepoint) {
  static const char *const scripts[] = {
      "Han", "Hiragana", "Katakana", "Khmer",
      "Lao", "Myanmar",  "Thai",     "Tibetan",
  };
  const char *script = utf8_script(codepoint);
  for (size_t i = 0; i < sizeof(scripts) / sizeof(scripts[0]); ++i)
    if (strcmp(script, scripts[i]) == 0)
      return true;
  return false;
}

bool utf8_is_whitespace(uint32_t codepoint) {
  const utf8proc_category_t category = utf8proc_category((int32_t)codepoint);
  return (codepoint >= '\t' && codepoint <= '\r') || codepoint == 0x85 ||
         (category >= UTF8PROC_CATEGORY_ZS && category <= UTF8PROC_CATEGORY_ZP);
}

bool utf8_ends_sentence(const char *text) {
  if (!text)
    return false;
  int32_t last = 0;
  size_t remaining = strlen(text);
  const uint8_t *cursor = (const uint8_t *)text;
  while (remaining) {
    int32_t cp;
    const utf8proc_ssize_t bytes =
        utf8proc_iterate(cursor, (utf8proc_ssize_t)remaining, &cp);
    if (bytes <= 0)
      return false;
    cursor += bytes;
    remaining -= (size_t)bytes;
    const utf8proc_category_t category = utf8proc_category(cp);
    if (!utf8_is_whitespace((uint32_t)cp) && category != UTF8PROC_CATEGORY_PE &&
        category != UTF8PROC_CATEGORY_PF && cp != '"' && cp != '\'')
      last = cp;
  }
  switch (last) {
  case '.':
  case '?':
  case '!':
  case 0x061f: // Arabic question mark
  case 0x0964: // Danda
  case 0x0965: // Double danda
  case 0x2026: // Ellipsis
  case 0x3002: // Ideographic full stop
  case 0xff01: // Fullwidth exclamation mark
  case 0xff0e: // Fullwidth full stop
  case 0xff1f: // Fullwidth question mark
    return true;
  default:
    return false;
  }
}

size_t utf8_boundary_after(const char *text, size_t length, size_t min_skip) {
  if (!text || length == 0)
    return 0;
  size_t offset = 0;
  while (offset < min_skip && offset < length) {
    utf8proc_int32_t codepoint = 0;
    const utf8proc_ssize_t step =
        utf8proc_iterate((const utf8proc_uint8_t *)(text + offset),
                         (utf8proc_ssize_t)(length - offset), &codepoint);
    offset += step > 0 ? (size_t)step : 1;
  }
  return offset;
}

bool utf8_output_enabled(void) {
  utf8_setting_t setting = GET_OPTION(force_utf8);
  return setting == UTF8_SETTING_TRUE ||
         (setting == UTF8_SETTING_AUTO && terminal_supports_utf8());
}

int utf8_decode(const uint8_t *s, uint32_t *codepoint) {
  utf8proc_int32_t decoded;
  utf8proc_ssize_t count = utf8proc_iterate(s, -1, &decoded);
  if (count < 0)
    return -1;
  *codepoint = (uint32_t)decoded;
  return (int)count;
}

// Width measurement and truncation share the same bounded token walk.
static size_t utf8_prefix_scan(const char *str, size_t max_bytes, int max_width,
                               int *width) {
  *width = 0;
  if (!str || max_bytes == 0 || max_width < 0) {
    return 0;
  }

  const char *p = str;
  const char *end = str + max_bytes;
  int previous_width = 0;
  while (p < end && *p) {
    if (*p == '\x1b') {
      const char *next = ansi_skip_escape(p, end);
      // Only complete CSI sequences are accepted; never emit a partial escape.
      if (next - p < 3 || p[1] != '[' || next[-1] < '@' || next[-1] > '~') {
        break;
      }
      if (next[-1] == 'b') {
        unsigned repeats = 0;
        const char *q = p + 2;
        while (q < next - 1 && *q >= '0' && *q <= '9') {
          unsigned digit = (unsigned)(*q++ - '0');
          if (ckd_mul(&repeats, repeats, 10) ||
              ckd_add(&repeats, repeats, digit))
            return (size_t)(p - str);
        }
        if (q != next - 1 || previous_width <= 0)
          break;
        if (!repeats)
          repeats = 1;
        if (repeats > (unsigned)((max_width - *width) / previous_width))
          break;
        *width += (int)repeats * previous_width;
      }
      p = next;
      continue;
    }

    utf8proc_int32_t codepoint;
    utf8proc_ssize_t len =
        utf8proc_iterate((const utf8proc_uint8_t *)p, end - p, &codepoint);
    if (len <= 0) {
      break;
    }
    int char_width = utf8proc_charwidth(codepoint);
    if (char_width < 0) {
      char_width = 0;
    }
    if (char_width > max_width - *width) {
      break;
    }
    *width += char_width;
    previous_width = char_width;
    p += len;
  }
  return (size_t)(p - str);
}

size_t utf8_prefix_bytes_for_width(const char *str, size_t max_bytes,
                                   int max_width) {
  int width;
  return utf8_prefix_scan(str, max_bytes, max_width, &width);
}

int utf8_display_width(const char *str) {
  return utf8_display_width_n(str, str ? strlen(str) : 0);
}

int utf8_display_width_n(const char *str, size_t max_bytes) {
  int width;
  utf8_prefix_scan(str, max_bytes, INT_MAX, &width);
  return width;
}

size_t utf8_char_count(const char *str) {
  if (!str) {
    SET_ERRNO(ERROR_INVALID_PARAM, "str is NULL");
    return SIZE_MAX;
  }

  size_t count = 0;
  const uint8_t *p = (const uint8_t *)str;
  while (*p) {
    uint32_t codepoint;
    int decode_len = utf8_decode(p, &codepoint);
    if (decode_len < 0) {
      return SIZE_MAX; // Invalid UTF-8
    }
    count++;
    p += decode_len;
  }
  return count;
}

bool utf8_is_valid(const char *str) {
  if (!str) {
    SET_ERRNO(ERROR_INVALID_PARAM, "str is NULL");
    return false;
  }
  // Reuse utf8_char_count to validate without duplicating loop
  return utf8_char_count(str) != SIZE_MAX;
}

bool utf8_is_ascii_only(const char *str) {
  if (!str) {
    SET_ERRNO(ERROR_INVALID_PARAM, "str is NULL");
    return false;
  }

  // Fast path: Check if all bytes are in ASCII range (0x00-0x7F)
  // ASCII characters are 0x00-0x7F (single byte, high bit clear)
  // Multi-byte UTF-8 has continuation bytes with high bit set (10xxxxxx
  // pattern) So if all bytes have high bit clear, it's guaranteed ASCII-only
  const unsigned char *p = (const unsigned char *)str;
  while (*p) {
    if (((unsigned int)*p & ~0x7FU) != 0) {
      return false; // Non-ASCII byte found (high bit set)
    }
    p++;
  }
  return true;
}

size_t utf8_to_codepoints(const char *str, uint32_t *out_codepoints,
                          size_t max_codepoints) {
  if (!str || !out_codepoints || max_codepoints == 0) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "str is NULL or out_codepoints is NULL or max_codepoints is 0");
    return 0;
  }

  size_t count = 0;
  const uint8_t *p = (const uint8_t *)str;
  while (*p && count < max_codepoints) {
    uint32_t codepoint;
    int decode_len = utf8_decode(p, &codepoint);
    if (decode_len < 0) {
      return SIZE_MAX; // Invalid UTF-8
    }
    out_codepoints[count++] = codepoint;
    p += decode_len;
  }
  return count;
}

int utf8_next_char_bytes(const char *str, size_t max_bytes) {
  if (!str || max_bytes == 0) {
    SET_ERRNO(ERROR_INVALID_PARAM, "str is NULL or max_bytes is 0");
    return -1;
  }

  // Use utf8proc_iterate to get byte length of next character
  utf8proc_int32_t codepoint;
  utf8proc_ssize_t len = utf8proc_iterate(
      (const utf8proc_uint8_t *)str, (utf8proc_ssize_t)max_bytes, &codepoint);

  if (len <= 0) {
    return -1; // Invalid UTF-8 or end of string
  }

  return (int)len;
}

/* ============================================================================
 * UTF-8 String Search Functions
 * ========================================================================== */

/**
 * @brief Case-insensitive substring search with full Unicode support
 *
 * Uses utf8proc for Unicode case folding according to Unicode standard.
 * This properly handles all Unicode scripts including Greek, Cyrillic,
 * accented characters, and more.
 */
const char *utf8_strcasestr(const char *haystack, const char *needle) {
  if (!haystack || !needle) {
    SET_ERRNO(ERROR_INVALID_PARAM, "invalid params");
    return NULL;
  }

  // Empty needle matches at start of haystack
  if (needle[0] == '\0') {
    return haystack;
  }

  // Get lengths
  size_t haystack_len = strlen(haystack);
  size_t needle_len = strlen(needle);

  if (needle_len > haystack_len) {
    return NULL;
  }

  // Case-fold both strings using utf8proc
  // UTF8PROC_CASEFOLD performs Unicode case folding
  // UTF8PROC_STABLE ensures stable output
  // UTF8PROC_COMPOSE normalizes composed characters
  utf8proc_option_t options =
      (utf8proc_option_t)((unsigned int)UTF8PROC_CASEFOLD |
                          (unsigned int)UTF8PROC_STABLE |
                          (unsigned int)UTF8PROC_COMPOSE);

  // Case-fold the needle (pattern to search for)
  utf8proc_uint8_t *needle_folded = NULL;
  utf8proc_ssize_t needle_folded_len =
      utf8proc_map((const utf8proc_uint8_t *)needle,
                   (utf8proc_ssize_t)needle_len, &needle_folded, options);

  if (needle_folded_len < 0 || !needle_folded) {
    // Invalid UTF-8 in needle
    if (needle_folded) {
      free(needle_folded);
    }
    return NULL;
  }

  // Try each position in haystack
  const char *haystack_pos = haystack;
  while (*haystack_pos != '\0') {
    // Calculate remaining haystack length
    size_t remaining = haystack_len - (size_t)(haystack_pos - haystack);

    if (remaining < needle_len) {
      // Not enough characters left to match
      break;
    }

    // Case-fold the current haystack window
    utf8proc_uint8_t *haystack_folded = NULL;
    utf8proc_ssize_t haystack_folded_len =
        utf8proc_map((const utf8proc_uint8_t *)haystack_pos,
                     (utf8proc_ssize_t)needle_len, &haystack_folded, options);

    if (haystack_folded_len >= 0 && haystack_folded) {
      // Compare case-folded strings
      if ((size_t)haystack_folded_len == (size_t)needle_folded_len &&
          memcmp(haystack_folded, needle_folded, (size_t)needle_folded_len) ==
              0) {
        // Match found!
        free(haystack_folded);
        free(needle_folded);
        return haystack_pos;
      }
      free(haystack_folded);
    }

    // Move to next UTF-8 character in haystack
    utf8proc_int32_t codepoint;
    utf8proc_ssize_t bytes = utf8proc_iterate(
        (const utf8proc_uint8_t *)haystack_pos, -1, &codepoint);
    if (bytes <= 0) {
      // Invalid UTF-8, move by one byte
      haystack_pos++;
    } else {
      haystack_pos += bytes;
    }
  }

  free(needle_folded);
  return NULL;
}

/**
 * @brief Write UTF-8 string to file with ASCII lowercase conversion
 *
 * Converts ASCII uppercase to lowercase while preserving all UTF-8 multi-byte
 * sequences unchanged. This ensures proper handling of emoji and non-ASCII
 * characters while still performing ASCII case conversion.
 */
void utf8_write_lowercase(FILE *output, const char *text) {
  if (!text) {
    return;
  }

  for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
    // Check if this is the start of a multi-byte UTF-8 sequence
    if (*p >= 0xC0) {
      // Multi-byte UTF-8 character - copy as-is without modification
      fputc(*p, output);
      // Copy continuation bytes (0x80-0xBF)
      while (p[1] >= 0x80 && p[1] < 0xC0) {
        fputc(*++p, output);
      }
    } else if (*p >= 'A' && *p <= 'Z') {
      // ASCII uppercase - convert to lowercase
      fputc(*p + 32, output);
    } else {
      // ASCII lowercase or control character - copy as-is
      fputc(*p, output);
    }
  }
}

/** @} */
