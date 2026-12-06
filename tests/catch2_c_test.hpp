#pragma once

#include <catch2/catch_test_macros.hpp>

#ifdef ASCIICHAT_C_SETUP
extern "C" void ASCIICHAT_C_SETUP(void);
#endif
#ifdef ASCIICHAT_C_TEARDOWN
extern "C" void ASCIICHAT_C_TEARDOWN(void);
#endif

static inline void asciichat_run_c_test(void (*test)(void)) {
#ifdef ASCIICHAT_C_SETUP
  ASCIICHAT_C_SETUP();
#endif
#ifdef ASCIICHAT_C_TEARDOWN
  try {
    test();
  } catch (...) {
    ASCIICHAT_C_TEARDOWN();
    throw;
  }
  ASCIICHAT_C_TEARDOWN();
#else
  test();
#endif
}

#define ASCIICHAT_C_TEST(test, name, tags)                                     \
  extern "C" void test(void);                                                  \
  TEST_CASE(name, tags) { asciichat_run_c_test(test); }
