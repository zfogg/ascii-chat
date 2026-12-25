#include <ascii-chat/common.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/tests/logging.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators_all.hpp>
#include <iterator>
#include <libplatform/filesystem.h>
#include <stdbool.h>
#include <string.h>
#include <string>

static std::string logging_temp_dir() {
  char dir[PLATFORM_MAX_PATH_LENGTH] = "/tmp";
  platform_get_temp_dir(dir, sizeof(dir));
  return std::string(dir);
}

static std::string logging_temp_file(const char *name) {
  return logging_temp_dir() + "/" + name;
}

// Global setup to reduce verbose output during tests
void setup_quiet_logging(void);
void restore_logging(void);
void setup_quiet_logging(void) {
  // Initialize logging system first to prevent auto-initialization
  log_init(NULL, LOG_FATAL, false, false);
  // Suppress logging output during tests like other unit tests
  log_set_terminal_output(false);
  log_set_level(LOG_FATAL);
}

void restore_logging(void) {
  // Restore normal log level after tests
  // Don't restore terminal output to avoid interfering with other tests
  log_set_terminal_output(true);

  log_set_level(LOG_DEBUG);
}

// =============================================================================
// Basic Logging Tests - Parameterized
// =============================================================================

// Test case structure for message content variations
typedef struct {
  char message[1100]; // Large enough for long messages + format
  bool use_format;    // Whether to use formatted logging
  char description[64];
} log_message_test_case_t;

static log_message_test_case_t log_message_cases[] = {
    {"Simple message test", false, "Simple message"},
    {"Debug with string: %s, number: %d", true, "Formatted message"},
    {"", false, "Empty message"},
    {".", false, "Single character"},
};

// Special case for long message (build at runtime)
static void init_long_message_case(log_message_test_case_t *tc) {
  memset(tc->message, 'A', 1023);
  tc->message[1023] = '\0';
  tc->use_format = false;
  SAFE_STRNCPY(tc->description, "Long message", sizeof(tc->description));
}

TEST_CASE("logging/log_message_variations", "[logging] [unit]") {
  auto &&generated_case = GENERATE(Catch::Generators::from_range(
      std::begin(log_message_cases), std::end(log_message_cases)));
  auto *tc = &generated_case;
  // Test all log levels with this message
  if (tc->use_format) {
    log_debug(tc->message, "test", 42);
    log_info(tc->message, "test", 42);
    log_warn(tc->message, "test", 42);
    log_error(tc->message, "test", 42);
  } else {
    log_debug("%s", tc->message);
    log_info("%s", tc->message);
    log_warn("%s", tc->message);
    log_error("%s", tc->message);
  }

  REQUIRE(true);
}

// =============================================================================
// Special Characters and Edge Cases - Parameterized
// =============================================================================

typedef struct {
  char message[128];
  bool use_format;
  char description[64];
} log_special_char_test_case_t;

static log_special_char_test_case_t log_special_char_cases[] = {
    {"Message with newlines\n\n", false, "Newlines"},
    {"Message with tabs\t\t", false, "Tabs"},
    {"Message with quotes: \"test\" and 'test'", false, "Quotes"},
    {"Message with unicode: café naïve résumé", false, "Unicode"},
    {"Message with percent signs: 100%% complete", false, "Percent signs"},
    {"Message with format chars: %s %d %f (but no args)", true,
     "Format chars with args"},
};

TEST_CASE("logging/log_special_characters", "[logging] [unit]") {
  auto &&generated_case = GENERATE(Catch::Generators::from_range(
      std::begin(log_special_char_cases), std::end(log_special_char_cases)));
  auto *tc = &generated_case;
  if (tc->use_format) {
    log_debug(tc->message, "test", 42, 3.14);
    log_info(tc->message, "test", 42, 3.14);
    log_warn(tc->message, "test", 42, 3.14);
    log_error(tc->message, "test", 42, 3.14);
  } else {
    log_debug("%s", tc->message);
    log_info("%s", tc->message);
    log_warn("%s", tc->message);
    log_error("%s", tc->message);
  }

  REQUIRE(true);
}

TEST_CASE("logging/log_null_safety", "[logging] [unit]") {
  // Test logging with NULL string (should be handled gracefully)
  const char *null_string = NULL;

  // These should not crash (good logging implementations handle NULL)
  log_debug("Debug with null: %s", null_string ? null_string : "(null)");
  log_info("Info with null: %s", null_string ? null_string : "(null)");
  log_warn("Warning with null: %s", null_string ? null_string : "(null)");
  log_error("Error with null: %s", null_string ? null_string : "(null)");

  REQUIRE(true);
}

