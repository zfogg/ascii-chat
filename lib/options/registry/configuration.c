/**
 * @file
 * @ingroup options
 * @brief Configuration file options
 *
 * Options for loading configuration files and creating
 * default configuration templates.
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
#include <options/registry/metadata.h>

// ============================================================================
// CONFIGURATION CATEGORY - Configuration file options
// ============================================================================
// CONFIGURATION GROUP (binary-level)
const registry_entry_t g_configuration_entries[] = {
    {"config",
     '\0',
     OPTION_TYPE_STRING,
     offsetof(options_t, config_file),
     OPT_FLAG_CONFIGURATION_CONFIG_DEFAULT,
     OPTIONS_BUFF_SIZE,
     OPTION_HELP_CONFIGURATION_CONFIG,
     "CONFIGURATION",
     "FILE",
     false,
     NULL,
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_BINARY,
     {.input_type = OPTION_INPUT_FILEPATH},
     NULL},
    {"config-create",
     '\0',
     OPTION_TYPE_STRING,
     0,
     OPT_FLAG_CONFIGURATION_CONFIG_CREATE_DEFAULT,
     0,
     OPTION_HELP_CONFIGURATION_CONFIG_CREATE,
     "CONFIGURATION",
     "[yaml|yml|toml|json] [FILE]",
     false,
     NULL,
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_BINARY,
     {.input_type = OPTION_INPUT_FILEPATH},
     NULL},
    {"completions",
     '\0',
     OPTION_TYPE_STRING,
     0,
     OPT_FLAG_CONFIGURATION_COMPLETIONS_DEFAULT,
     0,
     OPTION_HELP_CONFIGURATION_COMPLETIONS,
     "CONFIGURATION",
     "SHELL [FILE]",
     false,
     NULL,
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_BINARY,
     {.enum_values = g_completion_shell_values,
      .input_type = OPTION_INPUT_ENUM},
     NULL},
    {"man-page-create",
     '\0',
     OPTION_TYPE_STRING,
     0,
     OPT_FLAG_CONFIGURATION_MAN_PAGE_CREATE_DEFAULT,
     0,
     OPTION_HELP_CONFIGURATION_MAN_PAGE_CREATE,
     "CONFIGURATION",
     "[FILE]",
     false,
     NULL,
     NULL,
     NULL,
     false,
     false,
     OPTION_MODE_BINARY,
     {.input_type = OPTION_INPUT_FILEPATH},
     NULL},

    REGISTRY_TERMINATOR()};

/** @} */
