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
