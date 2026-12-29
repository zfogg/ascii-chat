#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void mcp_http_concurrency_test_setup(void);
extern "C" void mcp_http_concurrency_test_teardown(void);

namespace {
struct HttpConcurrencyFixture {
  HttpConcurrencyFixture() { mcp_http_concurrency_test_setup(); }
  ~HttpConcurrencyFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        mcp_http_concurrency_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      mcp_http_concurrency_test_teardown();
    }
  }
};
} // namespace

extern "C" void
mcp_http_concurrency_test_concurrent_admission_completion_and_active_count(
    void);
TEST_CASE_METHOD(
    HttpConcurrencyFixture,
    "mcp_http_concurrency/concurrent_admission_completion_and_active_count",
    "[mcp_http][contract][concurrency]") {
  mcp_http_concurrency_test_concurrent_admission_completion_and_active_count();
}

extern "C" void
mcp_http_concurrency_test_coordinated_shutdown_under_concurrent_admission_and_completion(
    void);
TEST_CASE_METHOD(
    HttpConcurrencyFixture,
    "mcp_http_concurrency/"
    "coordinated_shutdown_under_concurrent_admission_and_completion",
    "[mcp_http][contract][concurrency]") {
  mcp_http_concurrency_test_coordinated_shutdown_under_concurrent_admission_and_completion();
}
