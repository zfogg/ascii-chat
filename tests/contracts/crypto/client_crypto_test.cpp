#define ASCIICHAT_C_SETUP crypto_client_crypto_test_setup
#define ASCIICHAT_C_TEARDOWN crypto_client_crypto_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    client_crypto_test_automatic_discovery_key_is_pinned_for_lookup,
    "client_crypto/automatic_discovery_key_is_pinned_for_lookup",
    "[client_crypto] [contract]")

ASCIICHAT_C_TEST(
    client_crypto_test_discovery_identity_is_verified_and_bound_to_the_expected_server_key,
    "client_crypto/"
    "discovery_identity_is_verified_and_bound_to_the_expected_server_key",
    "[client_crypto] [contract]")
ASCIICHAT_C_TEST(
    client_crypto_test_failed_discovery_key_verification_does_not_attempt_an_untrusted_lookup,
    "client_crypto/"
    "failed_discovery_key_verification_does_not_attempt_an_untrusted_lookup",
    "[client_crypto] [contract]")
ASCIICHAT_C_TEST(
    client_crypto_test_discovery_connection_failure_is_fatal_to_required_identity_verification,
    "client_crypto/"
    "discovery_connection_failure_is_fatal_to_required_identity_verification",
    "[client_crypto] [contract]")
ASCIICHAT_C_TEST(
    client_crypto_test_failed_discovery_lookup_does_not_publish_an_expected_key,
    "client_crypto/failed_discovery_lookup_does_not_publish_an_expected_key",
    "[client_crypto] [contract]")
ASCIICHAT_C_TEST(
    client_crypto_test_missing_discovery_session_does_not_publish_an_expected_key,
    "client_crypto/missing_discovery_session_does_not_publish_an_expected_key",
    "[client_crypto] [contract]")
ASCIICHAT_C_TEST(
    client_crypto_test_security_preparation_and_checkpoint_failures_do_not_start_identity_lookup,
    "client_crypto/"
    "security_preparation_and_checkpoint_failures_do_not_start_identity_lookup",
    "[client_crypto] [contract]")
