
/* Storage capacities in elements; text buffers include the terminating NUL. */
#define MAIN_LOG_OUT_BUFFER_SIZE 64
#define MAIN_JSON_FILENAME_BUFFER_SIZE 256

#include <ascii-chat/debug/errno.h>
#include <ascii-chat/debug/stats.h>
#include <ascii-chat/otel.h>
#include <ascii-chat/stats/runtime.h>
/**
 * @file
 * @ingroup main
 * @brief ascii-chat Unified Binary - Mode Dispatcher and Entry Point
 *
 * This file implements the main entry point for the unified ascii-chat binary,
 * which provides server, client, mirror, and discovery service functionality
 * in a single executable.
 *
 * The dispatcher now delegates ALL option parsing (including mode detection
 * and binary-level options) to options_init(), then simply dispatches to the
 * appropriate mode-specific entry point based on the detected mode.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date 2025
 * @version 3.0
 *
 * Fix: CMAKE_OSX_SYSROOT properly configured for macOS builds
 * WebRTC: Pass CMAKE_OSX_SYSROOT to subprocess for Threads discovery
 * Test: Running macOS builds with WebRTC Threads fix
 */

/**
 * @weakgroup main
 * @{
 */

#include <ascii-chat/tui/notice.h>
#include <ascii-chat/video/ascii/simd/dispatch.h>

#include <ascii-chat/tui/controller.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Mode-specific entry points
#include "api-server/main.h"
#include "client/main.h"
#include "discovery-service/main.h"
#include "discovery/main.h"
#include "mcp-server/mcp.h"
#include "mirror/main.h"
#include "server/main.h"
#include <ascii-chat/discovery/session.h>
#include <ascii-chat/util/random.h>
#include <options/registry/core.h>
#include <options/registry/database.h>

// Global exit API (exported in main.h)
#include "main.h"
#include "windows_service.h"
#ifdef _WIN32
#include <crtdbg.h>
#include <uv.h>
#include <windows.h>
#endif

#include "caption_export.h"
#include "captions.h"
#include <ascii-chat/app_callbacks.h>
#include <libplatform/filesystem.h>

// Keyboard help UI
#include <ascii-chat/tui/keyboard_help.h>

// Utilities
#include <ascii-chat/util/env.h>
#include <ascii-chat/util/string.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/util/utf8.h>
#include <libplatform/util/string.h>

// Common headers for version info and initialization
#include <ascii-chat/common.h>
#include <ascii-chat/debug/coverage.h>
#include <ascii-chat/debug/named.h>
#include <ascii-chat/log/grep.h>
#include <ascii-chat/log/json.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/network/update_checker.h>
#include <ascii-chat/tui/input.h>
#include <ascii-chat/tui/prompt.h>
#include <ascii-chat/tui/splash.h>
#include <ascii-chat/tui/update_banner.h>
#include <ascii-chat/util/path.h>
#include <ascii-chat/util/pcre2.h>
#include <ascii-chat/version.h>
#include <libplatform/atomic.h>
#include <libplatform/process.h>
#include <libplatform/question.h>
#include <libplatform/system.h>
#include <libplatform/systemd.h>
#include <libplatform/terminal.h>
#include <libplatform/thread.h>
#include <options/actions.h>
#include <options/colorscheme.h>
#include <options/common.h>
#include <options/options.h>
#include <options/rcu.h>

#ifndef NDEBUG
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/debug/atomic.h>
#include <ascii-chat/debug/backtrace.h>
#include <ascii-chat/debug/memory.h>
#include <ascii-chat/debug/named.h>
#include <ascii-chat/debug/sync.h>
#endif

#ifndef _WIN32
#include <signal.h>
#endif

/* ============================================================================
 * Constants and Configuration
 * ============================================================================
 */

#define APP_NAME "ascii-chat"
#define VERSION ASCII_CHAT_VERSION_FULL

static void app_question_error(const char *prompt) {
  log_error("Cannot answer prompt without an interactive terminal: %s",
            prompt ? prompt : "(null)");
}

static void app_question_usage(const char *kind, const char *result) {
  ascii_otel_ui_usage(kind ? kind : "confirmation",
                      result ? result : "declined", 0);
}

/* ============================================================================
 * Default Log File Path Determination
 * ============================================================================
 */

/**
 * @brief Get the mode-specific log filename
 *
 * @param mode The ascii-chat mode enum
 * @return The mode-specific log filename (e.g., "server.log", "client.log")
 */
static int platform_question_input_adapter(const char *prompt, char *buffer,
                                           size_t max_len, prompt_opts_t opts) {
  return ui_input_prompt(prompt, buffer, max_len, opts) == ASCIICHAT_OK ? 0
                                                                        : -1;
}

static const char *get_mode_log_filename(asciichat_mode_t mode) {
  switch (mode) {
  case MODE_SERVER:
    return "server.log";
  case MODE_CLIENT:
    return "client.log";
  case MODE_MIRROR:
    return "mirror.log";
  case MODE_MCP_SERVER:
    return "mcp-server.log";
  case MODE_API_SERVER:
    return "api-server.log";
  case MODE_DISCOVERY_SERVICE:
    return "acds.log";
  case MODE_DISCOVERY:
    return "discovery.log";
  case MODE_INVALID:
  default:
    return "ascii-chat.log";
  }
}

/**
 * @brief Generate the default log file path based on build type and mode
 *
 * Debug mode: Current working directory with mode-specific names
 *   - client.log, server.log, mirror.log, acds.log, discovery.log
 *
 * Non-debug mode: System temp directory with mode-specific names
 *   - /tmp/ascii-chat/ on Linux/macOS
 *   - %TEMP%\ascii-chat\ on Windows
 */
static void generate_default_log_path(asciichat_mode_t mode, char *buf,
                                      size_t buf_size) {
  if (!buf || buf_size == 0) {
    return;
  }

  // Get mode-specific log filename
  const char *log_filename = get_mode_log_filename(mode);

#ifndef NDEBUG
  // Debug mode: use current working directory
  SAFE_STRNCPY(buf, log_filename, buf_size - 1);
#else
  // Non-debug mode: use system temp directory
#ifdef _WIN32
  const char *temp_dir = SAFE_GETENV("TEMP");
  if (!temp_dir) {
    temp_dir = SAFE_GETENV("TMP");
  }
  if (!temp_dir) {
    temp_dir = SAFE_GETENV("USERPROFILE");
  }
  if (!temp_dir) {
    temp_dir = ".";
  }
  safe_snprintf(buf, buf_size, "%s\\ascii-chat\\%s", temp_dir, log_filename);
#else
  safe_snprintf(buf, buf_size, "/tmp/ascii-chat/%s", log_filename);
#endif
  // Create directory if it doesn't exist (non-debug mode only)
  char dir_path[PATH_MAX];
  SAFE_STRNCPY(dir_path, buf, sizeof(dir_path) - 1);
  char *last_slash = strrchr(dir_path, '/');
#ifdef _WIN32
  char *last_backslash = strrchr(dir_path, '\\');
  if (last_backslash && (!last_slash || last_backslash > last_slash)) {
    last_slash = last_backslash;
  }
#endif
  if (last_slash) {
    *last_slash = '\0';
    platform_mkdir_recursive(dir_path, 0700);
  }
#endif
}

