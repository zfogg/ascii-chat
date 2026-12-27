#include <catch2/catch_test_macros.hpp>
/**
 * @file tests/unit/crypto/test_gpg_key_expiry.c
 * @brief Unit tests for GPG key expiry checking
 */

#include <libplatform/filesystem.h>
#include <libplatform/system.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/gpg/gpg_keys.h>
#include <ascii-chat/tests/logging.h>

// Test fixture data
static char *test_gnupghome = NULL;
static char *expired_key_id = NULL;
static char *original_gnupghome = NULL;

// Setup: Create temporary GPG home and import expired test key fixture
static void setup_expired_key(void) {
  // Save original GNUPGHOME
  const char *orig = getenv("GNUPGHOME");
  if (orig) {
    original_gnupghome = strdup(orig);
  }

  // Create temporary directory for test GPG home
  static char directory[PLATFORM_MAX_PATH_LENGTH];
  REQUIRE((platform_mkdtemp(directory, sizeof(directory), "gpg-expiry")) ==
          (ASCIICHAT_OK));
  test_gnupghome = strdup(directory);
  REQUIRE((test_gnupghome) != nullptr);
  platform_setenv("GNUPGHOME", test_gnupghome);

  // Import the expired test key fixture
  // CTest runs from build directory, so we need to go up one level
  const char *gpg_exe = "gpg";
  bool gpg_uses_msys_paths = false;
#ifdef _WIN32
  static const char *const gpg_candidates[] = {
      "C:\\Program Files (x86)\\GnuPG\\bin\\gpg.exe",
      "C:\\Program Files\\GnuPG\\bin\\gpg.exe",
  };
  bool found_native = false;
  for (size_t i = 0; i < ARRAY_SIZE(gpg_candidates); ++i) {
    if (platform_is_regular_file(gpg_candidates[i])) {
      gpg_exe = gpg_candidates[i];
      found_native = true;
      break;
    }
  }
  if (!found_native) {
    char version_out[4096] = {0};
    const char *version_args[] = {gpg_exe, "--version", NULL};
    if (platform_execute_subprocess(gpg_exe, version_args, version_out,
                                    sizeof(version_out), NULL, NULL) == 0) {
      const char *home_line = strstr(version_out, "Home: ");
      if (home_line && home_line[6] == '/') {
        gpg_uses_msys_paths = true;
      }
    }
  }
#endif
  char homedir_arg[PLATFORM_MAX_PATH_LENGTH];
#ifdef _WIN32
  if (gpg_uses_msys_paths &&
      ((test_gnupghome[0] >= 'A' && test_gnupghome[0] <= 'Z') ||
       (test_gnupghome[0] >= 'a' && test_gnupghome[0] <= 'z')) &&
      test_gnupghome[1] == ':' &&
      (test_gnupghome[2] == '\\' || test_gnupghome[2] == '/')) {
    char drive =
        static_cast<char>(test_gnupghome[0] >= 'A' && test_gnupghome[0] <= 'Z'
                              ? test_gnupghome[0] + 32
                              : test_gnupghome[0]);
    size_t pos = 0;
    homedir_arg[pos++] = '/';
    homedir_arg[pos++] = drive;
    for (const char *p = test_gnupghome + 2;
         *p && pos + 1 < sizeof(homedir_arg); ++p) {
      homedir_arg[pos++] = (*p == '\\') ? '/' : *p;
    }
    homedir_arg[pos] = '\0';
  } else {
    SAFE_STRNCPY(homedir_arg, test_gnupghome, sizeof(homedir_arg));
  }
#else
  SAFE_STRNCPY(homedir_arg, test_gnupghome, sizeof(homedir_arg));
#endif

  const char *fixture_paths[] = {
      "../tests/fixtures/gpg/expired-test-key.asc",       // From build dir
      "../../tests/fixtures/gpg/expired-test-key.asc",    // From build/tests
      "../../../tests/fixtures/gpg/expired-test-key.asc", // From
                                                          // build/tests/tests
      "tests/fixtures/gpg/expired-test-key.asc",          // From repo root
      NULL};

  int result = -1;
  for (int i = 0; fixture_paths[i] != NULL; i++) {
    if (access(fixture_paths[i], R_OK) == 0) {
      const char *import_args[] = {gpg_exe,     "--batch",  "--homedir",
                                   homedir_arg, "--import", fixture_paths[i],
                                   NULL};
      result = platform_execute_subprocess(gpg_exe, import_args, NULL, 0, NULL,
                                           NULL);
      if (result == 0) {
        break;
      }
    }
  }
  REQUIRE((result) == (0));

  // The key ID is 7EA791B86506BCF2 (last 16 chars of fingerprint)
  expired_key_id = strdup("7EA791B86506BCF2");
  REQUIRE((expired_key_id) != nullptr);
}

