#include <ascii-chat/common.h>
#include <ascii-chat/log/json.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/otel.h>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <libplatform/filesystem.h>
#include <string>
#include <thread>

namespace fs = std::filesystem;

namespace {
struct LogRecoveryFixture {
  char temp[PLATFORM_MAX_PATH_LENGTH] = {};
  bool terminal_output = log_get_terminal_output();
  log_level_t level = log_get_level();

  LogRecoveryFixture() {
    REQUIRE((platform_mkdtemp(temp, sizeof(temp), "log-recovery")) ==
            (ASCIICHAT_OK));
  }

  ~LogRecoveryFixture() {
    log_destroy();
    log_init(nullptr, level, false, false);
    log_set_terminal_output(terminal_output);
    platform_rmdir_recursive(temp);
  }
};

std::string read_log(const fs::path &path) {
  std::ifstream stream(path, std::ios::binary);
  REQUIRE(stream.is_open());
  return {std::istreambuf_iterator<char>(stream),
          std::istreambuf_iterator<char>()};
}
} // namespace

TEST_CASE_METHOD(LogRecoveryFixture, "logging/recreates deleted live log paths",
                 "[logging][log_recovery][unit]") {
  const fs::path parent = fs::path(temp) / "logs" / "nested";
  const fs::path path = parent / "live.log";
  REQUIRE(fs::create_directories(parent));
  log_init(path.string().c_str(), LOG_INFO, false, false);
  log_set_terminal_output(false);
  log_set_level(LOG_INFO);
  log_info("record before deletion");
  REQUIRE(read_log(path).find("record before deletion") != std::string::npos);

  REQUIRE(fs::remove(path));
  SECTION("file only") { REQUIRE(fs::is_directory(parent)); }
  SECTION("nested parents too") {
    REQUIRE(fs::remove(parent));
    REQUIRE(fs::remove(parent.parent_path()));
    CHECK_FALSE(fs::exists(parent));
  }
  REQUIRE_FALSE(fs::exists(path));

  log_info("first record after deletion");
  REQUIRE(fs::is_directory(parent));
  REQUIRE(fs::is_regular_file(path));
  log_file_msg("second record after deletion");

  const std::string records = read_log(path);
  CHECK(records.find("record before deletion") == std::string::npos);
  CHECK(records.find("first record after deletion") != std::string::npos);
  CHECK(records.find("second record after deletion\n") != std::string::npos);
  CHECK(records.find("Log file was removed or replaced, reopened") !=
        std::string::npos);
}

TEST_CASE_METHOD(LogRecoveryFixture, "logging/reopens replacement JSON log",
                 "[logging][log_recovery][unit]") {
  const fs::path path = fs::path(temp) / "live.json";
  const fs::path old = fs::path(temp) / "moved.json";
  log_init(nullptr, LOG_INFO, false, false);
  log_set_terminal_output(false);
  log_set_level(LOG_INFO);
  REQUIRE((log_set_json_file(path.string().c_str())) == (ASCIICHAT_OK));
  log_info("old JSON record");
  REQUIRE(read_log(path).find("\"message\":\"old JSON record\"") !=
          std::string::npos);
  fs::rename(path, old);
  {
    std::ofstream replacement(path, std::ios::binary);
    REQUIRE(replacement.is_open());
    replacement << "{\"replacement\":true}\n";
  }
  REQUIRE(read_log(path) == "{\"replacement\":true}\n");
  log_info("new JSON record");
  const std::string records = read_log(path);
  CHECK(records.starts_with("{\"replacement\":true}\n"));
  CHECK(records.find("\"message\":\"new JSON record\"") != std::string::npos);
  CHECK(records.find("\"level\":\"WARN\"") != std::string::npos);
  CHECK(read_log(old).find("new JSON record") == std::string::npos);
  CHECK(ascii_otel_failure_operation(ERROR_FILE_OPERATION, nullptr) ==
        ASCII_OTEL_FAILURE_FILESYSTEM);
}

TEST_CASE_METHOD(LogRecoveryFixture,
                 "logging/retries obstructed path with concurrent writers",
                 "[logging][log_recovery][unit]") {
  const fs::path parent = fs::path(temp) / "logs";
  const fs::path path = parent / "live.log";
  REQUIRE(fs::create_directory(parent));
  log_init(path.string().c_str(), LOG_INFO, false, false);
  log_set_terminal_output(false);
  log_set_level(LOG_INFO);
  log_info("before obstruction");
  REQUIRE(fs::remove(path));
  REQUIRE(fs::remove(parent));
  {
    std::ofstream obstruction(parent);
    REQUIRE(obstruction.is_open());
  }
  log_info("during obstruction");
  CHECK(fs::is_regular_file(parent));
  CHECK_FALSE(fs::exists(path));
  REQUIRE(fs::remove(parent));

  for (int cycle = 0; cycle < 12; ++cycle) {
    CAPTURE(cycle);
    std::thread one([cycle] { log_file_msg("writer one cycle=%d", cycle); });
    std::thread two([cycle] { log_file_msg("writer two cycle=%d", cycle); });
    one.join();
    two.join();
    REQUIRE(fs::is_regular_file(path));
    const std::string records = read_log(path);
    CHECK(records.find("writer one cycle=" + std::to_string(cycle) + "\n") !=
          std::string::npos);
    CHECK(records.find("writer two cycle=" + std::to_string(cycle) + "\n") !=
          std::string::npos);
    CHECK(records.find("during obstruction") == std::string::npos);
    REQUIRE(fs::remove(path));
  }
}

TEST_CASE_METHOD(LogRecoveryFixture, "logging/rotates the recovered text log",
                 "[logging][log_recovery][unit]") {
  const fs::path path = fs::path(temp) / "rotated.log";
  log_init(path.string().c_str(), LOG_INFO, false, false);
  log_set_terminal_output(false);
  log_set_level(LOG_INFO);
  log_info("deleted record");
  REQUIRE(fs::remove(path));

  const std::string payload(4000, 'x');
  for (int i = 0; i < 850; ++i) {
    log_file_msg("record-%04d %s", i, payload.c_str());
  }
  log_file_msg("after rotation");

  const std::string records = read_log(path);
  CHECK(records.starts_with("record-"));
  CHECK(records.size() < MAX_LOG_SIZE);
  CHECK(records.size() > MAX_LOG_SIZE / 2);
  CHECK(records.find("record-0000") == std::string::npos);
  CHECK(records.find("Log tail-rotated") != std::string::npos);
  CHECK(records.find("record-0849") != std::string::npos);
  CHECK(records.ends_with("after rotation\n"));
}