/* ============================================================================
 * Global Application Exit State (Centralized Signal Handling)
 * ============================================================================
 */

/** Global flag indicating application should exit (used by all modes) */
atomic_t g_should_exit ATOMIC_INIT_AUTO(g_should_exit);

// Register with descriptive name for debug output
#ifndef NDEBUG
#define REGISTER_GLOBAL_ATOMICS()                                              \
  do {                                                                         \
    static bool _global_atomics_registered = false;                            \
    if (!_global_atomics_registered) {                                         \
      NAMED_REGISTER_ATOMIC(&g_should_exit, "application_exit_flag", NULL);    \
      _global_atomics_registered = true;                                       \
    }                                                                          \
  } while (0)
#else
#define REGISTER_GLOBAL_ATOMICS()                                              \
  do {                                                                         \
  } while (0)
#endif

/** Mode-specific interrupt callback (called from signal handlers) */
static void (*g_interrupt_callback)(void) = NULL;

/* ============================================================================
 * Global Exit API Implementation (from main.h)
 * ============================================================================
 */

bool should_exit(void) { return atomic_load_bool(&g_should_exit); }

void signal_exit(void) {
  // Note: This function may be called from a signal handler context where
  // other threads may hold mutex locks. We avoid log_console() here to prevent
  // deadlock (render loop holds terminal lock, signal handler can't acquire
  // it). The shutdown will be logged by normal thread context later. Ctrl-C can
  // arrive through both the console-control handler and the terminal input
  // path.  Only the first request may run the shutdown callback; running it
  // twice races teardown and can leave the process stuck.
  // NOLINTBEGIN(bugprone-signal-handler) - guarded by atomic_exchange_bool so
  // shutdown runs once and cancels blocking telemetry/network I/O immediately.
  if (atomic_exchange_bool(&g_should_exit, true))
    return;
  log_info("Shutdown signal received");
  // Interrupt telemetry network I/O immediately. Full drain/free remains in
  // the normal teardown path, but cancellation must not wait for atexit.
  ascii_otel_request_shutdown();
  void (*cb)(void) = g_interrupt_callback;
  if (cb) {
    cb();
  }
  // NOLINTEND(bugprone-signal-handler)
}

void set_interrupt_callback(void (*cb)(void)) { g_interrupt_callback = cb; }

/* ============================================================================
 * Signal Handlers
 * ============================================================================
 */

#ifndef _WIN32
/**
 * SIGTERM handler for graceful shutdown
 * Called when process receives SIGTERM (e.g., from timeout(1) or systemd)
 */
static void handle_sigterm(int sig) {
  // Write to stderr about which signal was received for debugging
  const char *sig_name = (sig == SIGTERM)  ? "SIGTERM"
                         : (sig == SIGINT) ? "SIGINT"
                         : (sig == SIGHUP) ? "SIGHUP"
                                           : "UNKNOWN";
  char log_out[MAIN_LOG_OUT_BUFFER_SIZE];
  safe_snprintf(log_out, sizeof(log_out), "Signal '%s' received", sig_name);

  // If Ctrl+C (SIGINT) and help screen is active, close it instead of exiting
  if (sig == SIGINT && keyboard_help_is_active_global()) {
    log_console(LOG_INFO, "Ctrl+C received - closing help screen");
    keyboard_help_toggle_global();
    return; // Help is now closed, don't exit
  }

  if (sig == SIGTERM || sig == SIGHUP || sig == SIGINT) {
    size_t used = strlen(log_out);
    safe_snprintf(log_out + used, sizeof(log_out) - used, " - shutting down");
  }
  if (sig == SIGHUP)
    platform_systemd_notify_reloading();
  // log_console() is async-signal-safe - uses atomic ops and
  // platform_write_all()
  log_console(LOG_INFO, log_out);

#ifndef NDEBUG
  // Trigger debug sync state printing on shutdown (async-signal-safe)
  // Defer these diagnostics to the normal teardown path. Console callbacks
  // must remain non-blocking while the application is trying to exit.
#endif

  // Call signal_exit() to set flag AND interrupt blocking socket operations
  signal_exit();
}
#endif

#ifdef _WIN32
static void windows_sigint_handler(int sig) {
  (void)sig;
  signal_exit();
}
#endif

/**
 * Console Ctrl+C handler (called from signal dispatcher on all platforms)
 * - If help screen is active: set atomic flag to close help (render loop
 * handles actual close)
 * - If help screen is inactive: initiate shutdown (double Ctrl+C forces
 * immediate exit)
 */
static bool console_ctrl_handler(console_ctrl_event_t event) {
  if (event != CONSOLE_CTRL_C && event != CONSOLE_CTRL_BREAK &&
      event != CONSOLE_CLOSE) {
    return false;
  }

  // The console callback must initiate shutdown before touching UI state.
  // UI locks/initialization can be unavailable at this point, while the
  // telemetry cancellation path is deliberately lock-free and immediate.
  signal_exit();

  // Check if keyboard help screen is active (defined in session/display.c)
  // Uses atomic load only - safe from signal context
  if (keyboard_help_is_active_global()) {
    // Help screen is active - close it instead of exiting
    log_console(LOG_INFO, "Ctrl+C received - closing help screen");
    keyboard_help_toggle_global();
    return true; // Handled - don't exit
  }

  log_console(LOG_INFO, "Ctrl+C received - shutting down");

#ifndef NDEBUG
  // Trigger debug sync state printing on shutdown (async-signal-safe)
  debug_sync_trigger_print();
  debug_errno_trigger_print();
  debug_stats_trigger_print();
#endif

  // Double Ctrl+C forces immediate exit
  static atomic_t ctrl_c_count = {0};
  static bool ctrl_c_count_registered = false;
  if (!ctrl_c_count_registered) {
    NAMED_REGISTER_ATOMIC(&ctrl_c_count, "ctrl_c_interrupt_count", NULL);
    ctrl_c_count_registered = true;
  }
  if (atomic_fetch_add_int(&ctrl_c_count, 1) > 0) {
    platform_force_exit(1);
  }

  return true;
}

/* ============================================================================
 * Debug Signal Handlers (all modes)
 * ============================================================================
 */

#ifndef NDEBUG
#ifndef _WIN32
/**
 * @brief Common SIGUSR1 handler - triggers synchronization debugging output in
 * all modes
 * @param sig The signal number (unused, required by signal handler signature)
 */
static void common_handle_sigusr1(int sig) {
  (void)sig;
  debug_sync_trigger_print();
  debug_errno_trigger_print();
  debug_stats_trigger_print();
}

