/**
 * @file
 * @ingroup options
 * @brief Debug options registry (backtrace, sync-state)
 *
 * Debug-only options for development and troubleshooting.
 */

/**
 * @weakgroup options
 * @{
 */

#include <ascii-chat/options/default.h>
#include <ascii-chat/options/help.inc>
const char OPTION_HELP_DEBUG_FACE_FOLLOW_DEBUG[] = "Enable face-following debug overlay (debug builds only).";
const char OPTION_HELP_DEBUG_SYNC_STATE[] = "Print synchronization state at optional time offset (debug builds only).";
const char OPTION_HELP_DEBUG_ERRNO_STACKS[] = "Print errno stack traces at optional time offset (debug builds only).";
const char OPTION_HELP_DEBUG_BACKTRACE[] = "Print backtrace with optional time offset (debug builds only).";
const char OPTION_HELP_DEBUG_MEMORY_REPORT[] = "Print memory report at optional interval (debug builds only).";
#include <options/registry/common.h>

#ifndef NDEBUG
#endif

// clang-format off
const registry_entry_t g_debug_entries[] = {
#ifndef NDEBUG
    {"face-follow-debug", '\0', OPTION_TYPE_BOOL, offsetof(options_t, face_follow_debug),
     OPT_FLAG_DEBUG_FACE_FOLLOW_DEBUG_DEFAULT, sizeof(bool), OPTION_HELP_DEBUG_FACE_FOLLOW_DEBUG,
     "DEBUG", NULL, false, "ASCII_CHAT_FACE_FOLLOW_DEBUG", NULL, NULL, false, false,
     OPTION_MODE_CLIENT | OPTION_MODE_MIRROR | OPTION_MODE_DISCOVERY, {0}, NULL},

    {"sync-state",
     '\0',
     OPTION_TYPE_DOUBLE,
     offsetof(options_t, debug_sync_state_time),
     OPT_FLAG_DEBUG_SYNC_STATE_DEFAULT,
     sizeof(double),
     OPTION_HELP_DEBUG_SYNC_STATE,
     "DEBUG",
     "TIME",
     false,  // required
     NULL,   // env_var_name
     NULL,   // validate_fn
     NULL,   // parse_fn
     false,  // owns_memory
     true,   // optional_arg
     OPTION_MODE_ALL,
     {0},    // metadata
     NULL},  // action_fn
    {"errno-stacks",
     '\0',
     OPTION_TYPE_DOUBLE,
     offsetof(options_t, debug_errno_stacks_time),
     OPT_FLAG_DEBUG_ERRNO_STACKS_DEFAULT,
     sizeof(double),
     OPTION_HELP_DEBUG_ERRNO_STACKS,
     "DEBUG",
     "TIME",
     false,  // required
     NULL,   // env_var_name
     NULL,   // validate_fn
     NULL,   // parse_fn
     false,  // owns_memory
     true,   // optional_arg
     OPTION_MODE_ALL,
     {0},    // metadata
     NULL},  // action_fn
    {"backtrace",
     '\0',
     OPTION_TYPE_DOUBLE,
     offsetof(options_t, debug_backtrace_time),
     OPT_FLAG_DEBUG_BACKTRACE_DEFAULT,
     sizeof(double),
     OPTION_HELP_DEBUG_BACKTRACE,
     "DEBUG",
     "TIME",
     false,  // required
     NULL,   // env_var_name
     NULL,   // validate_fn
     NULL,   // parse_fn
     false,  // owns_memory
     true,   // optional_arg
     OPTION_MODE_ALL,
     {0},    // metadata
     NULL},  // action_fn
    {"memory-report",
     '\0',
     OPTION_TYPE_DOUBLE,
     offsetof(options_t, debug_memory_report_interval),
     OPT_FLAG_DEBUG_MEMORY_REPORT_DEFAULT,
     sizeof(double),
     OPTION_HELP_DEBUG_MEMORY_REPORT,
     "DEBUG",
     "TIME",
     false,  // required
     NULL,   // env_var_name
     NULL,   // validate_fn
     NULL,   // parse_fn
     false,  // owns_memory
     true,   // optional_arg
     OPTION_MODE_ALL,
     {0},    // metadata
     NULL},  // action_fn

#endif
    REGISTRY_TERMINATOR()};
// clang-format on

/** @} */
