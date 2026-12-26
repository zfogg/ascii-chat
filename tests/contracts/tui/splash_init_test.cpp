#include <catch2/catch_test_macros.hpp>
/* Each Catch2 case starts with a fresh set of splash initialization state. */
#define main splash_standalone_main
#include "../../standalone/tui/splash_init.c"
#undef main

static void setup(void) {
  REQUIRE((asciichat_shared_init(NULL, false, true)) == (ASCIICHAT_OK));
  log_set_terminal_output(true);
}

struct SplashInitFixture {
  SplashInitFixture() { setup(); }
};

TEST_CASE_METHOD(SplashInitFixture,
                 "splash_init/notification_first_call_is_serialized",
                 "[splash_init] [contract]") {
  REQUIRE(competing_initializers(false));
}

TEST_CASE_METHOD(SplashInitFixture,
                 "splash_init/discovery_first_call_is_serialized",
                 "[splash_init] [contract]") {
  REQUIRE(competing_initializers(true));
}
