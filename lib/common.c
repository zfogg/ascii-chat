#include <ascii-chat/debug/errno.h>
#include <ascii-chat/debug/stats.h>
#include <ascii-chat/stats/runtime.h>

/**
 * @file
 * @ingroup common
 * @brief 🔧 Core utilities: memory management, safe macros, and cross-platform
 * helpers
 *
 */

/**
 * @weakgroup common
 * @{
 */

// Platform abstraction includes memory sizing functions
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/common/sync.h>
#include <ascii-chat/crypto/known_hosts.h>
#include <ascii-chat/debug/atomic.h> // For debug_atomic_shutdown()
#include <ascii-chat/debug/memory.h> // For debug memory reporting
#include <ascii-chat/debug/mutex.h>  // For mutex_stack_cleanup
#include <ascii-chat/debug/named.h>  // For named_destroy()
#include <ascii-chat/debug/sync.h>   // Synchronization diagnostics lifecycle
#include <ascii-chat/discovery/strings.h> // For RCU-based options access
#include <ascii-chat/log/log.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/tui/error_popup.h>
#include <ascii-chat/tui/input.h>
#include <ascii-chat/tui/notice.h>
#include <ascii-chat/tui/terminal_screen.h> // For terminal_screen_cleanup
#include <ascii-chat/util/env.h>
#include <ascii-chat/util/time.h>          // For timer_system_destroy()
#include <ascii-chat/video/ascii/common.h> // For simd_caches_destroy_all()
#include <ascii-chat/video/ascii/palette.h>
#include <libplatform/atomic.h>
#include <libplatform/filesystem.h>
#include <libplatform/keyboard.h> // For keyboard_destroy()
#include <libplatform/memory.h>
#include <libplatform/mutex.h>
#include <libplatform/process.h>
#include <libplatform/question.h>
#include <libplatform/socket.h>
#include <libplatform/symbols.h> // For symbols cache init
#include <libplatform/system.h>
#include <libplatform/terminal.h> // For terminal_screen_cleanup
#include <limits.h>
#include <options/colorscheme.h> // For colorscheme_destroy()
#include <options/options.h>
#include <options/rcu.h> // For RCU-based options access
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <pthread.h> // For PTHREAD_MUTEX_INITIALIZER on POSIX
#endif

/* ============================================================================
 * Global Variables for Early Argv Inspection
 * ============================================================================
 */

// ASCIICHAT_API exports these compatibility symbols on Windows.
ASCIICHAT_API int g_argc = 0;
ASCIICHAT_API char **g_argv = NULL;

/* ============================================================================
 * Shutdown Check System Implementation
 * ============================================================================
 */

// Use atomic for thread-safe access to shutdown callback
#include <libplatform/atomic.h>
static atomic_ptr_t g_shutdown_callback = {0};
static atomic_t g_shutdown_requested = {0};

void shutdown_register_callback(shutdown_check_fn callback) {
  atomic_ptr_store(&g_shutdown_callback, (void *)callback);
}

void shutdown_request(void) { atomic_store_u64(&g_shutdown_requested, 1); }

bool shutdown_is_requested(void) {
  if (atomic_load_u64(&g_shutdown_requested)) {
    return true;
  }
  shutdown_check_fn callback =
      (shutdown_check_fn)atomic_ptr_load(&g_shutdown_callback);
  if (callback == NULL) {
    return false; // No callback registered, assume not shutting down
  }
  return callback();
}

/* ============================================================================
 * Shared Initialization Implementation
 * ============================================================================
 */

static atomic_t automatic_memory_report_quiet = {0};

void memory_report_set_quiet(bool quiet) {
  atomic_store_bool(&automatic_memory_report_quiet, quiet);
}

bool has_action_flag(void) {
  return atomic_load_bool(&automatic_memory_report_quiet);
}

// Guard to prevent multiple initialization of shared subsystems
// (can happen if asciichat_shared_init() is called multiple times during
// startup) But allow subsystem reinitialization for tests and other use cases
static int common_question_input_adapter(const char *prompt, char *buffer,
                                         size_t max_len, prompt_opts_t opts) {
  return ui_input_prompt(prompt, buffer, max_len, opts) == ASCIICHAT_OK ? 0
                                                                        : -1;
}

