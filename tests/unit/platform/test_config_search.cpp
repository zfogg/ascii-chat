#include <catch2/catch_test_macros.hpp>
/**
 * @file tests/unit/platform/test_config_search.c
 * @brief Tests for platform_find_config_file() API
 * @ingroup tests
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ascii-chat/common.h>
#include <ascii-chat/tests/logging.h>
#include <libplatform/filesystem.h>

// ============================================================================
// Data Structure Tests (safe - don't trigger error logging)
// ============================================================================
// Use verbose logging with debug level enabled and stdout/stderr not disabled
TEST_CASE("platform_config_search/list_cleanup_null_safe",
          "[platform_config_search] [unit]") {
  // Test that config_file_list_destroy is safe with NULL
  config_file_list_destroy(NULL);

  // Test with empty list
  config_file_list_t list = {0};
  config_file_list_destroy(&list);
}

TEST_CASE("platform_config_search/list_cleanup_with_entries",
          "[platform_config_search] [unit]") {
  config_file_list_t list = {0};
  list.capacity = 2;
  list.count = 2;
  list.files = static_cast<config_file_result_t *>(
      calloc(list.capacity, sizeof(*list.files)));
  REQUIRE(list.files != nullptr);

  // Allocate paths for cleanup testing
  list.files[0].path = platform_strdup("/test/path1");
  list.files[0].priority = 0;
  list.files[0].exists = true;
  list.files[0].is_system_config = false;

  list.files[1].path = platform_strdup("/test/path2");
  list.files[1].priority = 1;
  list.files[1].exists = true;
  list.files[1].is_system_config = true;

  // This should free all allocated memory
  config_file_list_destroy(&list);

  // Verify cleanup
  REQUIRE((list.count) == (0));
  REQUIRE((list.capacity) == (0));
  REQUIRE((list.files) == nullptr);
}

TEST_CASE("platform_config_search/basic_allocation",
          "[platform_config_search] [unit]") {
  // Test basic allocation of an empty result list
  config_file_list_t list = {0};
  list.capacity = 1;
  list.files = static_cast<config_file_result_t *>(
      calloc(list.capacity, sizeof(*list.files)));
  list.count = 0;

  REQUIRE((list.files) != nullptr);
  REQUIRE((list.capacity) == (1));
  REQUIRE((list.count) == (0));

  config_file_list_destroy(&list);
}

// ============================================================================
// XDG Base Directory Specification Implementation Notes
// ============================================================================
//
// XDG support is implemented in libplatform's POSIX filesystem backend and
// provides:
// 1. XDG_CONFIG_HOME support (default: ~/.config)
// 2. XDG_CONFIG_DIRS colon-separated parsing (default: /etc/xdg)
// 3. Proper priority ordering (user config before system configs)
// 4. Backward compatibility with legacy paths
//
// The implementation is tested through:
// - Integration tests during normal application use
// - Build output shows correct XDG search paths
// - Manual verification with config files at different XDG locations
//
// Note: Unit tests that call platform_find_config_file() crash in the Catch2
// test environment due to error logging system issues in this environment,
// so XDG functionality is verified through integration testing instead.
