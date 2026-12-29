/**
 * @file
 * @ingroup network
 * @brief Update checker implementation with GitHub API and cache management
 */

/**
 * @weakgroup network
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define NETWORK_UPDATE_CHECKER_LINE_BUFFER_SIZE 512
#define NETWORK_UPDATE_CHECKER_LATEST_TAG_BUFFER_SIZE 64
#define NETWORK_UPDATE_CHECKER_LINE_SHORT_BUFFER_SIZE 256
#define NETWORK_UPDATE_CHECKER_SUGGESTION_BUFFER_SIZE 512

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/network/dns.h>
#include <ascii-chat/network/http/client/client.h>
#include <ascii-chat/network/platform.h>
#include <ascii-chat/network/update_checker.h>
#include <ascii-chat/options/service.h>
#include <ascii-chat/util/path.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/version.h>
#include <libplatform/atomic.h>
#include <libplatform/filesystem.h>
#include <libplatform/socket.h>
#include <libplatform/system.h>
#include <recast/closure.h>
#include <recast/defer.h>

#include <yyjson.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Cache file is stored in ~/.config/ascii-chat/last_update_check
#define UPDATE_CHECK_CACHE_FILENAME "last_update_check"

// Check is fresh if < 7 days old
#define UPDATE_CHECK_CACHE_MAX_AGE_SECONDS (7 * 24 * 60 * 60)

// DNS timeout for connectivity check

// GitHub API endpoint
#define GITHUB_API_HOSTNAME "api.github.com"
#define GITHUB_RELEASES_PATH "/repos/zfogg/ascii-chat/releases/latest"

static void trim_line_ending(char *line) {
  if (!line) {
    return;
  }

  size_t len = strlen(line);
  while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
    line[--len] = '\0';
  }
}

/**
 * @brief Get cache file path
 * @return Allocated string with cache file path (caller must free)
 */
static char *get_cache_file_path(void) {
  // An explicit cache directory is useful for isolated automation and portable
  // launches; normal installations continue using the platform config path.
  const char *override_dir = SAFE_GETENV("ASCII_CHAT_UPDATE_CACHE_DIR");
  char *config_dir = NULL;
  if (override_dir && override_dir[0]) {
    SAFE_STRDUP(config_dir, override_dir);
  } else {
    /* libplatform returns this string from the platform allocator. Copy it
     * into ascii-chat-owned storage before the common cleanup path, because
     * SAFE_FREE may use mimalloc while libplatform deliberately uses the
     * regular C allocator. */
    char *platform_config_dir = get_config_dir();
    if (platform_config_dir) {
      SAFE_STRDUP(config_dir, platform_config_dir);
      free(platform_config_dir);
    }
  }
  if (!config_dir) {
    log_error("Failed to get config directory for update check cache");
    return NULL;
  }

  // The config directory may not exist on a first run. Create it before any
  // caller attempts to open the cache file for writing.
  if (platform_mkdir_recursive(config_dir, 0700) != ASCIICHAT_OK) {
    log_warn("Failed to create update check config directory: %s", config_dir);
  }

  // Build cache file path
  size_t path_len =
      strlen(config_dir) + strlen(UPDATE_CHECK_CACHE_FILENAME) + 2;
  char *cache_path = SAFE_MALLOC(path_len, char *);
  size_t dir_len = strlen(config_dir);
  const char *separator = dir_len && (config_dir[dir_len - 1] == '/' ||
                                      config_dir[dir_len - 1] == '\\')
                              ? ""
                              : "/";
  snprintf(cache_path, path_len, "%s%s%s", config_dir, separator,
           UPDATE_CHECK_CACHE_FILENAME);
  SAFE_FREE(config_dir);

  return cache_path;
}

