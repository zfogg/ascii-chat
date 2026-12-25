#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void crypto_client_crypto_test_setup(void);
extern "C" void crypto_client_crypto_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { crypto_client_crypto_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        crypto_client_crypto_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      crypto_client_crypto_test_teardown();
    }
  }
};
} // namespace

extern "C" void
client_crypto_test_automatic_discovery_key_is_pinned_for_lookup(void);
TEST_CASE_METHOD(ContractFixture,
                 "client_crypto/automatic_discovery_key_is_pinned_for_lookup",
                 "[client_crypto] [contract]") {
  client_crypto_test_automatic_discovery_key_is_pinned_for_lookup();
}

extern "C" void
client_crypto_test_discovery_identity_is_verified_and_bound_to_the_expected_server_key(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_crypto/"
    "discovery_identity_is_verified_and_bound_to_the_expected_server_key",
    "[client_crypto] [contract]") {
  client_crypto_test_discovery_identity_is_verified_and_bound_to_the_expected_server_key();
}
extern "C" void
client_crypto_test_failed_discovery_key_verification_does_not_attempt_an_untrusted_lookup(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_crypto/"
    "failed_discovery_key_verification_does_not_attempt_an_untrusted_lookup",
    "[client_crypto] [contract]") {
  client_crypto_test_failed_discovery_key_verification_does_not_attempt_an_untrusted_lookup();
}
extern "C" void
client_crypto_test_discovery_connection_failure_is_fatal_to_required_identity_verification(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_crypto/"
    "discovery_connection_failure_is_fatal_to_required_identity_verification",
    "[client_crypto] [contract]") {
  client_crypto_test_discovery_connection_failure_is_fatal_to_required_identity_verification();
}
extern "C" void
client_crypto_test_failed_discovery_lookup_does_not_publish_an_expected_key(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_crypto/failed_discovery_lookup_does_not_publish_an_expected_key",
    "[client_crypto] [contract]") {
  client_crypto_test_failed_discovery_lookup_does_not_publish_an_expected_key();
}
extern "C" void
client_crypto_test_missing_discovery_session_does_not_publish_an_expected_key(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_crypto/missing_discovery_session_does_not_publish_an_expected_key",
    "[client_crypto] [contract]") {
  client_crypto_test_missing_discovery_session_does_not_publish_an_expected_key();
}
extern "C" void
client_crypto_test_security_preparation_and_checkpoint_failures_do_not_start_identity_lookup(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "client_crypto/"
    "security_preparation_and_checkpoint_failures_do_not_start_identity_lookup",
    "[client_crypto] [contract]") {
  client_crypto_test_security_preparation_and_checkpoint_failures_do_not_start_identity_lookup();
}
