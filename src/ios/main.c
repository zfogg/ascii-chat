#include "main.h"

#include "../main.h"
#include <ascii-chat/options/runtime.h>
#include <ascii-chat/debug/errno.h>
#include <ascii-chat/os/ios/render_bridge.h>
#include <ascii-chat/platform/ios/stdin_bridge.h>
#include <ascii-chat/stats/runtime.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/tui/errno_stacks.h>
#include <ascii-chat/tui/keyboard_help.h>
#include <ascii-chat/tui/sync.h>
#include <ascii-chat/tui/update_banner.h>
#include <os/log.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

extern int asciichat_main(int argc, char **argv);

static _Atomic int g_ios_running;
static _Atomic int g_ios_last_result;
static char g_ios_last_error[512];
static char g_ios_session_string[128];
static char g_ios_server_address[256];
#define IOS_OPTIONS_JSON_CAPACITY (128U * 1024U)
static char g_ios_options_json[IOS_OPTIONS_JSON_CAPACITY];

/* Native controls use the same shared help renderer as the terminal shortcut.
 */
void asciichat_ios_toggle_help(void) {
  int fd = ui_controller_active_fd();
  keyboard_help_toggle_terminal(fd);
}

void asciichat_ios_clear_tui_surface(void) {
  static const char clear[] = "\033[2J\033[H";
  (void)ios_render_bridge_write(STDOUT_FILENO, clear, sizeof(clear) - 1);
  ios_render_bridge_request_flush();
}

void asciichat_ios_redraw_tui(void) {
  ui_controller_redraw();
  ios_render_bridge_request_flush();
}

void asciichat_ios_deactivate_tui(void) {
  ui_controller_select_interactive(-1);
  ui_controller_redraw();
  ios_render_bridge_request_flush();
}

void asciichat_ios_activate_tui(int item) {
  int fd = ui_controller_active_fd();
  switch (item) {
  case 0:
    asciichat_ios_toggle_help();
    break;
  case 1:
    ui_controller_toggle_logs();
    break;
  case 2:
    (void)stats_runtime_start("mirror", 0);
    stats_runtime_toggle();
    break;
  case 3:
    if (ui_sync_start(fd) == ASCIICHAT_OK) {
      ui_controller_select_interactive(UI_SCREEN_SYNC);
      ui_controller_redraw();
    }
    break;
  case 4:
    ui_errno_stacks_toggle();
    if (ui_errno_stacks_visible())
      ui_controller_select_interactive(UI_SCREEN_ERRNO);
    break;
  case 5:
    update_banner_toggle_overlay();
    if (update_banner_is_overlay_open())
      ui_controller_select_interactive(UI_SCREEN_UPDATE);
    break;
  case 6: {
    static const char key = 'o';
    (void)ios_stdin_bridge_push(&key, 1);
    break;
  }
  default:
    break;
  }
  /* Native TUI selection must publish its first frame before Swift dismisses
   * the switcher; otherwise the black render surface can be exposed briefly
   * (or indefinitely for TUIs without a producer-driven repaint). */
  ui_controller_redraw();
}

void asciichat_ios_set_session_string(const char *session_string) {
  if (!session_string) {
    g_ios_session_string[0] = '\0';
    return;
  }
  snprintf(g_ios_session_string, sizeof(g_ios_session_string), "%s",
           session_string);
}

void asciichat_ios_set_server_address(const char *address) {
  if (!address) {
    g_ios_server_address[0] = '\0';
    return;
  }
  snprintf(g_ios_server_address, sizeof(g_ios_server_address), "%s", address);
}

void asciichat_ios_set_options_json(const char *json) {
  if (!json) {
    g_ios_options_json[0] = '\0';
    return;
  }
  const size_t length = strlen(json);
  if (length >= sizeof(g_ios_options_json)) {
    g_ios_options_json[0] = '\0';
    os_log_error(OS_LOG_DEFAULT,
                 "iOS options snapshot is too large (%{public}zu bytes)",
                 length);
    return;
  }
  memcpy(g_ios_options_json, json, length + 1);
}

void asciichat_ios_apply_pending_options(void) {
  if (g_ios_options_json[0] == '\0')
    return;
  asciichat_error_t result =
      options_apply_json(g_ios_options_json, strlen(g_ios_options_json),
                         OPTIONS_REVISION_ANY, OPTIONS_ORIGIN_LOCAL, NULL);
  if (result != ASCIICHAT_OK)
    os_log_error(OS_LOG_DEFAULT,
                 "iOS persisted options patch was rejected: %{public}s",
                 asciichat_error_format(NULL, result));
}

