#define ASCIICHAT_C_SETUP otel_adapter_test_setup
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(adapter_test_bounded_sampling, "otel_adapter/bounded_sampling",
                 "[otel_adapter] [contract]")
ASCIICHAT_C_TEST(adapter_test_dropped_errors, "otel_adapter/dropped_errors",
                 "[otel_adapter] [contract]")
ASCIICHAT_C_TEST(adapter_test_retained_budget, "otel_adapter/retained_budget",
                 "[otel_adapter] [contract]")
ASCIICHAT_C_TEST(adapter_test_sqlite_prepare, "otel_adapter/sqlite_prepare",
                 "[otel_adapter] [contract]")
ASCIICHAT_C_TEST(adapter_test_query_catalog, "otel_adapter/query_catalog",
                 "[otel_adapter] [contract]")
