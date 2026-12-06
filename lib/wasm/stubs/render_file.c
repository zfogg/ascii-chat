/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/media/render/renderer.h>

asciichat_error_t render_file_create(const char *, int, int, int, int,
                                     render_file_ctx_t **out) {
  if (!out) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "File renderer creation requires an output context");
  }
  *out = NULL;
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native file rendering unavailable in the browser");
}

asciichat_error_t render_file_write_frame(render_file_ctx_t *, const char *,
                                          uint64_t) {
  return SET_ERRNO(ERROR_NOT_SUPPORTED,
                   "Native file rendering unavailable in the browser");
}

asciichat_error_t render_file_destroy(render_file_ctx_t *) {
  return ASCIICHAT_OK;
}

void render_file_set_snapshot_actual_duration(render_file_ctx_t *, double) {}

/** @} */
