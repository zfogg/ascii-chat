#pragma once

/**
 * @file
 * @ingroup network
 */

/**
 * @brief 🔄 Update checker for GitHub releases with DNS connectivity test and
 * cache
 * @addtogroup network
 * @{
 *
 * Provides automatic and manual update checking against GitHub releases API.
 * - Checks once per week automatically at startup
 * - Manual check via --check-update flag
 * - DNS connectivity test before attempting HTTP request
 * - Compares semantic versions to detect updates
 * - Caches results in ~/.config/ascii-chat/last_update_check
 * - Detects installation method (Homebrew, Arch AUR, GitHub)
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date February 2026
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define NETWORK_UPDATE_CHECKER_LATEST_VERSION_BUFFER_SIZE 64
#define NETWORK_UPDATE_CHECKER_LATEST_SHA_BUFFER_SIZE 41
#define NETWORK_UPDATE_CHECKER_CURRENT_VERSION_BUFFER_SIZE 64
#define NETWORK_UPDATE_CHECKER_CURRENT_SHA_BUFFER_SIZE 41
#define NETWORK_UPDATE_CHECKER_RELEASE_URL_BUFFER_SIZE 512

#include "../common.h"
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief update check result keeps the values that move through the subsystem:
 * `update_available`, `last_check_time`, `dismissed_until`, `check_succeeded`.
 * Some members are pointers into caller- or subsystem-owned memory, so lifetime
 * follows the API that populated them rather than the struct copy itself.
 * @brief Update check result data
 */
typedef struct {
  bool update_available; ///< True if newer version exists
  char latest_version
      [NETWORK_UPDATE_CHECKER_LATEST_VERSION_BUFFER_SIZE]; ///< Latest version
                                                           ///< tag (e.g.,
                                                           ///< "v0.9.0")
  char latest_sha
      [NETWORK_UPDATE_CHECKER_LATEST_SHA_BUFFER_SIZE]; ///< Latest release
                                                       ///< commit SHA (full 40
                                                       ///< chars + null)
  char current_version
      [NETWORK_UPDATE_CHECKER_CURRENT_VERSION_BUFFER_SIZE]; ///< Current version
                                                            ///< string
  char current_sha
      [NETWORK_UPDATE_CHECKER_CURRENT_SHA_BUFFER_SIZE]; ///< Current commit SHA
  char
      release_url[NETWORK_UPDATE_CHECKER_RELEASE_URL_BUFFER_SIZE]; ///< GitHub
                                                                   ///< release
                                                                   ///< page URL
  time_t last_check_time; ///< Timestamp of last check
  time_t dismissed_until; ///< Suppress this available release until this time
  bool check_succeeded;   ///< True if check completed (even if no update)
} update_check_result_t;

/**
 * @brief Installation method for suggesting upgrade command
 */
typedef enum {
  INSTALL_METHOD_HOMEBREW,  ///< Installed via Homebrew
  INSTALL_METHOD_SCOOP,     ///< Installed via Scoop
  INSTALL_METHOD_ARCH_AUR,  ///< Installed via Arch AUR (paru/yay)
  INSTALL_METHOD_INSTALLER, ///< Installed by ascii-chat.com installer
  INSTALL_METHOD_GITHUB,    ///< Manual install from GitHub releases
  INSTALL_METHOD_UNKNOWN,   ///< Unknown installation method
} install_method_t;

/** Callback used to probe whether an HTTPS release URL is reachable. */
typedef bool (*update_check_url_probe_fn)(const char *hostname,
                                          const char *path, void *user_data);

/**
 * @brief Verify that a release URL is valid HTTPS and reachable (not 404)
 *
 * Uses @p probe to check the parsed hostname and path.
 *
 * @param release_url Release URL to verify (must be https://...)
 * @param probe Probe callback returning true if the resource is reachable
 * @param user_data Optional context passed to @p probe
 * @return ASCIICHAT_OK if reachable, error otherwise
 */
asciichat_error_t update_check_verify_release_url_with_probe(
    const char *release_url, update_check_url_probe_fn probe, void *user_data);