/**
 * @brief Common SIGUSR2 handler - requests a deferred memory report in all
 * modes
 * @param sig The signal number (unused, required by signal handler signature)
 */
static void common_handle_sigusr2(int sig) {
  (void)sig;
  debug_stats_trigger_memory_report();
}
#endif
#endif

/**
 * Set up global signal handlers
 * Called once at startup before mode dispatch
 */
void setup_signal_handlers(void) {
  if (!platform_set_console_ctrl_handler(console_ctrl_handler)) {
    log_warn("Failed to register Windows console control handler: %d",
             platform_get_last_error());
  }

#ifdef _WIN32
  /* Keep a CRT fallback for consoles that deliver Ctrl-C as SIGINT rather
   * than invoking the process console handler (notably private test consoles).
   */
  signal(SIGINT, windows_sigint_handler);
#ifdef SIGBREAK
  signal(SIGBREAK, windows_sigint_handler);
#endif
  log_dev("Signal handlers registered");
#endif

#ifndef _WIN32
  platform_signal_handler_t handlers[] = {
      {SIGINT, handle_sigterm},
      {SIGTERM, handle_sigterm},
      {SIGPIPE, SIG_IGN},
  };
  platform_register_signal_handlers(handlers, 3);
  log_dev("Signal handlers registered");
#endif
}

/* ============================================================================
 * Mode Registration Table
 * ============================================================================
 */

typedef int (*mode_entry_point_t)(void);

typedef struct {
  const char *name;
  const char *description;
  mode_entry_point_t entry_point;
} mode_descriptor_t;

static const mode_descriptor_t g_mode_table[] = {
    {
        .name = "server",
        .description = "Run as multi-client video chat server",
        .entry_point = server_main,
    },
    {
        .name = "client",
        .description = "Run as video chat client (connect to server)",
        .entry_point = client_main,
    },
    {
        .name = "mirror",
        .description = "View local webcam as ASCII art (no server)",
        .entry_point = mirror_main,
    },
    {
        .name = "discovery-service",
        .description = "Secure P2P session signalling",
        .entry_point = acds_main,
    },
#if !ASCIICHAT_PLATFORM_IOS
    {.name = "mcp-server",
     .description = "MCP rendering tools",
     .entry_point = mcp_server_main},
    {.name = "api-server",
     .description = "HTTP image-to-ASCII API",
     .entry_point = api_server_main},
#endif
    {.name = NULL, .description = NULL, .entry_point = NULL},
};

/* ============================================================================
 * Help and Usage Functions
 * ============================================================================
 */

static void print_usage(asciichat_mode_t mode) {
  // Use the new usage() function from common.c which handles mode-specific help
  // properly
  usage(stdout, mode);
}

// Discovery mode is implicit (no keyword) so it has a separate descriptor
static const mode_descriptor_t g_discovery_mode = {
    .name = "discovery",
    .description = "P2P session with automatic host negotiation",
    .entry_point = discovery_main,
};

/**
 * @brief Mode lookup table for O(1) mode dispatch (direct indexing)
 *
 * Maps asciichat_mode_t enum values directly to mode descriptors for fast
 * lookup. This eliminates the O(n) loop+switch pattern in the previous
 * implementation.
 *
 * Must match the order of asciichat_mode_t enum in options.h:
 * - MODE_SERVER = 0
 * - MODE_CLIENT = 1
 * - MODE_MIRROR = 2
 * - MODE_DISCOVERY_SERVICE = 3
 * - MODE_DISCOVERY = 4
 * - MODE_INVALID = 5
 *
 * @note MODE_INVALID is reserved and has no descriptor
 */
static const mode_descriptor_t *g_mode_lookup[] = {
    [MODE_SERVER] = &g_mode_table[0],            // server_main
    [MODE_CLIENT] = &g_mode_table[1],            // client_main
    [MODE_MIRROR] = &g_mode_table[2],            // mirror_main
    [MODE_DISCOVERY_SERVICE] = &g_mode_table[3], // acds_main
    [MODE_DISCOVERY] = &g_discovery_mode, // discovery_main (implicit mode)
    [MODE_MCP_SERVER] = &g_mode_table[4],
    [MODE_API_SERVER] = &g_mode_table[5],
    [MODE_INVALID] = NULL, // Invalid: no descriptor
};

/**
 * @brief Find mode descriptor by asciichat_mode_t enum (O(1) direct lookup)
 *
 * Returns the mode descriptor for the given mode by direct indexing into
 * the lookup table. This is much faster than the previous loop+switch approach.
 *
 * @param mode The mode enum value
 * @return Pointer to mode descriptor, or NULL if mode is invalid
 */
static const mode_descriptor_t *find_mode(asciichat_mode_t mode) {
  // Bounds check: ensure mode is within valid range (0 to MODE_INVALID)
  if (mode < MODE_SERVER || mode > MODE_INVALID) {
    return NULL;
  }
  return g_mode_lookup[mode];
}

/* ============================================================================
 * Helper Functions for Post-Options Processing
 * ============================================================================
 */

static void on_exit_show_cursor(void) { ui_controller_restore_terminal(); }

/* ============================================================================
 * Main Entry Point
 * ============================================================================
 */

static bool apply_seed_argument(int *argc, char **argv) {
  if (options_extract_seed(argc, argv) == ASCIICHAT_OK)
    return true;
  asciichat_error_context_t error;
  fprintf(stderr, "%s\n",
          HAS_ERRNO(&error) ? error.context_message : "Invalid --seed option");
  return false;
}