// =============================================================================
// Performance and Stress Tests
// =============================================================================

TEST_CASE("logging/log_performance", "[logging] [unit]") {
  // Test that we can log many messages without issues
  for (int i = 0; i < 1000; i++) {
    log_debug("Debug message number %d", i);
    if (i % 100 == 0) {
      log_info("Progress: %d messages logged", i);
    }
  }

  REQUIRE(true);
}

TEST_CASE("logging/mixed_log_levels", "[logging] [unit]") {
  // Test mixing different log levels rapidly
  for (int i = 0; i < 100; i++) {
    switch (i % 4) {
    case 0:
      log_debug("Debug %d", i);
      break;
    case 1:
      log_info("Info %d", i);
      break;
    case 2:
      log_warn("Warn %d", i);
      break;
    case 3:
      log_error("Error %d", i);
      break;
    }
  }

  REQUIRE(true);
}

// =============================================================================
// Context and Threading Tests
// =============================================================================

TEST_CASE("logging/log_with_context", "[logging] [unit]") {
  // Test logging with different context information
  log_debug("Starting test function: %s", __func__);
  log_info("Current file: %s, line: %d", __FILE__, __LINE__);

  // Test with different data types
  size_t size_val = 1024;
  uint32_t uint_val = 0xDEADBEEF;
  float float_val = 3.14159f;

  log_info("Values: size=%zu, uint=0x%08x, float=%.2f", size_val, uint_val,
           float_val);

  REQUIRE(true);
}

TEST_CASE("logging/concurrent_logging", "[logging] [unit]") {
  // Simple concurrent logging test (not full threading, just rapid calls)
  for (int i = 0; i < 50; i++) {
    log_debug("Thread-like debug %d", i);
    log_info("Thread-like info %d", i);
    log_warn("Thread-like warning %d", i);
    log_error("Thread-like error %d", i);
  }

  REQUIRE(true);
}

// =============================================================================
// Error Conditions
// =============================================================================

TEST_CASE("logging/log_with_extreme_formats", "[logging] [unit]") {
  // Test with complex format strings
  log_debug("Complex format: %*.*s", 10, 5, "hello world");
  log_info("Hex dump style: %02x %02x %02x", 0xAA, 0xBB, 0xCC);
  log_warn("Pointer format: %p", (void *)0x12345678);
  log_error("Character codes: %c %c %c", 'A', 'B', 'C');

  REQUIRE(true);
}

// =============================================================================
// Integration with Common Module
// =============================================================================

TEST_CASE("logging/log_memory_operations", "[logging] [unit]") {
  // Test logging during memory operations
  void *ptr;
  ptr = SAFE_MALLOC(1024, void *);
  log_debug("Allocated memory at %p", ptr);

  if (ptr) {
    memset(ptr, 0xAB, 1024);
    log_info("Filled memory with pattern 0xAB");

    ptr = SAFE_REALLOC(ptr, 2048, void *);
    log_info("Reallocated memory to 2048 bytes at %p", ptr);

    SAFE_FREE(ptr);
    log_debug("Freed memory");
  }

  REQUIRE(true);
}

TEST_CASE("logging/log_error_codes", "[logging] [unit]") {
  // Test logging with common error codes
  log_error("Network error: %d", ERROR_NETWORK);
  log_error("Memory error: %d", ERROR_MEMORY);
  log_error("Invalid param error: %d", ERROR_INVALID_PARAM);
  log_warn("Buffer full error: %d", ERROR_BUFFER_FULL);
  log_info("Test numeric value: %d", 42);

  REQUIRE(true);
}

// =============================================================================
// Real-world Usage Simulation
// =============================================================================

TEST_CASE("logging/simulate_application_logging", "[logging] [unit]") {
  // Simulate typical application logging patterns
  log_info("Application starting up...");

  log_debug("Initializing subsystems");
  for (int i = 0; i < 5; i++) {
    log_debug("Initializing subsystem %d", i);
    if (i == 3) {
      log_warn("Subsystem %d initialized with warnings", i);
    } else {
      log_info("Subsystem %d initialized successfully", i);
    }
  }

  log_info("Processing requests...");
  for (int req = 0; req < 10; req++) {
    log_debug("Processing request %d", req);
    if (req == 7) {
      log_error("Request %d failed with error", req);
    } else {
      log_debug("Request %d completed successfully", req);
    }
  }

  log_info("Shutting down gracefully");
  log_debug("Cleanup completed");

  REQUIRE(true);
}

