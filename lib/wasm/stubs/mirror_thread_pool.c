/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/thread_pool.h>

asciichat_error_t thread_pool_spawn(thread_pool_t *, void *(*)(void *), void *,
                                    int, const char *) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native thread pool unavailable in the browser mirror");
}

asciichat_error_t thread_pool_stop_all(thread_pool_t *) { return ASCIICHAT_OK; }

/** @} */
