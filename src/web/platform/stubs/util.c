/**
 * @file
 * @ingroup wasm_platform
 * @brief Utility stubs for WASM/Emscripten (backtrace, localtime)
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/debug/backtrace.h>
#include <libplatform/filesystem.h>
#include <libplatform/keyboard.h>
#include <libplatform/terminal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void platform_backtrace_print(int skip_frames,
                              void (*write_line)(const char *, void *),
                              void *context) {
  (void)skip_frames;
  (void)write_line;
  (void)context;
}

void platform_directory_list_destroy(platform_directory_list_t *list) {
  if (list) {
    list->candidates = NULL;
    list->count = 0;
  }
}

// Backtrace stubs (not supported in WASM)
int platform_backtrace(void **buffer, int size) {
  (void)buffer;
  (void)size;
  return 0; // No backtrace support in WASM
}

void platform_print_backtrace_symbols(const char *label, char **symbols,
                                      int count, int skip_frames,
                                      int max_frames,
                                      backtrace_frame_filter_t filter) {
  (void)label;
  (void)symbols;
  (void)count;
  (void)skip_frames;
  (void)max_frames;
  (void)filter;
  // No-op - backtrace not supported in WASM
}

void platform_print_backtrace(int skip_frames) {
  (void)skip_frames;
  // No-op - backtrace not supported in WASM
}

// Localtime stub
int platform_localtime(const time_t *timer, struct tm *result) {
  if (!timer || !result) {
    return ERROR_INVALID_PARAM;
  }
  // Use thread-safe localtime_r for both WASM and native builds
  // IMPORTANT: localtime() is NOT thread-safe and causes deadlocks in threaded
  // WASM builds
  if (localtime_r(timer, result) != NULL) {
    return ASCIICHAT_OK;
  }
  return ERROR_PLATFORM_INIT;
}

// Isatty stub
int platform_isatty(int fd) {
  (void)fd;
  return 1; // Always true for the browser terminal
}

// Error state management
void platform_clear_error_state(void) {
  // No-op - error state is thread-local, nothing to clear in WASM
}

// Temp directory stub
bool platform_get_temp_dir(char *temp_dir, size_t path_size) {
  if (!temp_dir || path_size == 0) {
    return false;
  }
  platform_strlcpy(temp_dir, "/tmp", path_size);
  return true;
}

// Prompt stub
bool platform_prompt_yes_no(const char *question, bool default_yes) {
  (void)question;
  return default_yes; // Always return default in WASM
}

bool platform_prompt_yes_no_timeout(const char *question, bool default_yes,
                                    unsigned timeout_seconds) {
  (void)timeout_seconds;
  return platform_prompt_yes_no(question, default_yes);
}

// Error handling stub
int platform_get_last_error(void) {
  return 0; // No system error in WASM
}

// Path utility stubs
const char *platform_get_home_dir(void) {
  return "/home"; // WASM virtual filesystem home
}

void platform_normalize_path_separators(char *path) {
  // No-op - WASM uses forward slashes (Unix-style)
  (void)path;
}

// Config directory stub
char *platform_get_config_dir(const char *app_name) {
  const char *dir_name = (app_name && app_name[0] != '\0')
                             ? app_name
                             : platform_application_config()->config_directory;
  size_t len = strlen("/config/") + strlen(dir_name) + 2;
  char *dir = malloc(len);
  if (!dir) {
    return NULL;
  }
  snprintf(dir, len, "/config/%s/", dir_name);
  return dir;
}

// Current working directory stub
bool platform_get_cwd(char *cwd, size_t path_size) {
  if (!cwd || path_size == 0) {
    return false;
  }
  platform_strlcpy(cwd, "/", path_size);
  return true;
}

// Path comparison stub (case-sensitive on WASM)
int platform_path_strcasecmp(const char *a, const char *b, size_t n) {
  return strncmp(a, b, n); // Case-sensitive on WASM
}

// File type check stub
int platform_is_regular_file(const char *path) {
  (void)path;
  return 0; // No file system access in WASM mirror mode
}

/** @} */