static bool g_shared_initialized = false;

#ifndef _WIN32
/**
 * @brief Fork handler for child process
 *
 * Reset the initialization flag so the child process will reinitialize
 * all subsystems that were already initialized in the parent.
 */
static void asciichat_common_atfork_child(void) {
  // Reset the shared initialization flag so asciichat_shared_init() will
  // reinitialize subsystems
  g_shared_initialized = false;
}

/**
 * @brief Register fork handlers for common module
 */
__attribute__((constructor)) static void register_common_fork_handlers(void) {
  pthread_atfork(NULL, NULL, asciichat_common_atfork_child);
}
#endif

static asciichat_error_t shared_init(const char *log_file, bool is_client,
                                     bool quiet_startup, bool own_keyboard) {
#ifdef __EMSCRIPTEN__
  (void)own_keyboard;
#endif
  // Initialize shared subsystems BEFORE options_init()
  // This allows options_init() to use properly configured logging with colors
  //
  // NOTE: This function is called BEFORE options_init(), so we can't use
  // GET_OPTION() Palette config and quiet mode will be applied after
  // options_init() is called

  // Only register initialization tracking once
  if (!g_shared_initialized) {
#ifndef __EMSCRIPTEN__
    static const char *const ascii_chat_libraries[] = {"libasciichat", NULL};
    symbol_cache_set_project_modules("ascii-chat", ascii_chat_libraries);
#endif
    // 1. TIMER SYSTEM - Initialize first so timing is available for everything
    // else
    if (!timer_system_init()) {
      FATAL(ERROR_PLATFORM_INIT, "Failed to initialize timer system");
    }

    // KEYBOARD SYSTEM must be initialized BEFORE logging since keyboard_init()
    // calls log_info() But we need to initialize logging AFTER
    // timer_system_init() and BEFORE keyboard_init() So we move keyboard_init()
    // to AFTER log_init()

#ifndef NDEBUG
    if (named_init() != ASCIICHAT_OK) {
      return SET_ERRNO(ERROR_PLATFORM_INIT, "Failed to initialize named.");
    }
    debug_memory_ensure_init();
    static const platform_mutex_stack_callbacks_t mutex_stack_callbacks = {
        .push_pending = mutex_stack_push_pending,
        .push_locked = mutex_stack_push_locked,
        .mark_locked = mutex_stack_mark_locked,
        .pop = mutex_stack_pop,
    };
    platform_mutex_stack_set_callbacks(&mutex_stack_callbacks);
    if (symbol_cache_init_default() != 0) {
      return SET_ERRNO(ERROR_PLATFORM_INIT,
                       "Failed to initialize symbol cache.");
    }
#endif

    // 2. LOGGING - Initialize system state first, then user-level logging
    // Initialize logging system internal state (terminal caps, colors)
    log_system_init();

    // Initialize with provided log file
    // Force stderr for client-like modes when stdout is piped to keep stdout
    // clean
    bool force_stderr = is_client && terminal_is_piped_output();

    if (quiet_startup) {
      log_set_terminal_output(false);
    }

    // Use LOG_DEBUG by default; will be reconfigured after options_init()
    log_init(log_file, LOG_DEBUG, force_stderr, false /* don't use_mmap */);

#ifndef __EMSCRIPTEN__
    // 2. KEYBOARD SYSTEM - Initialize keyboard input AFTER logging (may fail if
    // stdin/tty not available) Failure is not fatal -
    // keyboard_read_nonblocking() safely handles uninitialized state
    if (own_keyboard && terminal_is_stdin_tty()) {
      keyboard_init();
    }
#endif

    // 3. PLATFORM - Initialize platform-specific functionality (Winsock, etc)
    static const platform_application_config_t app_config = {
        .name = "ascii-chat",
        .config_directory = "ascii-chat",
        .data_directory = "ascii-chat",
    };
    platform_set_application_config(&app_config);
    static const platform_question_callbacks_t question_callbacks = {
        .pop_response = env_pop_prompt_response,
        .input = common_question_input_adapter,
        .notice_kind = ui_notice_prompt_kind,
    };
    platform_question_set_callbacks(&question_callbacks);

    if (platform_init() != ASCIICHAT_OK) {
      FATAL(ERROR_PLATFORM_INIT, "Failed to initialize platform");
    }
#ifndef __EMSCRIPTEN__
    if (socket_init() != 0) {
      FATAL(ERROR_PLATFORM_INIT, "Failed to initialize sockets");
    }
#endif

    // 4. buffer domain - Initialize global shared buffer domain
    buffer_system_init();

    // Mark that we've initialized (prevents re-registration of subsystems)
    g_shared_initialized = true;
  }

  // NOTE: This library function does NOT register atexit() handlers.
  // Library code should not own the process lifecycle. The application
  // is responsible for calling atexit(asciichat_shared_destroy) if it
  // wants automatic cleanup on normal exit.

  return ASCIICHAT_OK;
}

