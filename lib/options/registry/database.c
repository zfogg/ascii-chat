/**
 * @file
 * @ingroup options
 * @brief Discovery service database options
 *
 * Options for discovery service database configuration.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

/**
 * @weakgroup options
 * @{
 */

#include <ascii-chat/options/help.inc>
#include <options/registry/common.h>

// ============================================================================
// DATABASE CATEGORY - Discovery service database options
// ============================================================================
// DATABASE GROUP - ACDS Server Specific Options
const registry_entry_t g_database_entries[] = {
    {"database",
     '\0',
     OPTION_TYPE_STRING,
     offsetof(options_t, discovery_database_path),
     OPT_FLAG_DATABASE_DATABASE_DEFAULT,
     0,
     OPTION_HELP_DATABASE_DATABASE,
     "DATABASE",
     NULL,
     false,
     "ASCII_CHAT_DATABASE",
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_DISCOVERY_SVC,
     {.input_type = OPTION_INPUT_FILEPATH},
     NULL},

    REGISTRY_TERMINATOR()};

/** @} */
