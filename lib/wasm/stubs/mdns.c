/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/tui/mdns.h>

ui_mdns_server_t *ui_mdns_query(const ui_mdns_config_t *, int *out_count) {
  if (out_count) {
    *out_count = 0;
  }
  SET_ERRNO(ERROR_NOT_SUPPORTED,
            "Native mDNS discovery unavailable in the browser");
  return NULL;
}

const char *ui_mdns_get_best_address(const ui_mdns_server_t *) { return NULL; }

int ui_mdns_select(const ui_mdns_server_t *, int) { return -1; }

void ui_mdns_free_results(ui_mdns_server_t *) {}

/** @} */
