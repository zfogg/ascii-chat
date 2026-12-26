#include "catch2_c_assertions.h"

#include <catch2/internal/catch_assertion_handler.hpp>

void asciichat_c_assert(bool value, const char *expression, const char *file,
                        size_t line, bool fatal) {
  auto disposition = fatal ? Catch::ResultDisposition::Normal
                           : Catch::ResultDisposition::ContinueOnFailure;
  Catch::AssertionHandler handler(fatal ? "REQUIRE" : "CHECK", {file, line},
                                  expression, disposition);
  handler.handleExpr(Catch::Decomposer{} <= value);
  handler.complete();
}

void asciichat_c_fail(const char *message, const char *file, size_t line) {
  Catch::AssertionHandler handler("FAIL", {file, line}, {},
                                  Catch::ResultDisposition::Normal);
  handler.handleMessage(Catch::ResultWas::ExplicitFailure, message);
  handler.complete();
}
