#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void clipboard_fixture_set(const wchar_t *text, unsigned int count);
bool clipboard_fixture_closed(void);
int clipboard_fixture_read(char *output, size_t capacity);
void clipboard_fixture_set_path_formatter(int (*formatter)(const char *const *,
                                                           size_t, char *,
                                                           size_t));

#ifdef __cplusplus
}
#endif
