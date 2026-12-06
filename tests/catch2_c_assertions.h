#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void asciichat_c_assert(bool value, const char *expression, const char *file,
                        size_t line, bool fatal);
void asciichat_c_fail(const char *message, const char *file, size_t line);

#ifdef __cplusplus
}
#else
#include <float.h>
#include <math.h>

static inline bool asciichat_test_approx(double actual, double expected) {
  // Match the default relative tolerance used by Catch::Approx.
  double margin =
      isfinite(expected) ? 100.0 * FLT_EPSILON * fabs(expected) : 0.0;
  return actual + margin >= expected && expected + margin >= actual;
}

#define REQUIRE(condition)                                                     \
  asciichat_c_assert(!!(condition), #condition, __FILE__, __LINE__, true)
#define CHECK(condition)                                                       \
  asciichat_c_assert(!!(condition), #condition, __FILE__, __LINE__, false)
#define FAIL(message) asciichat_c_fail(message, __FILE__, __LINE__)
#endif
