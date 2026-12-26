#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void discovery_password_lock_test_setup(void);
extern "C" void discovery_password_lock_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { discovery_password_lock_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        discovery_password_lock_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      discovery_password_lock_test_teardown();
    }
  }
};
} // namespace

extern "C" void
password_lock_test_unrelated_lookup_proceeds_during_password_verification(void);
TEST_CASE_METHOD(ContractFixture,
                 "discovery_password_lock/"
                 "unrelated_lookup_proceeds_during_password_verification",
                 "[discovery_password_lock] [contract]") {
  password_lock_test_unrelated_lookup_proceeds_during_password_verification();
}
extern "C" void
password_lock_test_revocation_during_password_verification_is_rechecked(void);
TEST_CASE_METHOD(ContractFixture,
                 "discovery_password_lock/"
                 "revocation_during_password_verification_is_rechecked",
                 "[discovery_password_lock] [contract]") {
  password_lock_test_revocation_during_password_verification_is_rechecked();
}
extern "C" void
password_lock_test_capacity_during_password_verification_is_rechecked(void);
TEST_CASE_METHOD(ContractFixture,
                 "discovery_password_lock/"
                 "capacity_during_password_verification_is_rechecked",
                 "[discovery_password_lock] [contract]") {
  password_lock_test_capacity_during_password_verification_is_rechecked();
}
extern "C" void
password_lock_test_replaced_session_cannot_inherit_verified_password(void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_password_lock/replaced_session_cannot_inherit_verified_password",
    "[discovery_password_lock] [contract]") {
  password_lock_test_replaced_session_cannot_inherit_verified_password();
}
extern "C" void password_lock_test_changed_password_requires_a_retry(void);
TEST_CASE_METHOD(ContractFixture,
                 "discovery_password_lock/changed_password_requires_a_retry",
                 "[discovery_password_lock] [contract]") {
  password_lock_test_changed_password_requires_a_retry();
}
extern "C" void
password_lock_test_unlisted_identity_cannot_trigger_password_work(void);
TEST_CASE_METHOD(
    ContractFixture,
    "discovery_password_lock/unlisted_identity_cannot_trigger_password_work",
    "[discovery_password_lock] [contract]") {
  password_lock_test_unlisted_identity_cannot_trigger_password_work();
}
