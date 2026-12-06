#define ASCIICHAT_C_SETUP discovery_password_lock_test_setup
#define ASCIICHAT_C_TEARDOWN discovery_password_lock_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    password_lock_test_unrelated_lookup_proceeds_during_password_verification,
    "discovery_password_lock/"
    "unrelated_lookup_proceeds_during_password_verification",
    "[discovery_password_lock] [contract]")
ASCIICHAT_C_TEST(
    password_lock_test_revocation_during_password_verification_is_rechecked,
    "discovery_password_lock/"
    "revocation_during_password_verification_is_rechecked",
    "[discovery_password_lock] [contract]")
ASCIICHAT_C_TEST(
    password_lock_test_capacity_during_password_verification_is_rechecked,
    "discovery_password_lock/"
    "capacity_during_password_verification_is_rechecked",
    "[discovery_password_lock] [contract]")
ASCIICHAT_C_TEST(
    password_lock_test_replaced_session_cannot_inherit_verified_password,
    "discovery_password_lock/replaced_session_cannot_inherit_verified_password",
    "[discovery_password_lock] [contract]")
ASCIICHAT_C_TEST(password_lock_test_changed_password_requires_a_retry,
                 "discovery_password_lock/changed_password_requires_a_retry",
                 "[discovery_password_lock] [contract]")
ASCIICHAT_C_TEST(
    password_lock_test_unlisted_identity_cannot_trigger_password_work,
    "discovery_password_lock/unlisted_identity_cannot_trigger_password_work",
    "[discovery_password_lock] [contract]")
