#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void asciichat_c_assert(bool value, const char *expression, const char *file, size_t line, bool fatal);
void asciichat_c_fail(const char *message, const char *file, size_t line);

#ifdef __cplusplus
}
#else
#define REQUIRE(condition) asciichat_c_assert(!!(condition), #condition, __FILE__, __LINE__, true)
#define CHECK(condition) asciichat_c_assert(!!(condition), #condition, __FILE__, __LINE__, false)
#define FAIL(message) asciichat_c_fail(message, __FILE__, __LINE__)
#endif
