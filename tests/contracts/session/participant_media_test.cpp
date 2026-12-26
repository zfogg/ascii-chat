#include <catch2/catch_test_macros.hpp>

extern "C" void
participant_media_test_startup_failures_and_worker_lifecycle(void);
TEST_CASE("participant_media/startup_failures_and_worker_lifecycle",
          "[participant_media] [contract]") {
  participant_media_test_startup_failures_and_worker_lifecycle();
}
extern "C" void
participant_media_test_stale_startup_tokens_cannot_reactivate_streams(void);
TEST_CASE("participant_media/stale_startup_tokens_cannot_reactivate_streams",
          "[participant_media] [contract]") {
  participant_media_test_stale_startup_tokens_cannot_reactivate_streams();
}
