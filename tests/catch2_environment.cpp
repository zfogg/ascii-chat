#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/options/rcu.h>
#include <cstdlib>
#include <libplatform/system.h>
namespace {
struct catch2_test_environment {
  catch2_test_environment() {
#ifdef ASCIICHAT_TEST_BUILD_DIR
    if (!std::getenv("BUILD_DIR")) {
      platform_setenv("BUILD_DIR", ASCIICHAT_TEST_BUILD_DIR);
    }
#endif
#ifdef _WIN32
    platform_setenv("TESTING", "1");
    asciichat_shared_init(nullptr, false, true);
    errno_suppress(true);
#endif
  }
};

const catch2_test_environment environment{};
} // namespace
