#pragma once

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <libplatform/system.h>
#include <string>
#include <vector>

// Informational CLI actions terminate the process with _Exit. Run them in a
// child so the test runner can execute its assertions and finish its report.
inline void require_cli_action(std::initializer_list<const char *> arguments,
                               const char *expected_output) {
  const char *build = ASCIICHAT_TEST_BUILD_DIR;
  std::string binary = std::string(build) + "/bin/ascii-chat";
#ifdef _WIN32
  binary += ".exe";
#endif
  std::vector<const char *> argv{binary.c_str()};
  argv.insert(argv.end(), arguments.begin(), arguments.end());
  argv.push_back(nullptr);
  std::vector<char> output(256 * 1024);
  REQUIRE(platform_execute_subprocess(binary.c_str(), argv.data(),
                                      output.data(), output.size(), nullptr,
                                      nullptr) == 0);
  REQUIRE(std::string(output.data()).find(expected_output) !=
          std::string::npos);
}