asciichat_error_t asciichat_shared_init(const char *log_file, bool is_client,
                                        bool quiet_startup) {
  return shared_init(log_file, is_client, quiet_startup, true);
}

asciichat_error_t asciichat_shared_init_embedded(void) {
  return shared_init(NULL, true, true, false);
}

/**
 * @brief Clean up all shared library subsystems
 *
 * Performs comprehensive cleanup of all subsystems initialized by
 * asciichat_shared_init(). All cleanup functions are idempotent
 * (safe to call multiple times), so this can be called explicitly
 * and also via atexit() without issues.
 *
 * Cleanup order is carefully chosen to be the reverse of initialization,
 * ensuring dependencies are respected (e.g., timer cleanup before
 * memory reporting, memory reporting before errno cleanup).
 *
 * @note This function is safe to call even if init failed or wasn't called.
 * @note All subsystem cleanup functions must remain idempotent.
 */
void asciichat_free(void *buffer) { SAFE_FREE(buffer); }

void asciichat_shared_destroy(void) {
  // Guard against double cleanup (can be called explicitly + via atexit)
  static bool shutdown_done = false;
  if (shutdown_done) {
    return;
  }
  shutdown_done = true;

  // Ctrl-C has already stopped the application pipeline. Join readers before
  // restoring the terminal; the UI itself bounds its wait for a blocked writer.
  if (shutdown_is_requested()) {
    debug_sync_cleanup_thread();
    debug_errno_cleanup_thread();
    debug_stats_cleanup_thread();
    stats_runtime_stop();
    ui_controller_shutdown();
    ui_controller_restore_terminal_output();
    ui_error_popup_flush();
    return;
  }

  // Stop diagnostic readers before destroying symbols or synchronization state.
  debug_sync_cleanup_thread();
  debug_errno_cleanup_thread();
  debug_stats_cleanup_thread();

  stats_runtime_stop();
  ui_controller_shutdown();
  ui_input_shutdown();
  if (!ui_controller_output_blocked())
    keyboard_destroy();
  symbol_cache_destroy();
  // A signal-driven exit has already stopped all application workers. Do not
  // enter the late atexit cleanup graph, whose debug-registry locks can be
  // held by the console runtime; the OS reclaims process-owned resources.
  if (shutdown_is_requested()) {
    ui_error_popup_flush();
    return;
  }

  // Cleanup in reverse order of initialization (LIFO)
  // This ensures dependencies are properly handled

  // 0. Stop background threads first (before any cleanup that might use them)
  // Terminal resize detection thread (Windows only, checks if active)
  terminal_stop_resize_detection();

#ifndef NDEBUG

  // Detach mutex stack callbacks before freeing thread stacks during shutdown
  platform_mutex_stack_set_callbacks(NULL);

  // Clean up all remaining mutex stacks before memory report
  mutex_stack_cleanup();

  // Clean up current thread's allocations
  debug_sync_final_cleanup();

  // Atomic debug cleanup
  debug_atomic_shutdown();
#endif
  debug_sync_destroy();
  debug_errno_destroy();
  debug_stats_destroy();

  // 1. Terminal screen - cleanup frame buffer
  terminal_screen_cleanup();

  // 2. SIMD caches - cleanup CPU-specific caches
  simd_caches_destroy_all();

  // 3. Discovery service strings cache - cleanup session string cache
  acds_strings_destroy();

  // 4. Logging - in correct order (end first, then begin)
  log_shutdown_end();
  log_shutdown_begin();

  // 5. Known hosts - cleanup authentication state
  known_hosts_destroy();

  // 6. Options state - cleanup RCU-based options
  options_state_destroy();

  // 7. buffer domain - cleanup global buffer domain
  buffer_system_cleanup();

  // 8. Platform cleanup - restores terminal, cleans up platform resources
  // (includes symbol cache cleanup on Windows)
  platform_destroy();

  // 9. Keyboard - restore terminal settings (redundant with platform_destroy
  // but safe)
  keyboard_destroy();

  // Workers have stopped; restore argv/environment before releasing title
  // storage.
  platform_process_title_destroy();

  // 10. Timer system - cleanup timers (may still log!)
  timer_system_destroy();

  // 11. Error context cleanup
  errno_destroy();

  // 12. Logging cleanup - free log format buffers and system state
  log_destroy();
  log_system_destroy();

  // 13. Mutex stack cleanup - must be before memory report so stacks are freed
#ifndef NDEBUG
  platform_mutex_stack_set_callbacks(NULL);
  mutex_stack_cleanup();
  // Final cleanup: free the main thread's debug allocations
  debug_sync_final_cleanup();
#endif

  // 14. Memory stats (debug builds only) - runs with colors still available
  //     Note: debug_memory_report() is also called manually during shutdown in
  //     server_main() The function is safe to call multiple times with
  //     polling-based locking
#if defined(USE_MIMALLOC_DEBUG) && !defined(NDEBUG)
  if (!atomic_load_bool(&automatic_memory_report_quiet) ||
      SAFE_GETENV("ASCII_CHAT_MEMORY_DEBUG"))
    mi_stats_print(NULL);
#endif

#if defined(DEBUG_MEMORY) && !defined(NDEBUG)
  debug_memory_report(GET_OPTION(color));
#endif

  // 15. Color cleanup - free compiled ANSI strings (AFTER memory report)
  log_cleanup_colors();
  colorscheme_destroy();

  // 16. Clean up binary path cache explicitly
  // Note: This is also called by platform_destroy() via atexit(), but it's
  // idempotent
  platform_cleanup_binary_path_cache();

  // 17. Clean up RCU-based options state
  options_state_destroy();

  // 18. Clean up errno context (allocated strings, backtrace symbols)
  errno_shutdown();

#ifndef NDEBUG
  // 19. Named registry - cleanup all registered thread names and debug entries
  named_destroy();
#endif

  // 21. timer resolution restore
  platform_restore_timer_resolution(); // Restore timer resolution (no-op on
                                       // POSIX)

  // 22. Clean up SIMD caches
  simd_caches_destroy_all();

  // 23. Clean up symbol cache
  // This must be called BEFORE log_destroy() as symbol_cache_destroy() uses
  // log_debug() Safe to call even if atexit() runs - it's idempotent (checks
  // g_symbol_cache_initialized) Also called via platform_destroy() atexit
  // handler, but explicit call ensures proper ordering
  symbol_cache_destroy();

  // 24. Clean up global buffer domain (explicitly, as atexit may not run on
  // Ctrl-C) Note: This is also registered with atexit(), but calling it
  // explicitly is safe (idempotent) Safe to call even if atexit() runs - it
  // checks the default domain and sets it to NULL
  buffer_system_cleanup();

#ifndef NDEBUG
  // 25. Symbol cache cleanup
  symbol_cache_destroy();
#endif
  // No more shutdown diagnostics may scroll pending terminal errors away.
  ui_error_popup_flush();
}

/** @} */
