/**
 * @weakgroup debug_util
 * @{
 */

/**
 * @file
 * @ingroup debug_util
 */

#pragma once
#include <libplatform/debug/memory.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Suppress the automatic allocator report for commands with dedicated output.
 */
void memory_report_set_quiet(bool quiet);

#ifdef __cplusplus
}
#endif

/** @} */