static int run_application(int argc, char *argv[]) {
  // Configure the console before --help or any early option error can emit
  // Unicode text.
  terminal_enable_ansi();
  // Record the original argument vector.
  g_argc = argc;
  g_argv = argv;

  // Validate basic argument structure
  if (argc < 1 || argv == NULL || argv[0] == NULL) {
    return 1;
  }

  // Initialize the named registry for debugging (allows --debug-state to show
  // registered synchronization primitives)
#ifndef NDEBUG
  named_init();
  // Initialize atomic operations debug tracking
  debug_atomic_init();
  // Register global atomics with descriptive names for debug sync state
  // monitoring
  REGISTER_GLOBAL_ATOMICS();
  // Static atomics are now auto-registered via ATOMIC_INIT_AUTO macro at
  // definition time Register all packet types from the packet_type_t enum
  named_registry_register_packet_types();
#endif

  // Register the main thread IMMEDIATELY after named_init() to ensure it's
  // available for all subsequent allocations
#ifndef NDEBUG
#ifdef _WIN32
  NAMED_REGISTER_THREAD(GetCurrentThread(), "main", NULL);
#else
  NAMED_REGISTER_THREAD((platform_thread_t)thread_self(), "main", NULL);
#endif
  // Also save main thread ID for memory reporting (must be very early)
  debug_stats_set_main_thread_id();
#endif

  // Preserve arguments before environment consumers or option parsing retain
  // pointers.
  asciichat_errno_scope_t title_init_scope = errno_scope_begin();
  platform_application_config_t platform_config = {
      .name = "ascii-chat",
      .config_directory = "ascii-chat",
      .data_directory = "ascii-chat",
  };
#ifdef _WIN32
  // Windows known folders resolve independently of the test's APPDATA.
  const char *testing = platform_getenv("TESTING");
  const char *ci_env = platform_getenv("CI");
  if ((testing && strcmp(testing, "1") == 0) || (ci_env && ci_env[0] != '\0')) {
    // Prevent modal CRT/loader dialogs from hanging headless CI or test runs,
    // while keeping _CALL_REPORTFAULT active for WER LocalDumps.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX |
                 SEM_NOOPENFILEERRORBOX);
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(_CALL_REPORTFAULT,
                        _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#ifdef _DEBUG
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
  }
  if (testing && strcmp(testing, "1") == 0 &&
      platform_getenv("ASCII_CHAT_TEST_HOME"))
    platform_config.config_directory = "application";
#endif
  // Register the application identity before options_init() so libplatform's
  // automatic config search uses %APPDATA%\\ascii-chat, not its generic
  // default.
  (void)platform_set_application_config(&platform_config);
#ifdef _WIN32
  if (windows_service_is_active()) {
    // SCM starts services in the system directory. Keep relative paths and
    // debug logs in the service account's writable application directory.
    char *service_dir = platform_get_config_dir("ascii-chat");
    if (!service_dir)
      return SET_ERRNO(
          ERROR_CONFIG,
          "Cannot determine the Windows service configuration directory");
    asciichat_error_t directory_result =
        platform_mkdir_recursive(service_dir, 0700);
    if (directory_result == ASCIICHAT_OK && uv_chdir(service_dir) != 0)
      directory_result =
          SET_ERRNO(ERROR_CONFIG,
                    "Cannot enter the Windows service configuration directory");
    free(service_dir);
    if (directory_result != ASCIICHAT_OK)
      return directory_result;
  }
#endif

  asciichat_error_t title_init_result =
      platform_process_title_init(argc, &argv);
  if (title_init_result == ASCIICHAT_OK)
    ASSERT_NO_ERRNO_SINCE(title_init_scope);
  errno_scope_end(title_init_scope, ASCIICHAT_ERRNO_DISMISSED);
  g_argv = argv;
  (void)atexit(platform_process_title_destroy);

  // Keep libplatform's saved argument vector intact for process-title cleanup.
  char *filtered_argv[OPTIONS_ARGV_LIMIT + 1];
  if (argc > OPTIONS_ARGV_LIMIT)
    return SET_ERRNO(ERROR_USAGE, "Too many command-line arguments");
  memcpy(filtered_argv, argv, (size_t)argc * sizeof(*argv));
  if (!apply_seed_argument(&argc, filtered_argv))
    return ERROR_USAGE;
  argv = filtered_argv;

  // Determine the first positional argument without mistaking an option value
  // for a mode.
  registry_init_size();
  bool mcp_mode_early = false;
  for (int i = 1; i < argc; ++i) {
    if (argv[i][0] != '-') {
      mcp_mode_early = strcmp(argv[i], "mcp-server") == 0;
      break;
    }
    if (!strchr(argv[i], '=')) {
      const char *name = argv[i] + (argv[i][1] == '-' ? 2 : 1);
      const registry_entry_t *descriptor =
          argv[i][1] == '-'
              ? registry_find_entry_by_name(name)
              : (name[0] && !name[1] ? registry_find_entry_by_short(name[0])
                                     : NULL);
      if (descriptor && descriptor->type != OPTION_TYPE_BOOL &&
          descriptor->type != OPTION_TYPE_ACTION && i + 1 < argc) {
        bool next_is_mode = strcmp(argv[i + 1], "discovery") == 0;
        for (const mode_descriptor_t *mode = g_mode_table; mode->name; ++mode)
          if (strcmp(argv[i + 1], mode->name) == 0)
            next_is_mode = true;
        if (!descriptor->optional_arg ||
            (argv[i + 1][0] != '-' && !next_is_mode))
          ++i;
      }
    }
  }
  bool help_requested = false;
  for (int i = 1; i < argc && strcmp(argv[i], "--") != 0; ++i)
    if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h"))
      help_requested = true;
  mcp_mode_early =
      mcp_mode_early && !help_requested && !windows_service_is_active();
  // Reserve stdout even in HTTP mode: configuration can select the transport
  // later.
#if !ASCIICHAT_PLATFORM_IOS
  if (mcp_mode_early && mcp_stdio_reserve() != ASCIICHAT_OK)
    return ERROR_FILE_OPERATION;
#endif
  bool mcp_stdio = mcp_mode_early;

  // Show cursor early in case a previous session crashed with it hidden.
  if (!help_requested && !mcp_stdio && platform_isatty(STDOUT_FILENO))
    (void)ui_controller_write(STDOUT_FILENO, "\033[?25h", 6);

  options_init_terminal_defaults(argc, argv);

  // Scan for --grep before logging initialization.
  // This ensures ALL logs (including from shared_init) can be filtered
  // Supports multiple --grep patterns (ORed together)
  for (int i = 1; i < argc - 1; i++) {
    if (strcmp(argv[i], "--grep") == 0) {
      const char *pattern = argv[i + 1];
      asciichat_error_t filter_result = grep_init(pattern);
      if (filter_result != ASCIICHAT_OK) {
        log_error("Invalid --grep pattern or invalid flags: \"%s\" - use "
                  "/pattern/flags format (e.g., \"/query/ig\" or "
                  "\"/literal/F\")",
                  pattern);
        return 1;
      }
      i++; // Skip the pattern argument
    }
  }

  // Detect terminal capabilities early so colored help output works
  // Logging will be initialized by asciichat_shared_init() before
  // options_init()
  log_redetect_terminal_capabilities();
  terminal_capabilities_t caps;
  detect_terminal_capabilities_into(options_terminal_settings(), &caps);
  apply_color_mode_override_into(&caps, options_terminal_settings(), &caps);
  platform_color_set_truecolor_supported(caps.color_level ==
                                         TERM_COLOR_TRUECOLOR);

  // Warn if Release build was built from dirty working tree
#if ASCII_CHAT_GIT_IS_DIRTY
  if (strcmp(ASCII_CHAT_BUILD_TYPE, "Release") == 0) {
    // Dirty git warning will be logged after logging initialization
  }
#endif

  // Load color scheme early (from config files and CLI) before logging
  // initialization This allows logging to use the correct colors from the start
  options_colorscheme_init_early(argc, (const char *const *)argv);

  // Parse --color-scheme from argv early to set logging colors for help output
  const char *colorscheme_name = "pastel"; // default
  for (int i = 1; i < argc - 1; i++) {
    if (strcmp(argv[i], "--color-scheme") == 0) {
      colorscheme_name = argv[i + 1];
      break;
    }
  }

  // Load and apply colorscheme to logging BEFORE options_init() so help gets
  // colors
  color_scheme_t scheme;
  if (colorscheme_load_builtin(colorscheme_name, &scheme) == ASCIICHAT_OK) {
    log_set_color_scheme(&scheme);
  } else {
    // Fall back to default pastel if scheme not found
    if (colorscheme_load_builtin("pastel", &scheme) == ASCIICHAT_OK) {
      log_set_color_scheme(&scheme);
    }
  }

  // Initialize logging colors so they're ready for help output
  log_init_colors();

  // Keep libplatform diagnostics on the same active ascii-chat palette.
  platform_color_set_code(PLATFORM_COLOR_DEV, log_level_color(LOG_COLOR_DEV));
  platform_color_set_code(PLATFORM_COLOR_DEBUG,
                          log_level_color(LOG_COLOR_DEBUG));
  platform_color_set_code(PLATFORM_COLOR_INFO, log_level_color(LOG_COLOR_INFO));
  platform_color_set_code(PLATFORM_COLOR_WARN, log_level_color(LOG_COLOR_WARN));
  platform_color_set_code(PLATFORM_COLOR_ERROR,
                          log_level_color(LOG_COLOR_ERROR));
  platform_color_set_code(PLATFORM_COLOR_FATAL,
                          log_level_color(LOG_COLOR_FATAL));
  platform_color_set_code(PLATFORM_COLOR_GREY, log_level_color(LOG_COLOR_GREY));
  platform_color_set_code(PLATFORM_COLOR_RESET,
                          log_level_color(LOG_COLOR_RESET));

  // EARLY PARSE: Find the mode position (first positional argument)
  // Binary-level options must appear BEFORE the mode
  int mode_position = -1;
  for (int i = 1; i < argc; i++) {
    if (argv[i][0] != '-') {
      // Found a positional argument - this is the mode or session string
      mode_position = i;
      break;
    }

    // Skip option and its argument if needed
    // Check if this is an option that takes a required argument
    const char *arg = argv[i];
    const char *opt_name = arg;
    if (arg[0] == '-') {
      opt_name = arg + (arg[1] == '-' ? 2 : 1);
    }

    // Handle --option=value format
    if (strchr(opt_name, '=')) {
      continue; // Value is part of this arg, no need to skip next
    }

    const registry_entry_t *descriptor =
        arg[1] == '-' ? registry_find_entry_by_name(opt_name)
                      : (opt_name[0] && !opt_name[1]
                             ? registry_find_entry_by_short(opt_name[0])
                             : NULL);
    if (descriptor && descriptor->type != OPTION_TYPE_BOOL &&
        descriptor->type != OPTION_TYPE_ACTION && i + 1 < argc) {
      bool next_is_mode = strcmp(argv[i + 1], "discovery") == 0;
      for (const mode_descriptor_t *mode = g_mode_table; mode->name; ++mode)
        if (strcmp(argv[i + 1], mode->name) == 0)
          next_is_mode = true;
      if (!descriptor->optional_arg || (argv[i + 1][0] != '-' && !next_is_mode))
        ++i;
    }
  }

  // EARLY PARSE: Determine mode from argv to know if this is client-like mode
  // The first positional argument (after options) is the mode: client, server,
  // mirror, discovery, acds
  bool is_client_like_mode = false;
  if (mode_position > 0) {
    const char *first_arg = argv[mode_position];
    if (strcmp(first_arg, "client") == 0 || strcmp(first_arg, "mirror") == 0 ||
        strcmp(first_arg, "discovery") == 0) {
      is_client_like_mode = true;
    }
  }

  // EARLY PARSE: Extract log file from argv (--log-file or -L)
  // Must appear BEFORE the mode
  // Generate default log path based on build type and mode
  char default_log_path[PATH_MAX];
  asciichat_mode_t detected_mode = MODE_INVALID;
  if (mode_position > 0) {
    const char *mode_str = argv[mode_position];
    // Convert mode string to enum
    if (strcmp(mode_str, "server") == 0) {
      detected_mode = MODE_SERVER;
    } else if (strcmp(mode_str, "client") == 0) {
      detected_mode = MODE_CLIENT;
    } else if (strcmp(mode_str, "mirror") == 0) {
      detected_mode = MODE_MIRROR;
    } else if (strcmp(mode_str, "mcp-server") == 0) {
      detected_mode = MODE_MCP_SERVER;
    } else if (strcmp(mode_str, "api-server") == 0) {
      detected_mode = MODE_API_SERVER;
    } else if (strcmp(mode_str, "discovery-service") == 0) {
      detected_mode = MODE_DISCOVERY_SERVICE;
    } else if (strcmp(mode_str, "discovery") == 0) {
      detected_mode = MODE_DISCOVERY;
    }
  }
  generate_default_log_path(detected_mode, default_log_path,
                            sizeof(default_log_path));

  const char *log_file =
      platform_systemd_is_managed() ? "/dev/null" : default_log_path;
  int max_search = (mode_position > 0) ? mode_position : argc;
  for (int i = 1; i < max_search; i++) {
    if (strncmp(argv[i], "--log-file=", 11) == 0) {
      log_file = argv[i] + 11;
      break;
    }
    if (strncmp(argv[i], "-L=", 3) == 0) {
      log_file = argv[i] + 3;
      break;
    }
    if (i + 1 < max_search &&
        (strcmp(argv[i], "--log-file") == 0 || strcmp(argv[i], "-L") == 0)) {
      log_file = argv[i + 1];
      break;
    }
  }

  // EARLY PARSE: Check for --json (JSON logging format)
  // If JSON format is enabled, we'll use the JSON filename during early init
  // --json MUST appear BEFORE the mode
  bool early_json_format = false;
  if (mode_position > 0) {
    for (int i = 1; i < mode_position; i++) {
      if (strcmp(argv[i], "--json") == 0) {
        early_json_format = true;
        break;
      }
    }
  } else {
    // If no mode found, search entire argv
    for (int i = 1; i < argc; i++) {
      if (strcmp(argv[i], "--json") == 0) {
        early_json_format = true;
        break;
      }
    }
  }

  // EARLY PARSE: Extract log template from argv (--log-template)
  // Note: This is for format templates, different from --log-format which is
  // the output format Binary-level options must appear BEFORE the mode
  const char *early_log_template = NULL;
  bool early_log_template_console_only = false;
  for (int i = 1; i < max_search - 1; i++) {
    if (strcmp(argv[i], "--log-template") == 0) {
      early_log_template = argv[i + 1];
      break;
    }
  }
  for (int i = 1; i < max_search; i++) {
    if (strcmp(argv[i], "--log-format-console") == 0 ||
        strcmp(argv[i], "--log-format-console=true") == 0) {
      early_log_template_console_only = true;
    } else if (strcmp(argv[i], "--log-format-console=false") == 0) {
      early_log_template_console_only = false;
    }
  }

  // Documentation actions should not be preceded by startup diagnostics.
  bool early_quiet_output = false;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0 ||
        strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-V") == 0) {
      early_quiet_output = true;
      break;
    }
  }

  // Version output is self-contained and must not cross the shared platform
  // initialization/DLL boundary.  Keep this path deterministic for scripts
  // and package managers, and avoid initializing subsystems that the action
  // immediately terminates without using.
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
      printf("ascii-chat %s (%s, %s)\n", ASCII_CHAT_VERSION_FULL,
             ASCII_CHAT_BUILD_TYPE, ASCII_CHAT_BUILD_DATE);
      fflush(stdout);
      _Exit(0);
    }
  }

  // Initialize shared subsystems BEFORE options_init()
  // This ensures options parsing can use properly configured logging with
  // colors If JSON format is requested, don't write text logs to file All logs
  // will be JSON formatted later once options_init() runs
  const char *early_log_file = early_json_format ? NULL : log_file;
  asciichat_error_t init_result = asciichat_shared_init(
      early_log_file, is_client_like_mode, early_quiet_output);
  if (init_result != ASCIICHAT_OK) {
    // Shared initialization may fail before the logger is available.
    asciichat_error_context_t context;
    const char *message = HAS_ERRNO(&context)
                              ? context.context_message
                              : asciichat_error_string(init_result);
    fprintf(stderr, "ascii-chat: %s\n", message);
    return init_result;
  }

  // Install the console handler before option/media initialization. Startup
  // can create worker threads and begin telemetry before mode dispatch; a
  // Ctrl-C during that window must still enter the coordinated shutdown path.
  setup_signal_handlers();

  // Route logs to stderr if stdout is piped (MUST happen early, before
  // options_init logs) This keeps stdout clean for data output (e.g.,
  // --snapshot mode piped to file)
  if (terminal_should_force_stderr()) {
    log_set_force_stderr(true);
  }

  // Keep documentation output free of diagnostics while parsing the options.
  if (early_quiet_output) {
    log_set_terminal_output(false);
  }

  // Register cleanup of shared subsystems to run on normal exit
  // Library code doesn't call atexit() - the application is responsible
  // Handlers run in reverse registration order: restore the cursor, destroy
  // shared subsystems, then run the compatibility path cleanup.
  (void)atexit(path_cleanup_thread_locals);
  (void)atexit(asciichat_shared_destroy);
  (void)atexit(on_exit_show_cursor);

  // SECRET: Check for --backtrace (debug builds only) BEFORE options_init()
  // Prints a backtrace and exits immediately - useful for debugging hangs
