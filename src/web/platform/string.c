/**
 * @file
 * @ingroup wasm_platform
 * @brief String utility functions for WASM/Emscripten
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/asciichat_errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <string.h>

size_t platform_strlcpy(char *dst, const char *src, size_t size) {
  size_t src_len = strlen(src);

  if (size == 0) {
    return src_len;
  }

  size_t copy_len = (src_len >= size) ? size - 1 : src_len;
  memcpy(dst, src, copy_len);
  dst[copy_len] = '\0';

  return src_len;
}

size_t platform_strlcat(char *dst, const char *src, size_t size) {
  size_t dst_len = strlen(dst);
  size_t src_len = strlen(src);

  if (dst_len >= size) {
    return dst_len + src_len;
  }

  size_t remaining = size - dst_len;
  size_t copy_len = (src_len >= remaining) ? remaining - 1 : src_len;
  memcpy(dst + dst_len, src, copy_len);
  dst[dst_len + copy_len] = '\0';

  return dst_len + src_len;
}

int platform_strcasecmp(const char *s1, const char *s2) {
  // Use standard strcasecmp (available in WASM)
  return strcasecmp(s1, s2);
}

int platform_asprintf(char **strp, const char *fmt, ...) {
  // Use standard asprintf (available in WASM/Emscripten)
  va_list args;
  va_start(args, fmt);
  int ret = vasprintf(strp, fmt, args);
  va_end(args);
  return ret;
}

char *platform_strdup(const char *s) {
  // Use standard strdup (available in WASM)
  return strdup(s);
}

int platform_memcpy(void *dest, size_t dest_size, const void *src,
                    size_t count) {
  if (!dest || !src) {
    return ERROR_INVALID_PARAM;
  }
  if (count > dest_size) {
    return ERROR_INVALID_PARAM; // Buffer overflow protection
  }
  memcpy(dest, src, count);
  return ASCIICHAT_OK;
}

int platform_memset(void *dest, size_t dest_size, int ch, size_t count) {
  if (!dest) {
    return ERROR_INVALID_PARAM;
  }
  if (count > dest_size) {
    return ERROR_INVALID_PARAM; // Buffer overflow protection
  }
  memset(dest, ch, count);
  return ASCIICHAT_OK;
}

int platform_vsnprintf(char *str, size_t size, const char *format, va_list ap) {
  return vsnprintf(str, size, format, ap);
}

int platform_strncasecmp(const char *s1, const char *s2, size_t n) {
  return strncasecmp(s1, s2, n);
}

int platform_strcpy(char *dest, size_t dest_size, const char *src) {
  if (!dest || !src) {
    return ERROR_INVALID_PARAM;
  }
  if (dest_size == 0) {
    return ERROR_INVALID_PARAM;
  }

  size_t src_len = strlen(src);
  if (src_len >= dest_size) {
    return ERROR_INVALID_PARAM;
  }

  strncpy(dest, src, dest_size - 1);
  dest[dest_size - 1] = '\0';
  return ASCIICHAT_OK;
}

int platform_strncpy(char *dest, size_t dest_size, const char *src,
                     size_t count) {
  if (!dest || !src || dest_size == 0 || count >= dest_size)
    return ERROR_INVALID_PARAM;
  memcpy(dest, src, count);
  dest[count] = '\0';
  return ASCIICHAT_OK;
}

/** @} */