asciichat_error_t update_check_load_cache(update_check_result_t *result) {
  if (!result) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL result pointer");
  }

  memset(result, 0, sizeof(*result));

  char *cache_path = get_cache_file_path();
  if (!cache_path) {
    return SET_ERRNO(ERROR_FILE_OPERATION,
                     "Could not determine cache file path");
  }
  defer(SAFE_FREE(cache_path));

  /* A cache miss is expected on first launch.  Check existence through the
   * platform layer before opening so Windows does not turn the missing file
   * into a stale errno-stack notification. */
  if (platform_access(cache_path, PLATFORM_ACCESS_EXISTS) != 0)
    return ASCIICHAT_OK;

  FILE *f = platform_fopen("file_stream", cache_path, "r");
  if (!f) {
    const char *error_msg = file_read_error_message(cache_path);
    return SET_ERRNO(ERROR_FILE_OPERATION, "%s", error_msg);
  }
  defer(SAFE_FCLOSE(f));

  // Read line 1: timestamp
  char line[NETWORK_UPDATE_CHECKER_LINE_BUFFER_SIZE];
  if (!fgets(line, sizeof(line), f)) {
    return SET_ERRNO(ERROR_FILE_OPERATION,
                     "Failed to read timestamp from cache");
  }

  // Parse timestamp safely with error checking
  errno = 0;
  char *endptr = NULL;
  long long timestamp_ll = strtoll(line, &endptr, 10);
  if (errno != 0 || endptr == line) {
    log_error("Failed to parse timestamp from cache: invalid value '%s'", line);
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid timestamp in cache file");
  }
  result->last_check_time = (time_t)timestamp_ll;

  // Read line 2: latest version (may be empty if check failed)
  if (fgets(line, sizeof(line), f)) {
    trim_line_ending(line);
    SAFE_STRNCPY(result->latest_version, line, sizeof(result->latest_version));
  }

  // Read line 3: latest SHA (may be empty if check failed)
  if (fgets(line, sizeof(line), f)) {
    trim_line_ending(line);
    SAFE_STRNCPY(result->latest_sha, line, sizeof(result->latest_sha));
  }

  // Read line 4: release URL. This field is required in the current cache
  // format; an older or partially-written cache must be refreshed.
  if (!fgets(line, sizeof(line), f)) {
    SAFE_FCLOSE(f);
    // Treat a legacy cache exactly like a missing cache. Close the file before
    // removing it so this also works on Windows, where open files cannot be
    // deleted.
    (void)remove(cache_path);
    return SET_ERRNO(ERROR_FORMAT, "Update cache format is obsolete");
  }
  trim_line_ending(line);
  SAFE_STRNCPY(result->release_url, line, sizeof(result->release_url));

  // Older four-line cache files remain valid; they simply have no dismissal.
  if (fgets(line, sizeof(line), f)) {
    result->dismissed_until = (time_t)strtoll(line, NULL, 10);
  }

  SAFE_FCLOSE(f);

  // Fill in current version/SHA
  SAFE_STRNCPY(result->current_version, ASCII_CHAT_VERSION_STRING,
               sizeof(result->current_version));
  SAFE_STRNCPY(result->current_sha, ASCII_CHAT_GIT_COMMIT_HASH,
               sizeof(result->current_sha));

  // Determine if update is available using version comparison (if we have
  // cached data)
  if (result->latest_version[0] != '\0') {
    semantic_version_t current_ver = version_parse(result->current_version);
    semantic_version_t latest_ver = version_parse(result->latest_version);

    if (current_ver.valid && latest_ver.valid) {
      int cmp = version_compare(latest_ver, current_ver);
      result->update_available =
          (cmp > 0); // Update available if latest > current
      result->check_succeeded = true;
    } else {
      // Cache contains invalid version data - delete it
      log_warn("Update cache contains invalid version data (current:%s, "
               "latest:%s) - deleting corrupted cache",
               result->current_version, result->latest_version);
      if (remove(cache_path) != 0) {
        log_warn("Failed to delete corrupted cache file: %s", cache_path);
      }
      return SET_ERRNO(ERROR_FORMAT, "Corrupted cache file deleted");
    }
  }

  return ASCIICHAT_OK;
}

asciichat_error_t update_check_save_cache(const update_check_result_t *result) {
  if (!result) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL result pointer");
  }

  char *cache_path = get_cache_file_path();
  if (!cache_path) {
    return SET_ERRNO(ERROR_FILE_OPERATION,
                     "Could not determine cache file path");
  }
  defer(SAFE_FREE(cache_path));

  FILE *f = platform_fopen("file_stream", cache_path, "w");
  if (!f) {
    const char *error_msg = file_write_error_message(cache_path);
    return SET_ERRNO(ERROR_FILE_OPERATION, "%s", error_msg);
  }

  // Write timestamp
  fprintf(f, "%lld\n", (long long)result->last_check_time);

  // Write version (may be empty if check failed)
  fprintf(f, "%s\n", result->latest_version);

  // Write SHA (may be empty if check failed)
  fprintf(f, "%s\n", result->latest_sha);

  // Write the release URL so cached notifications retain the exact GitHub
  // source returned by the API.
  fprintf(f, "%s\n", result->release_url);
  fprintf(f, "%lld\n", (long long)result->dismissed_until);

  fclose(f);
  return ASCIICHAT_OK;
}

