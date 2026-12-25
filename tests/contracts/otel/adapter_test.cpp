#include <catch2/catch_test_macros.hpp>

extern "C" void otel_adapter_test_setup(void);

namespace {
struct ContractFixture {
  ContractFixture() { otel_adapter_test_setup(); }
};
} // namespace

extern "C" void adapter_test_bounded_sampling(void);
TEST_CASE_METHOD(ContractFixture, "otel_adapter/bounded_sampling",
                 "[otel_adapter] [contract]") {
  adapter_test_bounded_sampling();
}
extern "C" void adapter_test_dropped_errors(void);
TEST_CASE_METHOD(ContractFixture, "otel_adapter/dropped_errors",
                 "[otel_adapter] [contract]") {
  adapter_test_dropped_errors();
}
extern "C" void adapter_test_retained_budget(void);
TEST_CASE_METHOD(ContractFixture, "otel_adapter/retained_budget",
                 "[otel_adapter] [contract]") {
  adapter_test_retained_budget();
}
extern "C" void adapter_test_sqlite_prepare(void);
TEST_CASE_METHOD(ContractFixture, "otel_adapter/sqlite_prepare",
                 "[otel_adapter] [contract]") {
  adapter_test_sqlite_prepare();
}
extern "C" void adapter_test_query_catalog(void);
TEST_CASE_METHOD(ContractFixture, "otel_adapter/query_catalog",
                 "[otel_adapter] [contract]") {
  adapter_test_query_catalog();
}
