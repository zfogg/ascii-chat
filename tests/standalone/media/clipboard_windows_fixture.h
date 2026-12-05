#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void clipboard_fixture_set(const wchar_t *text, unsigned int count);
bool clipboard_fixture_closed(void);

#ifdef __cplusplus
}
#endif