bool update_check_is_cache_fresh(const update_check_result_t *result) {
  if (!result || result->last_check_time == 0) {
    return false;
  }

  time_t now = time(NULL);
  time_t age = now - result->last_check_time;

  return (age < UPDATE_CHECK_CACHE_MAX_AGE_SECONDS);
}

void update_check_dismiss_for_a_week(update_check_result_t *result) {
  if (!result) {
    return;
  }
  result->dismissed_until = time(NULL) + UPDATE_CHECK_CACHE_MAX_AGE_SECONDS;
  (void)update_check_save_cache(result);
}

bool update_check_is_dismissed(const update_check_result_t *result) {
  return result && result->dismissed_until > time(NULL);
}

/**
 * @brief Parse GitHub releases API response using yyjson
 * @param json JSON response body
 * @param[out] tag_name Latest release tag (e.g., "v0.9.0")
 * @param tag_size Size of tag_name buffer
 * @param[out] html_url Release page URL
 * @param url_size Size of html_url buffer
 * @return true if parsing succeeded, false otherwise
 */
static bool parse_github_release_json(const char *json, char *tag_name,
                                      size_t tag_size, char *html_url,
                                      size_t url_size) {
  if (!json) {
    return false;
  }

  yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
  if (!doc) {
    log_error("Failed to parse GitHub API response as JSON");
    return false;
  }

  yyjson_val *root = yyjson_doc_get_root(doc);
  yyjson_obj_iter iter;
  bool valid = yyjson_obj_iter_init(root, &iter);
  yyjson_obj_iter url_iter = iter;
  yyjson_val *tag = valid ? yyjson_obj_iter_get(&iter, "tag_name") : NULL;
  yyjson_val *url = valid ? yyjson_obj_iter_get(&url_iter, "html_url") : NULL;

  bool ok = false;
  if (yyjson_is_str(tag) && yyjson_is_str(url)) {
    SAFE_STRNCPY(tag_name, yyjson_get_str(tag), tag_size);
    SAFE_STRNCPY(html_url, yyjson_get_str(url), url_size);
    ok = true;
  } else {
    if (!yyjson_is_str(tag)) {
      log_error("Failed to parse tag_name from GitHub API response");
    }
    if (!yyjson_is_str(url)) {
      log_error("Failed to parse html_url from GitHub API response");
    }
  }

  yyjson_doc_free(doc);
  return ok;
}

// A cache miss is resolved by a fresh check and must not cover the update
// dialog.
static asciichat_error_t load_optional_cache(update_check_result_t *result) {
  asciichat_errno_scope_t scope = errno_scope_begin();
  bool previous = errno_notifications_suppress(true);
  asciichat_error_t error = update_check_load_cache(result);
  errno_notifications_suppress(previous);
  errno_scope_end(scope, ASCIICHAT_ERRNO_HANDLED);
  return error;
}

bool update_check_try_fresh_cache(update_check_result_t *result) {
  return result && load_optional_cache(result) == ASCIICHAT_OK &&
         update_check_is_cache_fresh(result);
}

asciichat_error_t update_check_verify_release_url_with_probe(
    const char *release_url, update_check_url_probe_fn probe, void *user_data) {
  if (!release_url || !release_url[0] || !probe) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid release URL or probe callback");
  }

  const char *prefix = "https://";
  size_t prefix_len = strlen(prefix);
  if (strncmp(release_url, prefix, prefix_len) != 0) {
    return SET_ERRNO(ERROR_FORMAT, "Release URL must use https://: %s",
                     release_url);
  }

  const char *host_start = release_url + prefix_len;
  const char *slash = strchr(host_start, '/');
  size_t host_len = slash ? (size_t)(slash - host_start) : strlen(host_start);
  if (host_len == 0 || host_len >= HOSTNAME_BUFFER_SIZE) {
    return SET_ERRNO(ERROR_FORMAT, "Invalid hostname in release URL: %s",
                     release_url);
  }

  char hostname[HOSTNAME_BUFFER_SIZE];
  memcpy(hostname, host_start, host_len);
  hostname[host_len] = '\0';

  const char *path = slash ? slash : "/";
  if (!probe(hostname, path, user_data)) {
    return SET_ERRNO(ERROR_NETWORK,
                     "Release URL returned HTTP error (404 or unreachable): %s",
                     release_url);
  }

  return ASCIICHAT_OK;
}