#ifndef NDEBUG
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--backtrace") == 0) {
      log_info("=== Backtrace at startup ===");
      backtrace_print_simple(0);
      log_info("=== End Backtrace ===");
      asciichat_shared_destroy();
      return 0;
    }
  }
#endif

  // Binary actions such as --completions can prompt while parsing options.
  static const platform_question_callbacks_t question_callbacks = {
      .pop_response = env_pop_prompt_response,
      .input = platform_question_input_adapter,
      .notice_kind = ui_notice_prompt_kind,
      .kind_name = ui_prompt_kind_name,
      .error = app_question_error,
      .usage = app_question_usage,
  };
  platform_question_set_callbacks(&question_callbacks);

  // NOW parse all options - can use logging with colors!
  // The notice below owns the diagnostic for startup option errors.
  asciichat_errno_scope_t options_scope = errno_scope_begin();
  errno_suppress(true);
  asciichat_error_t options_result = options_init(argc, argv);
  errno_suppress(false);
  asciichat_error_context_t options_error;
  const bool has_options_error =
      options_result != ASCIICHAT_OK &&
      errno_peek_since(options_scope, &options_error);
  errno_scope_end(options_scope, ASCIICHAT_ERRNO_HANDLED);
  if (options_result != ASCIICHAT_OK) {
    if (help_requested)
      log_set_terminal_output(true);
    if (has_options_error) {
      const char *title = options_result == ERROR_CONFIG
                              ? "INVALID CONFIGURATION"
                              : "INVALID OPTIONS";
      NOTICE(DANGER, title, "%s", options_error.context_message);
    } else {
      NOTICE(DANGER, "OPTIONS INITIALIZATION FAILED",
             "Failed to initialize options %s",
             asciichat_error_format(NULL, options_result));
    }

    // Clean up options state before exiting
    options_state_destroy();

    return options_result;
  }

  // Get parsed options
  const options_t *opts = options_get();
  if (!opts) {
    log_error("Options not initialized");
    return 1;
  }

  // Apply the parsed level after the early logger has initialized.
  log_set_level(opts->log_level);
  // Determine output format early to decide on filename and logging strategy
  bool use_json_logging = GET_OPTION(json);

  // Determine the log filename
  // Check if user explicitly passed --log-file (not just the mode-specific
  // default from options_init)
  bool user_specified_log_file = false;
  for (int i = 1; i < argc - 1; i++) {
    if (strcmp(argv[i], "--log-file") == 0 || strcmp(argv[i], "-L") == 0) {
      user_specified_log_file = true;
      break;
    }
  }

  const char *final_log_file = opts->log_file;
  char json_filename_buf[MAIN_JSON_FILENAME_BUFFER_SIZE];

  if (use_json_logging) {
    // When JSON logging is enabled, determine JSON output filename
    if (user_specified_log_file) {
      // User explicitly specified a log file - use it exactly for JSON output
      SAFE_STRNCPY(json_filename_buf, final_log_file,
                   sizeof(json_filename_buf) - 1);
    } else {
      // Using default: replace .log with .json in the mode-specific default
      // e.g., server.log -> server.json, mirror.log -> mirror.json, etc.
      size_t len = strlen(final_log_file);
      if (len > 4 && strcmp(&final_log_file[len - 4], ".log") == 0) {
        // File ends with .log - replace with .json
        SAFE_STRNCPY(json_filename_buf, final_log_file,
                     sizeof(json_filename_buf) - 1);
        // Replace .log with .json
        asciichat_error_t strcpy_result =
            SAFE_STRCPY(&json_filename_buf[len - 4],
                        sizeof(json_filename_buf) - (len - 4), ".json");
        if (strcpy_result != ASCIICHAT_OK) {
          log_error("Failed to write .json extension: %s",
                    asciichat_error_format(NULL, strcpy_result));
        }
      } else {
        // File doesn't end with .log - just append .json
        snprintf(json_filename_buf, sizeof(json_filename_buf), "%.*s.json",
                 (int)(sizeof(json_filename_buf) - sizeof(".json")),
                 final_log_file);
      }
    }
    final_log_file = json_filename_buf;
    // For JSON mode: Initialize logging without file (text will be disabled)
    // We'll set up JSON output separately below
    // Note: log_init() was already called in asciichat_shared_init()
  } else {
    // Text logging mode: use the file from options (which is mode-specific
    // default or user-specified) Note: log_init() was already called in
    // asciichat_shared_init()
  }

  // Apply custom log template if specified (use early parsed value if
  // available, otherwise use options)
  const char *final_format =
      early_log_template ? early_log_template : GET_OPTION(log_template);
  bool final_format_console_only = early_log_template
                                       ? early_log_template_console_only
                                       : GET_OPTION(log_format_console_only);
  if (final_format && final_format[0] != '\0') {
    asciichat_error_t fmt_result =
        log_set_format(final_format, final_format_console_only);
    if (fmt_result != ASCIICHAT_OK) {
      log_error("Failed to apply custom log format");
    }
  }

  // Configure JSON output if requested
  if (use_json_logging) {
    // Close the text sink before truncating the destination for JSON records.
    // The two descriptors must not write different formats at independent
    // offsets.
    if (log_set_json_file(final_log_file) != ASCIICHAT_OK) {
      // Failed to open JSON file - report error and exit
      SET_ERRNO(ERROR_CONFIG, "Failed to open JSON output file: %s",
                final_log_file);
      return ERROR_CONFIG;
    }
  }

  // Initialize colors now that logging is fully initialized
  // This must happen after log_init() since log_init_colors() checks if
  // g_log.initialized
  log_init_colors();
  log_debug("SIMD luminance backend: %s", simd_backend()->name);

  // Apply quiet mode - disables terminal output
  // Status screen mode only disables terminal output if terminal is interactive
  // In non-interactive mode (piped output), logs go to stdout/stderr normally
  if (GET_OPTION(quiet) ||
      (opts->detected_mode == MODE_SERVER && GET_OPTION(status_screen) &&
       terminal_is_interactive())) {
    log_set_terminal_output(false);
  }

  // Initialize palette based on command line options
  const char *custom_chars =
      opts && opts->palette_custom_set ? opts->palette_custom : NULL;
  if (apply_palette_config(GET_OPTION(palette_type), custom_chars) != 0) {
    FATAL(ERROR_CONFIG, "Failed to apply palette configuration");
  }

  // Set quiet mode for memory debugging
