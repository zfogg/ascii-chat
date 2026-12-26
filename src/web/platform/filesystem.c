/**
 * @file
 * @ingroup wasm_platform
 * @brief Filesystem abstraction for WASM
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/debug/named.h>
#include <ascii-chat/log/log.h>
#include <fcntl.h>
#include <libplatform/filesystem.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>

// File operations - basic WASM stubs
FILE *platform_fopen(const char *name, const char *filename, const char *mode) {
  if (!name) {
    return NULL;
  }
  FILE *stream = fopen(filename, mode); // Use standard fopen
  if (stream) {
    int fd = fileno(stream);
    if (fd >= 0) {
      NAMED_REGISTER_FD(fd, name);
    }
  }
  return stream;
}

FILE *platform_tmpfile(void) { return tmpfile(); }

int platform_mkdir_recursive(const char *path, int mode) {
  (void)path;
  (void)mode;
  return ERROR_PLATFORM_INIT; // Not implemented for WASM
}

int platform_find_config_file(const char *filename,
                              config_file_list_t *list_out) {
  (void)filename;
  if (list_out) {
    list_out->files = NULL;
    list_out->count = 0;
    list_out->capacity = 0;
  }
  return ASCIICHAT_OK; // No config files in WASM
}

void config_file_list_destroy(config_file_list_t *list) {
  (void)list;
  // No-op
}

// File descriptor operations
// NOTE: platform_write is NOT defined here - it's provided by
// lib/platform/wasm/system.c which has the xterm.js override for browser output

ssize_t platform_read(int fd, void *buf, size_t count) {
  return read(fd, buf, count);
}

int platform_open(const char *name, const char *pathname, int flags, ...) {
  if (!name) {
    return -1;
  }

  // Handle optional mode parameter for O_CREAT
  int fd = -1;
  int mode = 0;
  if (flags & 0x0200) { // O_CREAT flag value
    va_list args;
    va_start(args, flags);
    mode = va_arg(args, int);
    va_end(args);
    fd = open(pathname, flags, mode);
  } else {
    fd = open(pathname, flags);
  }

  if (fd >= 0) {
    NAMED_REGISTER_FD(fd, name);
    log_dev("Opened file descriptor %d for %s at path %s", fd, name, pathname);
  }

  return fd;
}

int platform_close(int fd) { return close(fd); }

int platform_access(const char *pathname, int mode) {
  (void)pathname;
  (void)mode;
  return -1; // Not accessible in WASM
}

char *platform_get_data_dir(const char *app_name) {
  (void)app_name;
  return NULL; // No data directory in WASM
}

int platform_get_data_dir_candidates(const char *install_prefix,
                                     platform_directory_list_t *list_out) {
  (void)install_prefix;
  if (!list_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "list_out cannot be NULL");
  }
  list_out->candidates = NULL;
  list_out->count = 0;
  return ASCIICHAT_OK;
}

/** @} */