asciichat_error_t update_check_verify_release_url(const char *release_url) {
  closure(https_probe, bool,
          (const char *hostname, const char *path, void *user_data), (), {
            (void)user_data;
            char *body = https_get(hostname, path);
            if (!body) {
              return false;
            }
            SAFE_FREE(body);
            return true;
          });
  return update_check_verify_release_url_with_probe(release_url, https_probe,
                                                    NULL);
}

asciichat_error_t update_check_perform(update_check_result_t *result) {
  if (!result) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "NULL result pointer");
  }

  update_check_result_t cached = {0};
  bool have_cached = load_optional_cache(&cached) == ASCIICHAT_OK;
  memset(result, 0, sizeof(*result));

  // Fill in current version and SHA
  SAFE_STRNCPY(result->current_version, ASCII_CHAT_VERSION_STRING,
               sizeof(result->current_version));
  SAFE_STRNCPY(result->current_sha, ASCII_CHAT_GIT_COMMIT_HASH,
               sizeof(result->current_sha));
  result->last_check_time = time(NULL);

#ifndef NDEBUG
  // Deterministic local seam for PTY smoke coverage. Release builds never
  // consult it, and ordinary debug runs continue through the network path.
  const char *test_latest =
      SAFE_GETENV("ASCII_CHAT_TEST_UPDATE_LATEST_VERSION");
  if (test_latest && test_latest[0]) {
    log_info("Checking for updates from GitHub releases...");
    SAFE_STRNCPY(result->latest_version, test_latest,
                 sizeof(result->latest_version));
    const char *test_slow = SAFE_GETENV("ASCII_CHAT_TEST_UPDATE_SLOW");
    if (test_slow && strcmp(test_slow, "1") == 0)
      platform_sleep_ms(1000);
    const char *test_gate = SAFE_GETENV("ASCII_CHAT_TEST_UPDATE_GATE");
    if (test_gate && test_gate[0]) {
      uint64_t deadline = time_get_ns() + 30 * NS_PER_SEC_INT;
      while (platform_access(test_gate, PLATFORM_ACCESS_EXISTS) != 0 &&
             time_get_ns() < deadline)
        platform_sleep_ms(10);
    }
    SAFE_STRNCPY(result->release_url,
                 "https://github.com/zfogg/ascii-chat/releases/latest",
                 sizeof(result->release_url));
    result->check_succeeded = true;
    semantic_version_t current_ver = version_parse(result->current_version);
    semantic_version_t latest_ver = version_parse(result->latest_version);
    result->update_available = current_ver.valid && latest_ver.valid &&
                               version_compare(latest_ver, current_ver) > 0;
    if (have_cached &&
        strcmp(cached.latest_version, result->latest_version) == 0) {
      result->dismissed_until = cached.dismissed_until;
    }
    const char *explicit_cache_dir = SAFE_GETENV("ASCII_CHAT_UPDATE_CACHE_DIR");
    if (explicit_cache_dir && explicit_cache_dir[0]) {
      (void)update_check_save_cache(result);
    }
    return ASCIICHAT_OK;
  }