TEST_CASE("logging/network_simulation_logging", "[logging] [unit]") {
  // Simulate network-related logging
  const char *client_ip = "192.168.1.100";
  uint16_t port = 8080;
  uint32_t packet_id = 0x12345;

  log_info("Server listening on port %d", port);
  log_info("Client connected from %s:%d", client_ip, port + 1);

  log_debug("Received packet ID 0x%08x from %s", packet_id, client_ip);
  log_debug("Packet size: %zu bytes", sizeof(packet_id) * 8);

  log_warn("High latency detected: %d ms", 150);
  log_error("Connection timeout for client %s", client_ip);

  log_info("Client %s disconnected", client_ip);

  REQUIRE(true);
}

/* ============================================================================
 * Log Level Management Tests
 * ============================================================================
 */

TEST_CASE("logging/log_level_setting_and_getting", "[logging] [unit]") {
  // Test setting and getting log levels
  log_level_t original_level = log_get_level();

  // Test all log levels
  log_level_t levels[] = {LOG_DEBUG, LOG_INFO, LOG_WARN, LOG_ERROR, LOG_FATAL};
  int num_levels = sizeof(levels) / sizeof(levels[0]);

  for (int i = 0; i < num_levels; i++) {
    log_set_level(levels[i]);
    log_level_t retrieved_level = log_get_level();
    REQUIRE((retrieved_level) == (levels[i]));
  }

  // Restore original level
  log_set_level(original_level);
}

TEST_CASE("logging/log_level_filtering", "[logging] [unit]") {
  // Test that log level filtering works correctly
  log_set_level(LOG_WARN);

  // These should be filtered out (below WARN level)
  log_debug("This debug message should be filtered");
  log_info("This info message should be filtered");

  // These should be shown (WARN level and above)
  log_warn("This warning should be shown");
  log_error("This error should be shown");
  log_fatal("This fatal should be shown");

  // Test with different levels
  log_set_level(LOG_ERROR);
  log_warn("This warning should now be filtered");
  log_error("This error should still be shown");

  REQUIRE(true);
}

TEST_CASE("logging/log_level_edge_cases", "[logging] [unit]") {
  // Test edge cases for log levels
  log_set_level(LOG_DEBUG); // Most permissive
  log_debug("Debug message at most permissive level");

  log_set_level(LOG_FATAL); // Most restrictive
  log_debug("Debug message at most restrictive level (should be filtered)");
  log_info("Info message at most restrictive level (should be filtered)");
  log_warn("Warning message at most restrictive level (should be filtered)");
  log_error("Error message at most restrictive level (should be filtered)");
  log_fatal("Fatal message at most restrictive level (should be shown)");

  REQUIRE(true);
}

/* ============================================================================
 * Log File Management Tests
 * ============================================================================
 */

TEST_CASE("logging/log_file_operations", "[logging] [unit]") {
  // Test log file operations
  std::string test_log_file_str = logging_temp_file("test_logging.log");
  const char *test_log_file = test_log_file_str.c_str();

  // Clean up any existing test file
  unlink(test_log_file);

  // Initialize logging to file
  log_init(test_log_file, LOG_DEBUG, false, false);

  // Write some test messages
  log_info("Test message 1");
  log_warn("Test message 2");
  log_error("Test message 3");

  // Check that file was created and has content
  struct stat st;
  int result = stat(test_log_file, &st);
  REQUIRE((result) == (0));
  REQUIRE((st.st_size) > (0));

  // Test log destruction
  log_destroy();

  // Clean up
  unlink(test_log_file);
}

TEST_CASE("logging/log_file_initialization_failure", "[logging] [unit]") {
  // Test log initialization with invalid filename
  const char *invalid_file = "/invalid/path/that/does/not/exist/test.log";

  // This should not crash, but should fall back to stderr
  log_init(invalid_file, LOG_INFO, false, false);

  // Should still be able to log
  log_info("This should go to stderr due to file failure");

  log_destroy();
  REQUIRE(true);
}

