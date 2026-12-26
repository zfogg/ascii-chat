#include <catch2/catch_test_macros.hpp>

extern "C" void peer_ready_test_dispatches_on_owner_and_releases_once(void);
TEST_CASE("peer_ready/dispatches_on_owner_and_releases_once",
          "[peer_ready] [contract]") {
  peer_ready_test_dispatches_on_owner_and_releases_once();
}
