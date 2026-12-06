/**
 * @weakgroup platform
 * @{
 */

/**
 * @file
 * @ingroup platform
 */

#pragma once

#include <stdbool.h>

#ifdef _WIN32
int windows_service_dispatch(int argc, char **argv, int (*run)(int, char **),
                             void (*stop)(void));
bool windows_service_is_active(void);
void windows_service_ready(void);
#else
static inline bool windows_service_is_active(void) { return false; }

static inline void windows_service_ready(void) {}
#endif

/** @} */