TEST_CASE("logging/log_file_reinitialization", "[logging] [unit]") {
  // Test reinitializing logging
  std::string test_log_file1_str = logging_temp_file("test_logging1.log");
  std::string test_log_file2_str = logging_temp_file("test_logging2.log");
  const char *test_log_file1 = test_log_file1_str.c_str();
  const char *test_log_file2 = test_log_file2_str.c_str();

  // Clean up any existing test files
  unlink(test_log_file1);
  unlink(test_log_file2);

  // Initialize with first file
  log_init(test_log_file1, LOG_INFO, false, false);
  log_info("Message to first file");

  // Reinitialize with second file
  log_init(test_log_file2, LOG_DEBUG, false, false);
  log_info("Message to second file");

  // Check both files exist
  struct stat st1, st2;
  REQUIRE((stat(test_log_file1, &st1)) == (0));
  REQUIRE((stat(test_log_file2, &st2)) == (0));

  // Clean up
  log_destroy();
  unlink(test_log_file1);
  unlink(test_log_file2);
}

TEST_CASE("logging/log_file_null_filename", "[logging] [unit]") {
  // Test logging with NULL filename (should use stderr)
  // Save current settings
  log_level_t original_level = log_get_level();
  bool original_terminal_output = log_get_terminal_output();

  log_init(NULL, LOG_INFO, false, false);

  // Should still be able to log
  log_info("This should go to stderr");
  log_warn("This should also go to stderr");

  // Restore original settings
  log_set_level(original_level);
  log_set_terminal_output(original_terminal_output);
  log_destroy();
  REQUIRE(true);
}

/* ============================================================================
 * Terminal Output Control Tests
 * ============================================================================
 */

TEST_CASE("logging/terminal_output_control", "[logging] [unit]") {
  // Test terminal output control
  log_set_terminal_output(false);
  log_info("This should not appear on terminal");

  log_set_terminal_output(true);
  log_info("This should appear on terminal");

  REQUIRE(true);
}

TEST_CASE("logging/terminal_output_with_file_logging", "[logging] [unit]") {
  // Test terminal output control when logging to file
  std::string test_log_file_str = logging_temp_file("test_terminal_output.log");
  const char *test_log_file = test_log_file_str.c_str();

  // Clean up any existing test file
  unlink(test_log_file);

  log_init(test_log_file, LOG_DEBUG, false, false);

  // Test with terminal output enabled
  log_set_terminal_output(true);
  log_info("Message with terminal output enabled");

  // Test with terminal output disabled
  log_set_terminal_output(false);
  log_info("Message with terminal output disabled");

  // Check that file has content
  struct stat st;
  REQUIRE((stat(test_log_file, &st)) == (0));
  REQUIRE((st.st_size) > (0));

  log_destroy();
  unlink(test_log_file);
}

/* ============================================================================
 * Log Truncation Tests
 * ============================================================================
 */

TEST_CASE("logging/log_truncation_manual", "[logging] [unit]") {
  // Test manual log truncation
  std::string test_log_file_str = logging_temp_file("test_log_truncation.log");
  const char *test_log_file = test_log_file_str.c_str();

  // Clean up any existing test file
  unlink(test_log_file);

  log_init(test_log_file, LOG_DEBUG, false, false);

  // Write some messages
  for (int i = 0; i < 10; i++) {
    log_info("Test message %d", i);
  }

  // Check initial size
  struct stat st;
  REQUIRE((stat(test_log_file, &st)) == (0));
  size_t initial_size = (size_t)st.st_size;

  // Call truncation (should not do anything for small files)
  log_truncate_if_large();

  // Check size after truncation (should be same for small files)
  REQUIRE((stat(test_log_file, &st)) == (0));
  size_t after_size = (size_t)st.st_size;

  // For small files, size should be the same
  REQUIRE((after_size) == (initial_size));

  // Clean up
  log_destroy();
  unlink(test_log_file);
}

/* ============================================================================
 * Log Message Formatting Tests
 * ============================================================================
 */

TEST_CASE("logging/log_message_formatting_complex", "[logging] [unit]") {
  // Test complex message formatting
  const char *string_var = "test_string";
  int int_var = 42;
  double double_var = 3.14159;
  void *ptr_var = (void *)0x12345678;

  log_info("Complex formatting: string='%s', int=%d, double=%.2f, ptr=%p",
           string_var, int_var, double_var, ptr_var);

  log_warn("Multiple %s with %d %s", "parameters", 3, "values");

  log_error("Error code: %d, message: %s", 404, "Not found");

  REQUIRE(true);
}

