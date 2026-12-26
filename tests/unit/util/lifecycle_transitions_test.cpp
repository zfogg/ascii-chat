#include <catch2/catch_test_macros.hpp>

#include <ascii-chat/log/log.h>
#include <libplatform/lifecycle.h>

namespace {
struct LifecycleTransitionsFixture {
  LifecycleTransitionsFixture() { log_init(NULL, LOG_ERROR, false, false); }
  ~LifecycleTransitionsFixture() { log_destroy(); }
};
} // namespace

TEST_CASE_METHOD(
    LifecycleTransitionsFixture,
    "lifecycle_transitions/aborted_initialization_and_completed_destruction_"
    "allow_retry",
    "[lifecycle_transitions] [unit]") {
  lifecycle_t state = LIFECYCLE_INIT;
  REQUIRE_FALSE(lifecycle_is_initialized(&state));
  REQUIRE_FALSE(lifecycle_destroy_once(&state));
  REQUIRE(lifecycle_init_once(&state));
  REQUIRE_FALSE(lifecycle_init_once(&state));
  REQUIRE_FALSE(lifecycle_destroy_once(&state));
  lifecycle_init_abort(&state);
  REQUIRE(lifecycle_init_once(&state));
  lifecycle_init_commit(&state);
  REQUIRE(lifecycle_is_initialized(&state));
  REQUIRE_FALSE(lifecycle_init_once(&state));
  REQUIRE(lifecycle_destroy_once(&state));
  REQUIRE_FALSE(lifecycle_is_initialized(&state));
  REQUIRE_FALSE(lifecycle_destroy_once(&state));
  REQUIRE_FALSE(lifecycle_init_once(&state));
  lifecycle_destroy_commit(&state);
  REQUIRE(lifecycle_init(&state, NULL));
  REQUIRE_FALSE(lifecycle_init(&state, NULL));
  REQUIRE(lifecycle_reset(&state));
  REQUIRE_FALSE(lifecycle_reset(&state));
  REQUIRE(lifecycle_init(&state, "retry"));
  REQUIRE(lifecycle_shutdown(&state));
  REQUIRE_FALSE(lifecycle_shutdown(&state));
}

TEST_CASE_METHOD(
    LifecycleTransitionsFixture,
    "lifecycle_transitions/permanent_shutdown_prevents_reinitialization",
    "[lifecycle_transitions] [unit]") {
  lifecycle_t unused = LIFECYCLE_INIT, initialized = LIFECYCLE_INIT;
  REQUIRE_FALSE(lifecycle_shutdown_forever(&unused));
  REQUIRE(lifecycle_is_dead(&unused));
  REQUIRE(lifecycle_init(&initialized, "permanent"));
  REQUIRE(lifecycle_shutdown_forever(&initialized));
  lifecycle_t *states[] = {&unused, &initialized};
  for (size_t i = 0; i < 2; ++i) {
    REQUIRE(lifecycle_is_dead(states[i]));
    REQUIRE_FALSE(lifecycle_shutdown_forever(states[i]));
    REQUIRE_FALSE(lifecycle_init(states[i], "dead"));
    REQUIRE_FALSE(lifecycle_init_once(states[i]));
    REQUIRE_FALSE(lifecycle_destroy_once(states[i]));
    REQUIRE_FALSE(lifecycle_shutdown(states[i]));
    REQUIRE_FALSE(lifecycle_reset(states[i]));
  }
}

TEST_CASE_METHOD(
    LifecycleTransitionsFixture,
    "lifecycle_transitions/owned_sync_primitives_can_be_used_after_each_"
    "reinitialization",
    "[lifecycle_transitions] [unit]") {
  mutex_t mutex;
  rwlock_t rwlock;
  lifecycle_t locked = LIFECYCLE_INIT_MUTEX(&mutex),
              shared = LIFECYCLE_INIT_RWLOCK(&rwlock);
  for (int cycle = 0; cycle < 2; ++cycle) {
    REQUIRE(lifecycle_init(&locked, "lifecycle-mutex"));
    REQUIRE(lifecycle_init(&shared, "lifecycle-rwlock"));
    mutex_lock(&mutex);
    mutex_unlock(&mutex);
    rwlock_wrlock(&rwlock);
    rwlock_wrunlock(&rwlock);
    REQUIRE((cycle ? lifecycle_shutdown(&locked) : lifecycle_reset(&locked)));
    REQUIRE((cycle ? lifecycle_shutdown(&shared) : lifecycle_reset(&shared)));
  }
}

TEST_CASE_METHOD(
    LifecycleTransitionsFixture,
    "lifecycle_transitions/absent_handles_are_safe_for_optional_cleanup",
    "[lifecycle_transitions] [unit]") {
  REQUIRE_FALSE(lifecycle_init(NULL, NULL));
  REQUIRE_FALSE(lifecycle_init_once(NULL));
  lifecycle_init_abort(NULL);
  lifecycle_init_commit(NULL);
  lifecycle_destroy_commit(NULL);
  REQUIRE_FALSE(lifecycle_destroy_once(NULL));
  REQUIRE_FALSE(lifecycle_shutdown(NULL));
  REQUIRE_FALSE(lifecycle_shutdown_forever(NULL));
  REQUIRE_FALSE(lifecycle_reset(NULL));
  REQUIRE_FALSE(lifecycle_is_initialized(NULL));
  REQUIRE_FALSE(lifecycle_is_dead(NULL));
}
