#include "../../catch2_c_assertions.h"
#include <ascii-chat/common.h>
#include <libplatform/filesystem.h>
#include <libplatform/system.h>
#include <options/rcu.h>
#include <setjmp.h>
static bool help_active;
static unsigned help_toggles, interrupts;
static int forced_exit;
static jmp_buf forced_jump;
static char signal_console[1024];
static void entry_console(log_level_t level, const char *file, int line,
                          const char *function, const char *message) {
  (void)level;
  (void)file;
  (void)line;
  (void)function;
  SAFE_STRNCPY(signal_console, message, sizeof(signal_console));
}
static bool entry_help_active(void) { return help_active; }
static void entry_help_toggle(void) {
  help_active = !help_active;
  ++help_toggles;
}
static void entry_force_exit(int code) {
  forced_exit = code;
  longjmp(forced_jump, 1);
}
#define log_console_impl entry_console
#define keyboard_help_is_active_global entry_help_active
#define keyboard_help_toggle_global entry_help_toggle
#define platform_force_exit entry_force_exit
#define main fixture_application_main
#include "../../../src/main.c"
#undef main
#undef log_console_impl
#undef platform_force_exit
#undef keyboard_help_toggle_global
#undef keyboard_help_is_active_global
// The dispatcher table is retained, but no mode is launched by these contracts.
int server_main(void) { return ASCIICHAT_OK; }
int client_main(void) { return ASCIICHAT_OK; }
int mirror_main(void) { return ASCIICHAT_OK; }
int acds_main(void) { return ASCIICHAT_OK; }
int discovery_main(void) { return ASCIICHAT_OK; }
int mcp_server_main(void) { return ASCIICHAT_OK; }
int api_server_main(void) { return ASCIICHAT_OK; }
asciichat_error_t mcp_stdio_reserve(void) { return ASCIICHAT_OK; }
void mcp_stdio_release(void) {}
// Signal contracts never launch the application or its caption worker.
bool native_captions_init(const char *model, const char *language, bool enabled,
                          bool prepare_before_audio) {
  (void)model;
  (void)language;
  (void)enabled;
  (void)prepare_before_audio;
  return true;
}
void native_captions_destroy(void) {}
bool native_captions_toggle(void) { return false; }
void native_captions_reset(void) {}
void native_captions_media_text(const char *cue) { (void)cue; }
void native_captions_submit(const float *samples, size_t count) {
  (void)samples;
  (void)count;
}
void native_captions_finish(void) {}
bool native_captions_snapshot(char *buffer, size_t capacity) {
  (void)buffer;
  (void)capacity;
  return false;
}
asciichat_error_t caption_export_start(const char *video_path,
                                       const char *sidecar, bool burn,
                                       const char *model,
                                       const char *language) {
  (void)video_path;
  (void)sidecar;
  (void)burn;
  (void)model;
  (void)language;
  return ASCIICHAT_OK;
}
asciichat_error_t caption_export_close(const char *video_path, bool burn) {
  (void)video_path;
  (void)burn;
  return ASCIICHAT_OK;
}
static void interrupted(void) { ++interrupts; }
void entry_signals_test_setup(void) {
  atomic_store_bool(&g_should_exit, false);
  help_active = false;
  help_toggles = 0;
  interrupts = 0;
  forced_exit = 0;
  signal_console[0] = '\0';
  log_init(NULL, LOG_DEV, false, false);
  log_set_terminal_output(false);
  REQUIRE((options_state_init()) == (ASCIICHAT_OK));
  set_interrupt_callback(interrupted);
}
void entry_signals_test_teardown(void) {
  set_interrupt_callback(NULL);
  options_state_destroy();
  CLEAR_ERRNO_ALL();
  log_destroy();
}
void signals_test_signal_exit_sets_the_global_flag_before_notifying_the_mode_owner(
    void) {
  REQUIRE(!(should_exit()));
  signal_exit();
  REQUIRE(should_exit());
  REQUIRE((interrupts) == (1));
  set_interrupt_callback(NULL);
  atomic_store_bool(&g_should_exit, false);
  signal_exit();
  REQUIRE(should_exit());
  REQUIRE((interrupts) == (1));
}
void signals_test_console_close_and_break_follow_help_dismissal_then_shutdown_then_forced_exit(
    void) {
  REQUIRE(!(console_ctrl_handler((console_ctrl_event_t)999)));
  REQUIRE(!(should_exit()));
  REQUIRE((interrupts) == (0));
  help_active = true;
  REQUIRE(console_ctrl_handler(CONSOLE_CTRL_C));
  REQUIRE(!(help_active));
  REQUIRE((help_toggles) == (1));
  REQUIRE(should_exit());
  REQUIRE((interrupts) == (1));
  REQUIRE(console_ctrl_handler(CONSOLE_CTRL_BREAK));
  REQUIRE(should_exit());
  REQUIRE((interrupts) == (1));
  if (setjmp(forced_jump) == 0) {
    console_ctrl_handler(CONSOLE_CLOSE);
    FAIL("Repeated console interrupt did not force exit");
  }
  REQUIRE((forced_exit) == (1));
  REQUIRE((interrupts) == (1));
}
#ifndef _WIN32
void signals_test_posix_interrupt_dismisses_help_and_termination_interrupts_the_owner(
    void) {
  help_active = true;
  handle_sigterm(SIGINT);
  REQUIRE(!(should_exit()));
  REQUIRE((help_toggles) == (1));
  const int signals[] = {SIGINT, SIGTERM, SIGHUP};
  const char *names[] = {"SIGINT", "SIGTERM", "SIGHUP"};
  for (unsigned i = 0; i < ARRAY_SIZE(signals); ++i) {
    atomic_store_bool(&g_should_exit, false);
    handle_sigterm(signals[i]);
    REQUIRE(should_exit());
    REQUIRE((interrupts) == (i + 1));
    REQUIRE(strstr(signal_console, names[i]));
    REQUIRE(strstr(signal_console, "shutting down"));
  }
}
#endif
void signals_test_mode_lookup_rejects_out_of_range_values_and_log_paths_keep_mode_names(
    void) {
  const char *names[] = {[MODE_SERVER] = "server.log",
                         [MODE_CLIENT] = "client.log",
                         [MODE_MIRROR] = "mirror.log",
                         [MODE_DISCOVERY_SERVICE] = "acds.log",
                         [MODE_DISCOVERY] = "discovery.log",
                         [MODE_MCP_SERVER] = "mcp-server.log",
                         [MODE_API_SERVER] = "api-server.log"};
  for (int mode = MODE_SERVER; mode < MODE_INVALID; ++mode) {
    REQUIRE((find_mode((asciichat_mode_t)mode)) != NULL);
    REQUIRE(strcmp((get_mode_log_filename((asciichat_mode_t)mode)),
                   (names[mode])) == 0);
  }
  REQUIRE((find_mode(MODE_INVALID)) == NULL);
  REQUIRE((find_mode((asciichat_mode_t)-1)) == NULL);
  REQUIRE((find_mode((asciichat_mode_t)INT_MAX)) == NULL);
  REQUIRE(strcmp((get_mode_log_filename(MODE_INVALID)), ("ascii-chat.log")) ==
          0);
  char path[PLATFORM_MAX_PATH_LENGTH];
  generate_default_log_path(MODE_DISCOVERY, path, sizeof(path));
  REQUIRE(strstr(path, "discovery.log"));
  path[0] = 'X';
  generate_default_log_path(MODE_SERVER, path, 0);
  REQUIRE((path[0]) == ('X'));
  generate_default_log_path(MODE_SERVER, NULL, sizeof(path));
}