#if defined(DEBUG_MEMORY) && !defined(USE_MIMALLOC_DEBUG) && !defined(NDEBUG)
  debug_memory_set_quiet_mode(GET_OPTION(quiet));
#endif

  // Truncate log if it's already too large
  log_truncate_if_large();
  fflush(stderr);

  // Handle --help and --version (these are detected and flagged by
  // options_init) Terminal capabilities already initialized before
  // options_init() at startup
  if (opts->help) {
    log_set_terminal_output(true);
    print_usage(opts->detected_mode);
    fflush(NULL);
    asciichat_coverage_flush();
    _Exit(0);
  }

  if (opts->version) {
    log_set_terminal_output(true);
    action_show_version();
    // action_show_version() calls _Exit(), so we don't reach here
  }

#ifndef NDEBUG
  // Handle --debug-state (debug builds only)
  // Sleep for specified time AFTER mode initialization so locks are created
  if (opts->debug_sync_state_time > 0.0) {
    log_info("Will print sync state after %f seconds",
             opts->debug_sync_state_time);
  }
#endif

  // For server mode with status screen: disable terminal output only if
  // interactive In non-interactive mode (piped output), logs go to
  // stdout/stderr normally The status screen (when shown) will capture and
  // display logs in its buffer instead
  if (opts->detected_mode == MODE_SERVER && opts->status_screen &&
      terminal_is_interactive()) {
    log_set_terminal_output(false);
  }

  log_dev("Logging initialized to %s", final_log_file);

  // Offline migration uses the parsed options and logging without starting any
  // of the normal service runtime, including telemetry and update checking.
  if (opts->detected_mode == MODE_DISCOVERY_SERVICE &&
      opts->discovery_database_migrate)
    return acds_main();

  // Note: We do NOT auto-disable colors when stdout appears to be piped,
  // because:
  // 1. Tools like ripgrep can display ANSI colors when piped
  // 2. Sandboxed/containerized environments may report false positives for
  // isatty()
  // 3. Users can explicitly disable colors with --color=false if needed
  // Color behavior is now fully controlled by --color and --color-mode options.