#endif

  // Fetch latest release from GitHub API
  log_info("Checking for updates from GitHub releases...");
  char *response = https_get(GITHUB_API_HOSTNAME, GITHUB_RELEASES_PATH);
  if (!response) {
    log_warn("Failed to fetch GitHub releases API (timeout or network error)");
    // Don't save cache on network failure — retry next startup
    result->check_succeeded = false;
    return SET_ERRNO(ERROR_NETWORK, "Failed to fetch GitHub releases");
  }

  defer(SAFE_FREE(response));

  // Parse JSON response
  char latest_tag[NETWORK_UPDATE_CHECKER_LATEST_TAG_BUFFER_SIZE] = {0};
  char release_url[NETWORK_UPDATE_CHECKER_RELEASE_URL_BUFFER_SIZE] = {0};

  if (!parse_github_release_json(response, latest_tag, sizeof(latest_tag),
                                 release_url, sizeof(release_url))) {
    log_error("Failed to parse GitHub API response");
    // Don't save cache on parse failure — retry next startup
    result->check_succeeded = false;
    return SET_ERRNO(ERROR_FORMAT, "Failed to parse GitHub API JSON");
  }

  // Verify that the release URL itself is reachable (not 404) before
  // presenting or caching it to the user.
  asciichat_error_t url_err = update_check_verify_release_url(release_url);
  if (url_err != ASCIICHAT_OK) {
    log_error("Refusing unreachable/404 release URL: %s", release_url);
    result->check_succeeded = false;
    result->update_available = false;
    return url_err;
  }

  // Fill in result
  SAFE_STRNCPY(result->latest_version, latest_tag,
               sizeof(result->latest_version));
  SAFE_STRNCPY(result->release_url, release_url, sizeof(result->release_url));
  result->latest_sha[0] = '\0';
  result->check_succeeded = true;
  if (have_cached &&
      strcmp(cached.latest_version, result->latest_version) == 0) {
    result->dismissed_until = cached.dismissed_until;
  }

  // Compare versions semantically
  semantic_version_t current_ver = version_parse(result->current_version);
  semantic_version_t latest_ver = version_parse(result->latest_version);

  if (!current_ver.valid || !latest_ver.valid) {
    log_warn("Failed to parse version strings for comparison (current: %s, "
             "latest: %s)",
             result->current_version, result->latest_version);
    result->update_available = false;
  } else {
    int cmp = version_compare(latest_ver, current_ver);
    result->update_available =
        (cmp > 0); // Update available if latest > current
  }

  if (result->update_available) {
    log_info("Update available: %s → %s", result->current_version,
             result->latest_version);
  } else {
    log_info("Already on latest version: %s", result->current_version);
  }

  // Save to cache
  update_check_save_cache(result);

  return ASCIICHAT_OK;
}

/**
 * @brief Check if binary path contains Homebrew markers
 */
#ifndef _WIN32
static bool is_homebrew_install(void) {
  // Check if binary is in Homebrew Cellar directory
  char exe_path[PLATFORM_MAX_PATH_LENGTH];
  if (!platform_get_executable_path(exe_path, sizeof(exe_path))) {
    return false;
  }

  return (strstr(exe_path, "/Cellar/ascii-chat") != NULL ||
          strstr(exe_path, "/opt/homebrew/") != NULL ||
          strstr(exe_path, "/usr/local/Cellar/") != NULL);
}

/**
 * @brief Check if system is Arch Linux
 */
static bool is_arch_linux(void) {
#ifdef __linux__
  // Check /etc/os-release for Arch
  FILE *f = platform_fopen("file_stream", "/etc/os-release", "r");
  if (!f) {
    return false;
  }

  char line[NETWORK_UPDATE_CHECKER_LINE_SHORT_BUFFER_SIZE];
  bool is_arch = false;
  while (fgets(line, sizeof(line), f)) {
    if (strstr(line, "ID=arch") || strstr(line, "ID=\"arch\"")) {
      is_arch = true;
      break;
    }
  }

  fclose(f);
  return is_arch;
#else
  return false;
#endif
}
#endif

install_method_t update_check_detect_install_method(void) {
#if defined(ASCIICHAT_INSTALLED_BY_HOMEBREW)
  return INSTALL_METHOD_HOMEBREW;
#elif defined(ASCIICHAT_INSTALLED_BY_SCOOP)
  return INSTALL_METHOD_SCOOP;
#elif defined(ASCIICHAT_INSTALLED_BY_AUR)
  return INSTALL_METHOD_ARCH_AUR;
#elif defined(_WIN32)
  return INSTALL_METHOD_INSTALLER;
#else
  if (is_homebrew_install()) {
    return INSTALL_METHOD_HOMEBREW;
  }

  if (is_arch_linux()) {
    return INSTALL_METHOD_ARCH_AUR;
  }

  // The published Unix installer is the default outside package-managed
  // installs.
  return INSTALL_METHOD_INSTALLER;
#endif
}