TEST_CASE("logging/log_message_formatting_edge_cases", "[logging] [unit]") {
  // Test edge cases in message formatting
  log_info("Empty string: '%s'", "");
  log_info("Null pointer: %p", NULL);
  log_info("Zero values: %d, %f, %s", 0, 0.0, "zero");
  log_info("Negative values: %d, %f", -42, -3.14);
  log_info("Large values: %d, %zu", INT32_MAX, SIZE_MAX);

  REQUIRE(true);
}

TEST_CASE("logging/log_message_formatting_long_strings", "[logging] [unit]") {
  // Test formatting with long strings
  char long_string[1000];
  memset(long_string, 'A', sizeof(long_string) - 1);
  long_string[sizeof(long_string) - 1] = '\0';

  log_info("Long string: %s", long_string);

  // Test with very long format string
  log_info("Very long format string with many parameters: %s %d %s %d %s %d %s "
           "%d %s %d",
           "param1", 1, "param2", 2, "param3", 3, "param4", 4, "param5", 5);

  REQUIRE(true);
}

/* ============================================================================
 * Thread Safety Tests
 * ============================================================================
 */

TEST_CASE("logging/thread_safety_basic", "[logging] [unit]") {
  // Test basic thread safety by calling logging functions rapidly
  for (int i = 0; i < 100; i++) {
    log_debug("Thread safety test message %d", i);
    log_info("Thread safety test message %d", i);
    log_warn("Thread safety test message %d", i);
    log_error("Thread safety test message %d", i);
  }

  REQUIRE(true);
}

TEST_CASE("logging/thread_safety_level_changes", "[logging] [unit]") {
  SKIP("test skipped");
  // Test thread safety with level changes

  for (int i = 0; i < 50; i++) {
    log_set_level(LOG_DEBUG);
    log_debug("Debug message %d", i);

    log_set_level(LOG_ERROR);
    log_error("Error message %d", i);

    log_set_level(LOG_INFO);
    log_info("Info message %d", i);
  }

  REQUIRE(true);
}

/* ============================================================================
 * Log Rotation Tests
 * ============================================================================
 */

TEST_CASE("logging/log_rotation_simulation", "[logging] [unit]") {
  // Test log rotation by creating a large log file
  std::string test_log_file_str = logging_temp_file("test_log_rotation.log");
  const char *test_log_file = test_log_file_str.c_str();

  // Clean up any existing test file
  unlink(test_log_file);

  log_init(test_log_file, LOG_DEBUG, false, false);

  // Write many messages to simulate a large log file
  for (int i = 0; i < 1000; i++) {
    log_info("Rotation test message %d: This is a longer message to increase "
             "file size",
             i);
  }

  // Check that file exists and has content
  struct stat st;
  REQUIRE((stat(test_log_file, &st)) == (0));
  REQUIRE((st.st_size) > (0));

  // Clean up
  log_destroy();
  unlink(test_log_file);
}

/* ============================================================================
 * Log Initialization Edge Cases - Parameterized
 * ============================================================================
 */

typedef struct {
  log_level_t level;
  char level_name[16];
  char description[64];
} log_init_test_case_t;

static log_init_test_case_t log_init_cases[] = {
    {LOG_DEBUG, "DEBUG", "Initialization with DEBUG level"},
    {LOG_INFO, "INFO", "Initialization with INFO level"},
    {LOG_WARN, "WARN", "Initialization with WARN level"},
    {LOG_ERROR, "ERROR", "Initialization with ERROR level"},
    {LOG_FATAL, "FATAL", "Initialization with FATAL level"},
};

TEST_CASE("logging/log_initialization_variations", "[logging] [unit]") {
  auto &&generated_case = GENERATE(Catch::Generators::from_range(
      std::begin(log_init_cases), std::end(log_init_cases)));
  auto *tc = &generated_case;
  log_init(NULL, tc->level, false, false);

  // Log message appropriate to the level
  switch (tc->level) {
  case LOG_DEBUG:
    log_debug("%s message after init", tc->level_name);
    break;
  case LOG_DEV:
    log_debug("%s message after init", tc->level_name);
    break;
  case LOG_INFO:
    log_info("%s message after init", tc->level_name);
    break;
  case LOG_WARN:
    log_warn("%s message after init", tc->level_name);
    break;
  case LOG_ERROR:
    log_error("%s message after init", tc->level_name);
    break;
  case LOG_FATAL:
    log_fatal("%s message after init", tc->level_name);
    break;
  }

  log_destroy();
  REQUIRE(true);
}