// Teardown: Clean up temporary GPG home
static void teardown_expired_key(void) {
  // Restore original GNUPGHOME
  if (original_gnupghome) {
    platform_setenv("GNUPGHOME", original_gnupghome);
    free(original_gnupghome);
    original_gnupghome = NULL;
  } else {
    platform_unsetenv("GNUPGHOME");
  }

  // Clean up temporary directory
  if (test_gnupghome) {
    platform_rmdir_recursive(test_gnupghome);
    free(test_gnupghome);
    test_gnupghome = NULL;
  }

  if (expired_key_id) {
    free(expired_key_id);
    expired_key_id = NULL;
  }
}
// Use verbose logging with debug level enabled and stdout/stderr not disabled

TEST_CASE("gpg_key_expiry/check_valid_key_not_expired",
          "[gpg_key_expiry] [unit]") {
  bool is_expired = true; // Start with true to ensure it gets set

  // Test with full 40-character fingerprint
  asciichat_error_t result = check_gpg_key_expiry(
      "897607FA43DC66F612710AF97FE90A79F2E80ED3", &is_expired);

  REQUIRE((result) == (ASCIICHAT_OK));
  REQUIRE((is_expired) == (false));
}

TEST_CASE("gpg_key_expiry/check_with_16_char_key_id",
          "[gpg_key_expiry] [unit]") {
  bool is_expired = true;

  // Test with 16-character long key ID
  asciichat_error_t result =
      check_gpg_key_expiry("7FE90A79F2E80ED3", &is_expired);

  REQUIRE((result) == (ASCIICHAT_OK));
  REQUIRE((is_expired) == (false));
}

TEST_CASE("gpg_key_expiry/check_with_8_char_key_id",
          "[gpg_key_expiry] [unit]") {
  bool is_expired = true;

  // Test with 8-character short key ID
  asciichat_error_t result = check_gpg_key_expiry("F2E80ED3", &is_expired);

  REQUIRE((result) == (ASCIICHAT_OK));
  // Note: 8-char key IDs are ambiguous and may not find the right key
}

TEST_CASE("gpg_key_expiry/invalid_null_parameters", "[gpg_key_expiry] [unit]") {
  bool is_expired = false;

  // Test NULL key_text
  asciichat_error_t result = check_gpg_key_expiry(NULL, &is_expired);
  REQUIRE((result) == (ERROR_INVALID_PARAM));

  // Test NULL is_expired pointer
  result = check_gpg_key_expiry("7FE90A79F2E80ED3", NULL);
  REQUIRE((result) == (ERROR_INVALID_PARAM));
}

TEST_CASE("gpg_key_expiry/invalid_key_format_non_hex",
          "[gpg_key_expiry] [unit]") {
  bool is_expired = true;

  // Test with non-hex characters
  asciichat_error_t result =
      check_gpg_key_expiry("ZZZZZZZZZZZZZZZZ", &is_expired);

  // Should succeed but warn and assume not expired
  REQUIRE((result) == (ASCIICHAT_OK));
  REQUIRE((is_expired) == (false));
}

TEST_CASE("gpg_key_expiry/invalid_key_format_wrong_length",
          "[gpg_key_expiry] [unit]") {
  bool is_expired = true;

  // Test with wrong length (not 8, 16, or 40)
  asciichat_error_t result = check_gpg_key_expiry("ABCD1234", &is_expired);

  REQUIRE((result) == (ASCIICHAT_OK));

  // Test with 12 characters (invalid length)
  result = check_gpg_key_expiry("ABCD12345678", &is_expired);
  REQUIRE((result) == (ASCIICHAT_OK));
  REQUIRE((is_expired) == (false));
}

TEST_CASE("gpg_key_expiry/nonexistent_key", "[gpg_key_expiry] [unit]") {
  bool is_expired = true;

  // Test with a key that doesn't exist in keyring
  asciichat_error_t result =
      check_gpg_key_expiry("AAAAAAAAAAAAAAAA", &is_expired);

  REQUIRE((result) == (ASCIICHAT_OK));
  REQUIRE((is_expired) == (false));
}

struct ExpiredKeyFixture {
  ExpiredKeyFixture() { setup_expired_key(); }
  ~ExpiredKeyFixture() { teardown_expired_key(); }
};

TEST_CASE_METHOD(ExpiredKeyFixture, "gpg_key_expiry/check_expired_key_detected",
                 "[gpg_key_expiry] [unit]") {
  bool is_expired = false; // Start with false to ensure it gets set to true

  REQUIRE((expired_key_id) != nullptr);

  // Test with the expired key ID
  asciichat_error_t result = check_gpg_key_expiry(expired_key_id, &is_expired);

  REQUIRE((result) == (ASCIICHAT_OK));
  REQUIRE((is_expired) == (true));
}
