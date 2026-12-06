#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(participant_media_test_startup_failures_and_worker_lifecycle,
                 "participant_media/startup_failures_and_worker_lifecycle",
                 "[participant_media] [contract]")
ASCIICHAT_C_TEST(
    participant_media_test_stale_startup_tokens_cannot_reactivate_streams,
    "participant_media/stale_startup_tokens_cannot_reactivate_streams",
    "[participant_media] [contract]")