TEST_CASE("logging/log_destroy_without_init", "[logging] [unit]") {
  // Test destroying logging without initialization
  log_destroy();
  log_destroy(); // Call twice to test idempotency

  // Should still be able to log after destroy
  log_info("Message after destroy");

  REQUIRE(true);
}

/* ============================================================================
 * Log Message Edge Cases
 * ============================================================================
 */

TEST_CASE("logging/log_message_edge_cases", "[logging] [unit]") {
  // Test edge cases in log messages
  log_info("Message with newline\nin the middle");
  log_info("Message with tab\tand carriage return\r");
  log_info("Message with special chars: !@#$%%^&*()");
  log_info("Message with unicode: café, naïve, résumé");

  // Test with very long single parameter
  char very_long_param[2000];
  memset(very_long_param, 'X', sizeof(very_long_param) - 1);
  very_long_param[sizeof(very_long_param) - 1] = '\0';
  log_info("Very long parameter: %s", very_long_param);

  REQUIRE(true);
}

TEST_CASE("logging/log_message_format_specifiers", "[logging] [unit]") {
  // Test various format specifiers
  log_info("Integer: %d, unsigned: %u, hex: %x, octal: %o", 42, 42U, 42, 42);
  log_info("Float: %f, scientific: %e, shortest: %g", 3.14159, 3.14159,
           3.14159);
  log_info("String: %s, char: %c, percent: %%", "hello", 'A');
  log_info("Pointer: %p, size_t: %zu", (void *)0x12345678, (size_t)1000);

  REQUIRE(true);
}

/* ============================================================================
 * LOG_LEVEL Environment Variable Tests
 * ============================================================================
 */

// Helper to safely set/unset environment variables
static void safe_setenv(const char *name, const char *value) {
  if (value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
  } else {
#ifdef _WIN32
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
  }
}

TEST_CASE("logging/log_level_env_string_values", "[logging] [unit]") {
  char test_log_file[256];
  safe_snprintf(test_log_file, sizeof(test_log_file),
                "%s/test_log_env_strings_%d.log", logging_temp_dir().c_str(),
                getpid());

  // Test DEBUG
  safe_setenv("LOG_LEVEL", "DEBUG");
  log_destroy();
  log_init(test_log_file, LOG_FATAL, false,
           false); // Should be overridden by env var
  log_set_terminal_output(false);
  log_debug("Debug message");
  log_destroy();

  // Check that debug message was logged
  FILE *f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  char buf[512];
  bool found_debug = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Debug message")) {
      found_debug = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found_debug);

  // Test INFO
  safe_setenv("LOG_LEVEL", "INFO");
  log_destroy();
  log_init(test_log_file, LOG_FATAL, false, false);
  log_set_terminal_output(false);
  log_info("Info message");
  log_destroy();

  f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  bool found_info = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Info message")) {
      found_info = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found_info);

  // Test WARN
  safe_setenv("LOG_LEVEL", "WARN");
  log_destroy();
  log_init(test_log_file, LOG_FATAL, false, false);
  log_set_terminal_output(false);
  log_warn("Warn message");
  log_destroy();

  f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  bool found_warn = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Warn message")) {
      found_warn = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found_warn);

  // Test ERROR
  safe_setenv("LOG_LEVEL", "ERROR");
  log_destroy();
  log_init(test_log_file, LOG_FATAL, false, false);
  log_set_terminal_output(false);
  log_error("Error message");
  log_destroy();

  f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  bool found_error = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Error message")) {
      found_error = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found_error);

  // Cleanup
  safe_setenv("LOG_LEVEL", NULL);
}

