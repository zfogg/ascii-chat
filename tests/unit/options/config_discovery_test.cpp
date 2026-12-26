#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <tuple>

#include <libplatform/system.h>
extern "C" {
#include <libplatform/filesystem.h>
}
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/options/options.h>
#include <ascii-chat/options/rcu.h>

namespace {

struct ScopedEnvironment {
  const char *name;
  std::optional<std::string> previous;

  ScopedEnvironment(const char *key, const std::filesystem::path &value)
      : name(key) {
    if (const char *current = platform_getenv(name))
      previous = current;
    REQUIRE(platform_setenv(name, value.string().c_str()) == 0);
  }

  ~ScopedEnvironment() {
    if (previous)
      platform_setenv(name, previous->c_str());
    else
      platform_unsetenv(name);
  }
};

struct ConfigDirectories {
  char temporary[PLATFORM_MAX_PATH_LENGTH]{};
  std::filesystem::path user;
  std::filesystem::path system;
#ifdef _WIN32
  platform_application_config_t previous = *platform_application_config();
  std::string application_directory;
  bool owns_system_directory = false;
#endif

  ~ConfigDirectories() {
    options_state_destroy();
    CLEAR_ERRNO_ALL();
#ifdef _WIN32
    platform_set_application_config(&previous);
    if (owns_system_directory)
      platform_rmdir_recursive(system.string().c_str());
#endif
    if (temporary[0])
      platform_rmdir_recursive(temporary);
  }

  void create() {
    REQUIRE(platform_mkdtemp(temporary, sizeof(temporary),
                             "ascii-chat-config-test") == 0);
    const std::filesystem::path root(temporary);
#ifdef _WIN32
    // Windows searches Local AppData through the shell API, independently of
    // the process's APPDATA setting. Reserve a unique application name there.
    std::unique_ptr<char, decltype(&std::free)> data(
        platform_get_data_dir("ascii-chat"), std::free);
    REQUIRE(data);
    std::filesystem::path local(data.get());
    if (!local.has_filename())
      local = local.parent_path();
    application_directory = root.filename().string();
    system = local.parent_path() / application_directory;
    owns_system_directory = std::filesystem::create_directory(system);
    REQUIRE(owns_system_directory);
    auto identity = previous;
    identity.config_directory = application_directory.c_str();
    REQUIRE(platform_set_application_config(&identity) == 0);
    user = root / "user" / application_directory;
#else
    const char *config_dir = platform_application_config()->config_directory;
    user = root / "user" / config_dir;
    system = root / "system" / config_dir;
    REQUIRE(std::filesystem::create_directories(system));
#endif
    REQUIRE(std::filesystem::create_directories(user));
  }
};

void write_config(const std::filesystem::path &directory,
                  const std::string &suffix) {
  const char *contents = suffix == "toml" ? "[terminal]\nwidth = 32\n"
                         : suffix == "json"
                             ? "{\"terminal\": {\"width\": 32}}\n"
                             : "terminal:\n  width: 32\n";
  std::ofstream file(directory / ("config." + suffix));
  file << contents << std::flush;
  REQUIRE(file);
}

} // namespace

TEST_CASE("options initialization checks extensions across config directories",
          "[options][config-discovery]") {
  const auto [user_extension, system_extension] = GENERATE(
      Catch::Generators::table<std::string, std::string>({{"toml", "toml"},
                                                          {"toml", "json"},
                                                          {"toml", "yaml"},
                                                          {"toml", "yml"},
                                                          {"json", "yaml"},
                                                          {"json", "yml"},
                                                          {"yaml", "yml"}}));
  CAPTURE(user_extension, system_extension);

  ConfigDirectories directories;
  directories.create();
#ifdef _WIN32
  ScopedEnvironment user_home("APPDATA", directories.user.parent_path());
#else
  ScopedEnvironment user_home("XDG_CONFIG_HOME",
                              directories.user.parent_path());
  ScopedEnvironment system_home("XDG_CONFIG_DIRS",
                                directories.system.parent_path());
#endif
  write_config(directories.user, user_extension);
  write_config(directories.system, system_extension);

  options_state_destroy();
  CLEAR_ERRNO_ALL();
  char program[] = "ascii-chat";
  char mode[] = "mirror";
  char pattern[] = "--test-pattern";
  char *argv[] = {program, mode, pattern, nullptr};
  const auto result = options_init(3, argv);
  if (user_extension == system_extension) {
    REQUIRE(result == ASCIICHAT_OK);
    CHECK(options_get()->width == 32);
  } else {
    REQUIRE(result == ERROR_CONFIG);
    asciichat_error_context_t error{};
    REQUIRE(HAS_ERRNO(&error));
    CHECK(std::string(error.context_message).find("different extensions") !=
          std::string::npos);
  }
}