#ifndef NDEBUG
  // Initialize lock debugging system after logging is fully set up
  log_debug("Initializing lock debug system...");
  int debug_sync_result = debug_stats_init();
  if (debug_sync_result != 0) {
    LOG_ERRNO_IF_SET("Debug sync system initialization failed");
    FATAL(ERROR_PLATFORM_INIT, "Debug sync system initialization failed");
  }
  log_debug("Debug sync system initialized successfully");

#ifndef _WIN32
  // Unblock SIGUSR1 and SIGUSR2 at process level to ensure delivery
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);
  sigaddset(&set, SIGUSR2);
  sigprocmask(SIG_UNBLOCK, &set, NULL);

  // Register SIGUSR1 to trigger synchronization debugging output in all modes
  signal_handler_t old_usr1 = platform_signal(SIGUSR1, common_handle_sigusr1);
  if (old_usr1 == SIG_ERR) {
    log_warn("Failed to register SIGUSR1 handler");
  } else {
    log_debug("SIGUSR1 handler registered successfully");
  }

  // Register SIGUSR2 to trigger memory report in all modes
  signal_handler_t old_usr2 = platform_signal(SIGUSR2, common_handle_sigusr2);
  if (old_usr2 == SIG_ERR) {
    log_warn("Failed to register SIGUSR2 handler");
  } else {
    log_debug("SIGUSR2 handler registered successfully");
  }
#endif
#endif

  if (opts->fps > 0) {
    if (opts->fps < 1 || opts->fps > 144) {
      log_warn("FPS value %d out of range (1-144), using default", opts->fps);
    } else {
      log_debug("FPS set from command line: %d", opts->fps);
    }
  }

  // Automatic update check in background thread (once per week maximum)
  if (!windows_service_is_active() && opts->detected_mode != MODE_MCP_SERVER &&
      !GET_OPTION(no_check_update)) {
    update_banner_start_check();
  }

  // Register application callbacks so lib code can check exit flags
  // This connects the render loop's should_exit check to signal_exit()
  static const app_callbacks_t app_callbacks = {
      .should_exit = should_exit,
      .signal_exit = signal_exit,
      .platform_get_monotonic_time_us = platform_get_monotonic_time_us,
      .platform_sleep_ms = platform_sleep_ms,
      .captions_submit = native_captions_submit,
      .captions_finish = native_captions_finish,
      .captions_reset = native_captions_reset,
      .captions_media_text = native_captions_media_text,
      .captions_toggle = native_captions_toggle,
      .captions_snapshot = native_captions_snapshot,
  };
  app_callbacks_register(&app_callbacks);

  // Register shutdown callback so splash thread and other code can check for
  // exit
  shutdown_register_callback((shutdown_check_fn)should_exit);

  // Diagnostic monitoring is Debug-only; error storage is available in every
  // build.