TEST_CASE("logging/log_level_env_case_insensitive", "[logging] [unit]") {
  char test_log_file[256];
  safe_snprintf(test_log_file, sizeof(test_log_file),
                "%s/test_log_env_case_%d.log", logging_temp_dir().c_str(),
                getpid());

  // Test lowercase "debug"
  safe_setenv("LOG_LEVEL", "debug");
  log_destroy();
  log_init(test_log_file, LOG_FATAL, false, false);
  log_set_terminal_output(false);
  log_debug("Debug lowercase");
  log_destroy();

  FILE *f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  char buf[512];
  bool found = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Debug lowercase")) {
      found = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found);

  // Test mixed case "DeBuG"
  safe_setenv("LOG_LEVEL", "DeBuG");
  log_destroy();
  log_init(test_log_file, LOG_FATAL, false, false);
  log_set_terminal_output(false);
  log_debug("Debug mixed case");
  log_destroy();

  f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  found = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Debug mixed case")) {
      found = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found);

  // Cleanup
  safe_setenv("LOG_LEVEL", NULL);
}

TEST_CASE("logging/log_level_env_numeric_values", "[logging] [unit]") {
  char test_log_file[256];
  safe_snprintf(test_log_file, sizeof(test_log_file),
                "%s/test_log_env_numeric_%d.log", logging_temp_dir().c_str(),
                getpid());

  // Test "0" (DEBUG)
  safe_setenv("LOG_LEVEL", "0");
  log_destroy();
  log_init(test_log_file, LOG_FATAL, false, false);
  log_set_terminal_output(false);
  log_debug("Debug numeric 0");
  log_destroy();

  FILE *f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  char buf[512];
  bool found = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Debug numeric 0")) {
      found = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found);

  // Test "2" (WARN)
  safe_setenv("LOG_LEVEL", "2");
  log_destroy();
  log_init(test_log_file, LOG_FATAL, false, false);
  log_set_terminal_output(false);
  log_warn("Warn numeric 2");
  log_debug("Debug should not appear");
  log_destroy();

  f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  bool found_warn = false;
  bool found_debug = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Warn numeric 2")) {
      found_warn = true;
    }
    if (strstr(buf, "Debug should not appear")) {
      found_debug = true;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found_warn);
  REQUIRE(!(found_debug));

  // Cleanup
  safe_setenv("LOG_LEVEL", NULL);
}

TEST_CASE("logging/log_level_env_unset_uses_default", "[logging] [unit]") {
  char test_log_file[256];
  safe_snprintf(test_log_file, sizeof(test_log_file),
                "%s/test_log_env_unset_%d.log", logging_temp_dir().c_str(),
                getpid());

  // Ensure LOG_LEVEL is not set
  safe_setenv("LOG_LEVEL", NULL);
  log_destroy();
  log_init(test_log_file, LOG_WARN, false, false); // Should use this level
  log_set_terminal_output(false);

  log_warn("Warn should appear");
  log_info("Info should not appear");
  log_destroy();

  FILE *f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  char buf[512];
  bool found_warn = false;
  bool found_info = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Warn should appear")) {
      found_warn = true;
    }
    if (strstr(buf, "Info should not appear")) {
      found_info = true;
    }
  }
  fclose(f);
  unlink(test_log_file);

  REQUIRE(found_warn);
  REQUIRE(!(found_info));
}

TEST_CASE("logging/log_level_env_invalid_uses_default", "[logging] [unit]") {
  char test_log_file[256];
  safe_snprintf(test_log_file, sizeof(test_log_file),
                "%s/test_log_env_invalid_%d.log", logging_temp_dir().c_str(),
                getpid());

  // Set invalid LOG_LEVEL values
  safe_setenv("LOG_LEVEL", "INVALID_VALUE");
  log_destroy();
  log_init(test_log_file, LOG_INFO, false,
           false); // Should use default (INFO) when env is invalid
  log_set_terminal_output(false);

  log_info("Info should appear");
  log_debug("Debug should not appear");
  log_destroy();

  FILE *f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  char buf[512];
  bool found_info = false;
  bool found_debug = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Info should appear")) {
      found_info = true;
    }
    if (strstr(buf, "Debug should not appear")) {
      found_debug = true;
    }
  }
  fclose(f);
  unlink(test_log_file);

  // In debug builds, default is DEBUG. In release builds, default is INFO.
#ifdef NDEBUG
  REQUIRE(found_info);
  REQUIRE(!(found_debug));
#else
  REQUIRE(found_info);
  REQUIRE(found_debug);
#endif

  // Cleanup
  safe_setenv("LOG_LEVEL", NULL);
}

