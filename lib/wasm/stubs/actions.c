/**
 * @file
 * @ingroup wasm_platform
 * @brief Browser replacements for native command-line actions.
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <ascii-chat/options/actions.h>
#include <stddef.h>
#include <string.h>

// Action functions not supported in the browser
void action_completions(const char *, const char *) {
  // No-op - shell completions not supported in WASM
}

void action_list_webcams(void) {
  // No-op - webcam listing not supported in the browser
}

void action_list_microphones(void) {
  // No-op - microphone listing not supported in the browser
}

void action_list_speakers(void) {
  // No-op - speaker listing not supported in the browser
}

void action_create_config(const char *) {
  // No-op - config file creation not supported in WASM
}

void action_create_config_with_format(const char *, flags_config_format_t) {
  // No-op - config file creation not supported in WASM
}

void action_create_manpage(const char *) {
  // No-op - man page creation not supported in WASM
}

void actions_defer(deferred_action_t, const action_args_t *) {
  // No-op - no deferred actions in the browser
}

void actions_execute_deferred(void) {
  // No-op - no deferred actions in the browser
}

void action_show_capabilities(void) {
  // No-op - capabilities not shown in WASM
}

void action_show_capabilities_immediate(void) {
  // No-op - capabilities not shown in WASM
}

void action_check_update(void) {
  // No-op - update checking not supported in WASM
}

void action_check_update_immediate(void) {
  // No-op - update checking not supported in WASM
}

option_action_fn options_action_callback(const char *name, bool immediate) {
  static const struct {
    const char *name;
    option_action_fn callback;
    option_action_fn early_callback;
  } actions[] = {
      {"list-webcams", action_list_webcams, action_list_webcams},
      {"list-microphones", action_list_microphones, action_list_microphones},
      {"list-speakers", action_list_speakers, action_list_speakers},
      {"show-capabilities", action_show_capabilities, NULL},
      {"check-update", action_check_update, action_check_update_immediate},
  };
  if (!name)
    return NULL;
  for (size_t i = 0; i < sizeof(actions) / sizeof(actions[0]); ++i) {
    if (strcmp(name, actions[i].name) == 0)
      return immediate ? actions[i].early_callback : actions[i].callback;
  }
  return NULL;
}

/** @} */
