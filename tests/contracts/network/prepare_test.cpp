#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void network_prepare_test_setup(void);
extern "C" void network_prepare_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { network_prepare_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        network_prepare_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      network_prepare_test_teardown();
    }
  }
};
} // namespace

extern "C" void prepare_test_wire_headers_and_crc(void);
TEST_CASE_METHOD(ContractFixture, "prepare/wire_headers_and_crc",
                 "[prepare] [contract]") {
  prepare_test_wire_headers_and_crc();
}
extern "C" void prepare_test_retained_async_owners(void);
TEST_CASE_METHOD(ContractFixture, "prepare/retained_async_owners",
                 "[prepare] [contract]") {
  prepare_test_retained_async_owners();
}
extern "C" void prepare_test_sync_plain(void);
TEST_CASE_METHOD(ContractFixture, "prepare/sync_plain",
                 "[prepare] [contract]") {
  prepare_test_sync_plain();
}
extern "C" void prepare_test_sync_encrypted(void);
TEST_CASE_METHOD(ContractFixture, "prepare/sync_encrypted",
                 "[prepare] [contract]") {
  prepare_test_sync_encrypted();
}
extern "C" void prepare_test_async_plain(void);
TEST_CASE_METHOD(ContractFixture, "prepare/async_plain",
                 "[prepare] [contract]") {
  prepare_test_async_plain();
}
extern "C" void prepare_test_async_encrypted(void);
TEST_CASE_METHOD(ContractFixture, "prepare/async_encrypted",
                 "[prepare] [contract]") {
  prepare_test_async_encrypted();
}