/**
 * @brief Verify that a release URL is valid HTTPS and returns HTTP 200
 *
 * @param release_url Release URL to verify (must be https://...)
 * @return ASCIICHAT_OK if reachable (HTTP 200), error otherwise
 */
asciichat_error_t update_check_verify_release_url(const char *release_url);

/**
 * @brief Check for updates from GitHub releases API
 *
 * Performs DNS connectivity test, fetches latest release from GitHub API,
 * compares SHA with current build, and caches the result.
 *
 * @param[out] result Output structure with check results
 * @return ASCIICHAT_OK on success (check completed), error otherwise
 *
 * @note On timeout or network error, logs warning and marks as checked in cache
 * @note On DNS failure, does not update cache (will retry when online)
 * @note Timeout is 2 seconds for the entire operation
 */
asciichat_error_t update_check_perform(update_check_result_t *result);

/**
 * @brief Load cached update check result
 *
 * Reads cache file from ~/.config/ascii-chat/last_update_check.
 * Cache format (4 lines):
 * - Line 1: Unix timestamp
 * - Line 2: Latest version tag (or empty if check failed)
 * - Line 3: Latest SHA (full 40 chars, or empty if check failed)
 * - Line 4: Exact GitHub release URL
 *
 * @param[out] result Output structure with cached results
 * @return ASCIICHAT_OK if cache valid, error if missing/corrupt
 */
asciichat_error_t update_check_load_cache(update_check_result_t *result);

/**
 * @brief Save update check result to cache
 *
 * Writes cache file to ~/.config/ascii-chat/last_update_check.
 *
 * @param result Result to cache
 * @return ASCIICHAT_OK on success, error otherwise
 */
asciichat_error_t update_check_save_cache(const update_check_result_t *result);

/** Persist a seven-day dismissal for the currently cached release. */
void update_check_dismiss_for_a_week(update_check_result_t *result);

/** True when the cached available release remains dismissed. */
bool update_check_is_dismissed(const update_check_result_t *result);

/**
 * @brief Check if cache is fresh (< 7 days old)
 *
 * @param result Cached result to check
 * @return true if cache is < 7 days old, false otherwise
 */
bool update_check_is_cache_fresh(const update_check_result_t *result);

/** Load a fresh cached result without treating a cache miss as an error. */
bool update_check_try_fresh_cache(update_check_result_t *result);

/**
 * @brief Detect installation method
 *
 * Checks binary path and system files to determine how ascii-chat was
 * installed.
 *
 * @return Installation method enum
 */
install_method_t update_check_detect_install_method(void);

/**
 * @brief Get upgrade suggestion string
 *
 * Returns appropriate upgrade command or URL based on installation method.
 *
 * @param method Installation method
 * @param latest_version Latest version tag for GitHub URL
 * @param[out] buffer Output buffer for suggestion string
 * @param buffer_size Size of output buffer
 */
void update_check_get_upgrade_suggestion(install_method_t method,
                                         const char *latest_version,
                                         char *buffer, size_t buffer_size);

/** Return the detected AUR helper (paru or yay), or NULL if unavailable. */
const char *update_check_get_aur_helper(void);

/**
 * @brief Format update notification message
 *
 * Creates human-readable update notification with version comparison and
 * upgrade suggestion. Example: "Update available: v0.8.1 (f8dc35e1) → v0.9.0
 * (a1b2c3d4). Run: brew upgrade ascii-chat"
 *
 * @param result Update check result
 * @param[out] buffer Output buffer for formatted message
 * @param buffer_size Size of output buffer
 */
void update_check_format_notification(const update_check_result_t *result,
                                      char *buffer, size_t buffer_size);

/**
 * @brief Perform startup update check with caching
 *
 * Designed for automatic startup checks. Uses cache if fresh (< 7 days),
 * otherwise performs fresh check. Non-blocking and silent on failure.
 *
 * @param[out] result Output structure with check results (can be NULL if you
 * only want logging)
 * @return ASCIICHAT_OK if check succeeded, error otherwise
 *
 * @note Does nothing if cache is fresh
 * @note Logs warning on network failure but does not fail
 * @note Updates cache only if check succeeds
 */
asciichat_error_t update_check_startup(update_check_result_t *result);

/** @} */

#ifdef __cplusplus
}
#endif