const char *update_check_get_aur_helper(void) {
  static atomic_t cached_helper;
  int helper = atomic_load_int(&cached_helper);
  if (helper == 0) {
    const char *paru[] = {"paru", "--version", NULL};
    const char *yay[] = {"yay", "--version", NULL};
    char output[NETWORK_UPDATE_CHECKER_LINE_SHORT_BUFFER_SIZE];
    helper = platform_execute_subprocess("paru", paru, output, sizeof(output),
                                         NULL, NULL) == 0
                 ? 1
             : platform_execute_subprocess("yay", yay, output, sizeof(output),
                                           NULL, NULL) == 0
                 ? 2
                 : -1;
    atomic_store_int(&cached_helper, helper);
  }
  return helper == 1 ? "paru" : helper == 2 ? "yay" : NULL;
}

void update_check_get_upgrade_suggestion(install_method_t method,
                                         const char *latest_version,
                                         char *buffer, size_t buffer_size) {
  if (!buffer || buffer_size == 0) {
    return;
  }

  switch (method) {
  case INSTALL_METHOD_HOMEBREW:
    snprintf(buffer, buffer_size, "brew upgrade ascii-chat");
    break;

  case INSTALL_METHOD_SCOOP:
    snprintf(buffer, buffer_size, "scoop update ascii-chat");
    break;

  case INSTALL_METHOD_INSTALLER:
#ifdef _WIN32
    snprintf(buffer, buffer_size,
             "irm " ASCIICHAT_PROJECT_HOMEPAGE "/install.ps1 | iex");
#else
    snprintf(buffer, buffer_size,
             "curl -fsSL " ASCIICHAT_PROJECT_HOMEPAGE "/install.sh | bash");
#endif
    break;

  case INSTALL_METHOD_ARCH_AUR: {
    const char *helper = update_check_get_aur_helper();
    if (helper) {
      snprintf(buffer, buffer_size, "%s -S ascii-chat", helper);
    } else {
      snprintf(buffer, buffer_size, "<your-aur-helper> -Ss ascii-chat");
    }
    break;
  }

  case INSTALL_METHOD_GITHUB:
  case INSTALL_METHOD_UNKNOWN:
  default:
    snprintf(buffer, buffer_size,
             "https://github.com/zfogg/ascii-chat/releases/tag/%s",
             latest_version ? latest_version : "latest");
    break;
  }
}

void update_check_format_notification(const update_check_result_t *result,
                                      char *buffer, size_t buffer_size) {
  if (!result || !buffer || buffer_size == 0) {
    return;
  }

  // Get upgrade suggestion
  install_method_t method = update_check_detect_install_method();
  char suggestion[NETWORK_UPDATE_CHECKER_SUGGESTION_BUFFER_SIZE];
  update_check_get_upgrade_suggestion(method, result->latest_version,
                                      suggestion, sizeof(suggestion));

  // Keep the notification useful even when it is displayed in a log line:
  // identify the versions, provide an actionable command or download URL, and
  // point to the exact GitHub release that was returned by the API.
  snprintf(buffer, buffer_size,
           "Update available: %s → %s. %s%s. Release notes: %s",
           result->current_version, result->latest_version,
           (method == INSTALL_METHOD_GITHUB || method == INSTALL_METHOD_UNKNOWN)
               ? "Download: "
               : "Run: ",
           suggestion, result->release_url);
}

asciichat_error_t update_check_startup(update_check_result_t *result) {
  update_check_result_t local_result;
  update_check_result_t *target = result ? result : &local_result;

  // Try to load from cache first
  asciichat_error_t cache_err = load_optional_cache(target);
  if (cache_err == ASCIICHAT_OK && update_check_is_cache_fresh(target)) {
    // Cache is fresh, use it
    log_debug("Using cached update check result (age: %.1f days)",
              (time(NULL) - target->last_check_time) / (double)SEC_PER_DAY);
    return ASCIICHAT_OK;
  }

  // Cache is stale or missing, perform fresh check
  log_debug("Performing automatic update check (cache %s)",
            cache_err == ASCIICHAT_OK ? "stale" : "missing");
  asciichat_error_t check_err = update_check_perform(target);
  if (check_err != ASCIICHAT_OK) {
    // Check failed, but don't fail startup
    log_debug("Automatic update check failed (continuing startup)");
    return check_err;
  }

  return ASCIICHAT_OK;
}

/** @} */