int asciichat_ios_main(asciichat_ios_mode_t mode) {
  os_log(OS_LOG_DEFAULT, "iOS native session starting mode=%d", mode);
  if (!asciichat_ios_mode_available(mode)) {
    g_ios_last_result = -1;
    return -1;
  }
  static char program[] = "ascii-chat-ios";
  static char mirror[] = "mirror";
  static char client[] = "client";
  static char splash[] = "--splash-screen=false";
  static char color[] = "--color-mode=truecolor";
  /* The iOS render bridge is a truecolor display even though it is not a
   * POSIX TTY. Keep the shared client capability negotiation from treating
   * the native surface as monochrome. */
  static char color_enabled[] = "--color=true";
  static char ios_otel_telemetry[] = "--otel-enabled-telemetry=none";
  static char ios_render_font[] = "--render-font=DejaVu Sans Mono";
  // Zero lets a real camera keep its negotiated delivery rate. Synthetic
  // sources select the 60 FPS default in the shared capture pipeline.
  static char fps[] = "--fps=30";
#ifdef ASCIICHAT_IOS_SIMULATOR
  static char simulator_audio[] = "--audio=false";
  static char simulator_test_audio[] = "--test-audio";
  static char simulator_waveform[] = "--waveform";
  static char simulator_no_auth[] = "--no-auth";
  static char simulator_no_encrypt[] = "--no-encrypt";
  static char simulator_no_webrtc[] = "--no-webrtc";
  static char simulator_discovery_service[256] =
      "--discovery-service=ws://127.0.0.1:27227";
  static char simulator_discovery_insecure[] = "--discovery-insecure";
#endif
  int render_cols = 0;
  int render_rows = 0;
  ios_render_bridge_get_dimensions(&render_cols, &render_rows);
  os_log(OS_LOG_DEFAULT, "iOS native dimensions cols=%d rows=%d", render_cols,
         render_rows);
  if (render_cols <= 0 || render_rows <= 0) {
    g_ios_last_result = -1;
    return -1;
  }
  static char width[32];
  static char height[32];
  snprintf(width, sizeof(width), "--width=%d", render_cols);
  snprintf(height, sizeof(height), "--height=%d", render_rows);
#ifdef ASCIICHAT_IOS_SIMULATOR
  static char test_pattern[] = "--test-pattern=1";
#endif
  char *mode_name = mode == ASCIICHAT_IOS_MODE_CLIENT ? client : mirror;
  /* Synthetic frames are a simulator mirror aid; network clients must use
   * their negotiated remote media instead. */
  char *argv[] = {program, NULL, NULL, NULL, NULL, NULL, NULL,
                  NULL,    NULL, NULL, NULL, NULL, NULL};
  int argc = 1;
  if (mode == ASCIICHAT_IOS_MODE_DISCOVERY) {
    argv[argc++] = ios_otel_telemetry;
    argv[argc++] = ios_render_font;
  }
  /* --color is a binary-level option and must precede the mode token. */
  if (mode != ASCIICHAT_IOS_MODE_DISCOVERY)
    argv[argc++] = color_enabled;
  /* Discovery is the binary's default session-string mode. Its positional
   * session must precede options, while client and mirror retain their mode
   * token and accept positional values after the shared options. */
  if (mode == ASCIICHAT_IOS_MODE_DISCOVERY) {
    if (g_ios_session_string[0] != '\0')
      argv[argc++] = g_ios_session_string;
  } else {
    argv[argc++] = mode_name;
    if (mode == ASCIICHAT_IOS_MODE_CLIENT && g_ios_server_address[0] != '\0')
      argv[argc++] = g_ios_server_address;
  }
  if (mode == ASCIICHAT_IOS_MODE_MIRROR || mode == ASCIICHAT_IOS_MODE_CLIENT)
    argv[argc++] = splash;
  if (mode != ASCIICHAT_IOS_MODE_DISCOVERY) {
    argv[argc++] = color;
    argv[argc++] = fps;
    argv[argc++] = width;
    argv[argc++] = height;
  } else {
    static char discovery_width[] = "--width=40";
    static char discovery_height[] = "--height=20";
    argv[argc++] = discovery_width;
    argv[argc++] = discovery_height;
  }
#ifdef ASCIICHAT_IOS_SIMULATOR
  if (mode == ASCIICHAT_IOS_MODE_CLIENT)
    argv[argc++] = simulator_audio;
  if (mode == ASCIICHAT_IOS_MODE_MIRROR || mode == ASCIICHAT_IOS_MODE_CLIENT)
    argv[argc++] = simulator_test_audio;
  if (mode == ASCIICHAT_IOS_MODE_MIRROR)
    argv[argc++] = simulator_waveform;
  if (mode == ASCIICHAT_IOS_MODE_CLIENT || mode == ASCIICHAT_IOS_MODE_DISCOVERY) {
    /* Simulator smoke fixtures have no keychain identity or interactive TOFU
     * prompt. Keep this deterministic while leaving device security defaults
     * and the shared client authentication path intact. */
    argv[argc++] = simulator_no_auth;
    argv[argc++] = simulator_no_encrypt;
    if (mode == ASCIICHAT_IOS_MODE_DISCOVERY)
      argv[argc++] = simulator_no_webrtc;
  }
  if (mode == ASCIICHAT_IOS_MODE_DISCOVERY) {
    const char *discovery_host = getenv("ASCII_CHAT_IOS_DISCOVERY_SERVICE");
    if (discovery_host && discovery_host[0])
      snprintf(simulator_discovery_service,
               sizeof(simulator_discovery_service),
               "--discovery-service=%s", discovery_host);
    argv[argc++] = simulator_discovery_service;
    argv[argc++] = simulator_discovery_insecure;
  }
  // The simulator has no camera device. Use the shared synthetic source for
  // client transport tests; device builds always use the native camera path.
  if (mode == ASCIICHAT_IOS_MODE_CLIENT || mode == ASCIICHAT_IOS_MODE_DISCOVERY) {
    argv[argc++] = test_pattern;
  }
#endif
  ios_stdin_bridge_reset();
  atomic_store_explicit(&g_ios_running, 1, memory_order_release);
  atomic_store_explicit(&g_ios_last_result, 0, memory_order_release);
  g_ios_last_error[0] = '\0';
  os_log(OS_LOG_DEFAULT, "iOS native entering asciichat_main");
  for (int i = 0; i < argc; i++)
    os_log(OS_LOG_DEFAULT, "iOS argv[%d]=%{public}s", i, argv[i]);
  int result = asciichat_main(argc, argv);
  snprintf(g_ios_last_error, sizeof(g_ios_last_error), "%s",
           result == 0 ? "" : asciichat_error_format(NULL, result));
  if (result != 0)
    os_log_error(OS_LOG_DEFAULT, "iOS native session error: %{public}s",
                 g_ios_last_error);
  if (result != 0) {
    asciichat_error_context_t context;
    if (HAS_ERRNO(&context))
      os_log_error(OS_LOG_DEFAULT, "iOS native error detail: %{public}s",
                   context.context_message);
  }
  os_log(OS_LOG_DEFAULT, "iOS native session finished result=%d", result);
  atomic_store_explicit(&g_ios_last_result, result, memory_order_release);
  atomic_store_explicit(&g_ios_running, 0, memory_order_release);
  ios_stdin_bridge_reset();
  return result;
}

int asciichat_ios_mode_available(asciichat_ios_mode_t mode) {
  return mode == ASCIICHAT_IOS_MODE_MIRROR ||
         mode == ASCIICHAT_IOS_MODE_CLIENT ||
         mode == ASCIICHAT_IOS_MODE_DISCOVERY;
}

const char *asciichat_ios_mode_name(asciichat_ios_mode_t mode) {
  switch (mode) {
  case ASCIICHAT_IOS_MODE_MIRROR:
    return "Mirror";
  case ASCIICHAT_IOS_MODE_CLIENT:
    return "Client";
  case ASCIICHAT_IOS_MODE_DISCOVERY:
    return "Discovery";
  default:
    return "Unknown";
  }
}

int asciichat_ios_is_running(void) {
  return atomic_load_explicit(&g_ios_running, memory_order_acquire);
}
int asciichat_ios_last_result(void) {
  return atomic_load_explicit(&g_ios_last_result, memory_order_acquire);
}

const char *asciichat_ios_last_error(void) { return g_ios_last_error; }

void asciichat_ios_request_stop(void) { signal_exit(); }