#ifndef NDEBUG
  uint64_t sync_state_delay_ns = 0;
  uint64_t debug_backtrace_delay_ns = 0;
  if (opts->debug_sync_state_time > 0.0)
    sync_state_delay_ns =
        (uint64_t)(opts->debug_sync_state_time * 1000000000.0);
  if (opts->debug_backtrace_time > 0.0)
    debug_backtrace_delay_ns =
        (uint64_t)(opts->debug_backtrace_time * 1000000000.0);
  if (debug_sync_start_thread(sync_state_delay_ns, debug_backtrace_delay_ns) !=
      0) {
    FATAL(ERROR_THREAD, "Cannot start synchronization worker");
  }
  if (debug_errno_start_thread() != ASCIICHAT_OK) {
    FATAL(ERROR_THREAD, "Cannot start errno worker");
  }
  if (debug_stats_start_thread() != ASCIICHAT_OK) {
    FATAL(ERROR_THREAD, "Cannot start diagnostics worker");
  }
#endif

  // Find and dispatch to mode entry point
  const mode_descriptor_t *mode = find_mode(opts->detected_mode);
  if (!mode) {
    log_error("Mode not found for detected_mode=%d", opts->detected_mode);
    return 1;
  }

  // Call the mode-specific entry point
  // Mode entry points use options_get() to access parsed options
  if (title_init_result == ASCIICHAT_OK) {
    asciichat_errno_scope_t title_scope = errno_scope_begin();
    asciichat_error_t title_result = platform_process_title_set_args(
        "ascii-chat: ", mode->name, argc, argv, opts->mode_arg_index);
    if (title_result != ASCIICHAT_OK) {
      log_debug("Could not set process title for %s mode", mode->name);
    } else {
      ASSERT_NO_ERRNO_SINCE(title_scope);
    }
    errno_scope_end(title_scope, ASCIICHAT_ERRNO_DISMISSED);
  } else {
    log_debug("Process title initialization was unavailable %s",
              asciichat_error_format(NULL, title_init_result));
  }
  asciichat_errno_scope_t terminal_title_scope = errno_scope_begin();
  if (opts->detected_mode != MODE_MCP_SERVER ||
      !strcmp(GET_OPTION(mcp_transport), "http"))
    (void)ui_controller_title_start(mode->name, platform_isatty(STDOUT_FILENO)
                                                    ? STDOUT_FILENO
                                                    : STDERR_FILENO);
  errno_scope_end(terminal_title_scope, ASCIICHAT_ERRNO_DISMISSED);
  asciichat_error_t stats_result =
      stats_runtime_start(mode->name, (unsigned)GET_OPTION(stats_interval));
  if (stats_result != ASCIICHAT_OK)
    return stats_result;
  asciichat_error_t otel_result = ascii_otel_init(mode->name, argc, argv);
  if (otel_result != ASCIICHAT_OK) {
    asciichat_error_context_t context;
    const char *detail = HAS_ERRNO(&context) ? context.context_message : NULL;
    log_error("Telemetry configuration failed %s",
              asciichat_error_format(detail, otel_result));
    return otel_result;
  }
  const bool burn_captions = opts->captions_enabled && opts->render_file[0];
  const bool record_captions = burn_captions || opts->captions_file_enabled;
  char caption_recording[OPTIONS_BUFF_SIZE];
  SAFE_STRNCPY(caption_recording, opts->render_file, sizeof(caption_recording));
  if (opts->detected_mode == MODE_CLIENT ||
      opts->detected_mode == MODE_DISCOVERY ||
      opts->detected_mode == MODE_MIRROR) {
    // Mirror chooses authored subtitles before requesting a speech model.
    const bool prepare_captions = opts->detected_mode != MODE_MIRROR;
    if (!native_captions_init(opts->caption_model, opts->caption_language,
                              opts->captions_enabled && !burn_captions,
                              prepare_captions))
      return SET_ERRNO(ERROR_INIT, "Could not prepare live captions");
  }
  if (record_captions) {
    asciichat_error_t error = caption_export_start(
        caption_recording,
        opts->captions_file_enabled ? opts->captions_file : NULL, burn_captions,
        opts->caption_model, opts->caption_language);
    if (error != ASCIICHAT_OK) {
      native_captions_destroy();
      LOG_ERRNO_IF_SET("Cannot prepare subtitle recording");
      return error;
    }
  }
  int exit_code = mode->entry_point();
  native_captions_destroy();
  if (record_captions) {
    asciichat_error_t error = caption_export_close(
        caption_recording, burn_captions && exit_code == ASCIICHAT_OK);
    if (error != ASCIICHAT_OK) {
      LOG_ERRNO_IF_SET("Cannot finish recording captions");
      if (exit_code == ASCIICHAT_OK)
        exit_code = error;
    }
  }
  asciichat_error_t requested_exit = errno_exit_code();
  if (requested_exit != ASCIICHAT_OK)
    exit_code = requested_exit;
  if (!shutdown_is_requested())
    stats_runtime_stop();
  if (!shutdown_is_requested())
    ascii_otel_exit(exit_code);
  log_debug("Shutdown: entering telemetry shutdown");
  ascii_otel_shutdown();
  log_debug("Shutdown: telemetry shutdown complete");

  // Named registry cleanup is handled by asciichat_shared_destroy()
  // (called via atexit handler), which runs AFTER the memory report

  return exit_code;
}

#if ASCIICHAT_PLATFORM_IOS
int asciichat_main(int argc, char *argv[]) {
#else
int main(int argc, char *argv[]) {
#endif
  if (process_utf8_arguments(&argc, &argv) != ASCIICHAT_OK) {
    fprintf(stderr, "Failed to convert command-line arguments to UTF-8\n");
    return 1;
  }
  if (!options_database_password_scrub(argc, argv)) {
    fprintf(stderr, "Provide one database password of 1 to 1024 UTF-8 bytes\n");
    return ERROR_USAGE;
  }
  atexit(options_database_password_forget);
  ascii_random_seed(NULL);
#ifdef _WIN32
  if (!apply_seed_argument(&argc, argv))
    return ERROR_USAGE;
  for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "--windows-service") != 0)
      continue;

    bool supported_mode = false;
    for (int j = 1; j < argc; ++j) {
      supported_mode = strcmp(argv[j], "server") == 0 ||
                       strcmp(argv[j], "discovery-service") == 0 ||
                       strcmp(argv[j], "api-server") == 0 ||
                       strcmp(argv[j], "mcp-server") == 0;
      if (supported_mode)
        break;
    }

    if (!supported_mode)
      break;

    // This is a service-launch directive, not an application option. Remove
    // it before passing the otherwise-normal command line to the mode parser.
    memmove(&argv[i], &argv[i + 1], (size_t)(argc - i - 1) * sizeof(argv[0]));
    --argc;
    return windows_service_dispatch(argc, argv, run_application, signal_exit);
  }
#endif
  return run_application(argc, argv);
}

/** @} */
