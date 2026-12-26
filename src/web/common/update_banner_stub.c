/**
 * @file
 * @ingroup wasm_bindings
 * @brief Browser builds do not run the native update checker.
 */

#include <stdbool.h>

/** @ingroup wasm_bindings */
bool update_banner_is_checking(void) { return false; }