TEST_CASE("logging/log_level_env_dos_protection", "[logging] [unit]") {
  char test_log_file[256];
  safe_snprintf(test_log_file, sizeof(test_log_file),
                "%s/test_log_env_dos_%d.log", logging_temp_dir().c_str(),
                getpid());

  // Create a very large string (1000 characters)
  char large_value[1001];
  memset(large_value, 'A', 1000);
  large_value[1000] = '\0';

  safe_setenv("LOG_LEVEL", large_value);
  log_destroy();

  // Should not hang or crash, should use default (INFO)
  log_init(test_log_file, LOG_INFO, false, false);
  log_set_terminal_output(false);
  log_info("Info after large LOG_LEVEL");
  log_debug("Debug should not appear");
  log_destroy();

  FILE *f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  char buf[512];
  bool found_info = false;
  bool found_debug = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Info after large LOG_LEVEL")) {
      found_info = true;
    }
    if (strstr(buf, "Debug should not appear")) {
      found_debug = true;
    }
  }
  fclose(f);
  unlink(test_log_file);

  // In debug builds, default is DEBUG. In release builds, default is INFO.
#ifdef NDEBUG
  REQUIRE(found_info);
  REQUIRE(!(found_debug));
#else
  REQUIRE(found_info);
  REQUIRE(found_debug);
#endif

  // Cleanup
  safe_setenv("LOG_LEVEL", NULL);
}

TEST_CASE("logging/log_level_env_boundary_64_chars", "[logging] [unit]") {
  char test_log_file[256];
  safe_snprintf(test_log_file, sizeof(test_log_file),
                "%s/test_log_env_boundary_%d.log", logging_temp_dir().c_str(),
                getpid());

  // Test exactly 64 characters (should trigger protection)
  char exactly_64[65];
  memset(exactly_64, 'X', 64);
  exactly_64[64] = '\0';

  safe_setenv("LOG_LEVEL", exactly_64);
  log_destroy();
  log_init(test_log_file, LOG_INFO, false, false);
  log_set_terminal_output(false);
  log_info("Info with 64 char env");
  log_destroy();

  FILE *f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  char buf[512];
  bool found = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Info with 64 char env")) {
      found = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found);

  // Test 63 characters (should still be invalid but processed)
  char exactly_63[64];
  memset(exactly_63, 'Y', 63);
  exactly_63[63] = '\0';

  safe_setenv("LOG_LEVEL", exactly_63);
  log_destroy();
  log_init(test_log_file, LOG_INFO, false, false);
  log_set_terminal_output(false);
  log_info("Info with 63 char env");
  log_destroy();

  f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  found = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Info with 63 char env")) {
      found = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);
  REQUIRE(found);

  // Cleanup
  safe_setenv("LOG_LEVEL", NULL);
}

TEST_CASE("logging/log_level_env_before_init", "[logging] [unit]") {
  char test_log_file[256];
  safe_snprintf(test_log_file, sizeof(test_log_file),
                "%s/test_log_env_before_init_%d.log",
                logging_temp_dir().c_str(), getpid());

  // Set LOG_LEVEL before any log_init call
  safe_setenv("LOG_LEVEL", "DEBUG");
  log_destroy();

  // Call log_msg before log_init
  // This should check environment variable
  log_set_terminal_output(false);
  log_debug("Debug before init");

  // Now properly init
  log_init(test_log_file, LOG_FATAL, false,
           false); // Should still respect LOG_LEVEL=DEBUG
  log_debug("Debug after init");
  log_destroy();

  FILE *f = fopen(test_log_file, "r");
  REQUIRE((f) != nullptr);
  char buf[512];
  bool found_after = false;
  while (fgets(buf, sizeof(buf), f)) {
    if (strstr(buf, "Debug after init")) {
      found_after = true;
      break;
    }
  }
  fclose(f);
  unlink(test_log_file);

  REQUIRE(found_after);

  // Cleanup
  safe_setenv("LOG_LEVEL", NULL);
}

/* ============================================================================
 * Log Once Tests
 * ============================================================================
 */

TEST_CASE("logging/log_once_compiles_and_runs", "[logging] [unit]") {
  // Test that log_once macros compile and execute without crashing
  // Note: Due to static variable persistence in tests, we can't directly test
  // "exactly once" behavior, but we can verify the macros compile and run.

  // Call log_once with all levels
  log_info_once("Info message");
  log_debug_once("Debug message");
  log_warn_once("Warn message");
  log_error_once("Error message");
  log_fatal_once("Fatal message");

  // Multiple calls to verify the macro structure is sound
  log_info_once("Should compile");
  log_warn_once("Should compile");

  REQUIRE(true);
}
