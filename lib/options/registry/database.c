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

#include "database.h"
#include <ascii-chat/options/help.inc>
#include <options/registry/common.h>

#include <ascii-chat/util/password.h>
#include <libplatform/system.h>
#include <sodium.h>

#define PASSWORD_OPTION "database-password"
#define MIGRATE_OPTION "database-migrate"
#define PASSWORD_FLAG "--" PASSWORD_OPTION

bool options_database_cli_only(const char *name) {
  return name && (strcmp(name, PASSWORD_OPTION) == 0 ||
                  strcmp(name, MIGRATE_OPTION) == 0);
}

static char cli_password[PASSWORD_POLICY_MAX_BYTES + 1];
static size_t cli_password_size;
static char env_password[PASSWORD_POLICY_MAX_BYTES + 1];
static size_t env_password_size;
static bool env_password_present;

void options_database_password_forget(void) {
  sodium_memzero(cli_password, sizeof(cli_password));
  cli_password_size = 0;
  sodium_memzero(env_password, sizeof(env_password));
  env_password_size = 0;
  env_password_present = false;
}

bool options_database_password_scrub(int argc, char **argv) {
  bool valid = true, found = false;
  const char *environment = platform_getenv("ASCII_CHAT_DATABASE_PASSWORD");
  if (environment) {
    env_password_present = true;
    env_password_size = strlen(environment);
    if (env_password_size == 0 || env_password_size > PASSWORD_POLICY_MAX_BYTES)
      valid = false;
    else
      memcpy(env_password, environment, env_password_size);
    if (platform_unsetenv("ASCII_CHAT_DATABASE_PASSWORD") != 0)
      valid = false;
  }
  for (int i = 1; i < argc; ++i) {
    char *arg = argv[i];

    const size_t flag_length = sizeof(PASSWORD_FLAG) - 1;
    if (strncmp(arg, PASSWORD_FLAG, flag_length) != 0 ||
        (arg[flag_length] != '=' && arg[flag_length] != '\0'))
      continue;

    char *value = arg[flag_length] == '=' ? arg + flag_length + 1 : NULL;
    if (!value && i + 1 < argc && strcmp(argv[i + 1], "--") != 0) {
      const char *next = argv[i + 1];
      if (strncmp(next, PASSWORD_FLAG, flag_length) != 0 ||
          (next[flag_length] != '=' && next[flag_length] != '\0'))
        value = argv[++i];
    }
    if (!value) {
      valid = false;
      continue;
    }

    const size_t size = strlen(value);
    if (!found && size > 0 && size <= PASSWORD_POLICY_MAX_BYTES) {
      memcpy(cli_password, value, size + 1);
      cli_password_size = size;
    } else {
      valid = false;
    }
    /* Keep argv contiguous for libplatform's process title support. */
    memset(value, '*', size);
    found = true;
  }
  if (!valid)
    options_database_password_forget();
  return valid;
}

size_t options_database_password_take(char *out) {
  const size_t size = cli_password_size;
  memcpy(out, cli_password, size);
  options_database_password_forget();
  return size;
}

bool options_database_environment_password_present(void) {
  return env_password_present;
}

size_t options_database_environment_password_take(char *out) {
  const size_t size = env_password_size;
  memcpy(out, env_password, size);
  options_database_password_forget();
  return size;
}

static bool parse_password_marker(const char *arg, void *dest,
                                  char **error_msg) {
  (void)error_msg;
  if (!arg || *arg == '\0' || arg[strspn(arg, "*")] != '\0')
    return false;
  *(bool *)dest = true;
  return true;
}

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

    {.long_name = PASSWORD_OPTION,
     .type = OPTION_TYPE_CALLBACK,
     .offset = offsetof(options_t, discovery_database_password_cli),
     .arg_placeholder = "PASSWORD",
     .help_text = OPTION_HELP_DATABASE_PASSWORD,
     .group = "DATABASE",
     .parse_fn = parse_password_marker,
     .mode_bitmask = OPTION_MODE_DISCOVERY_SVC},
    {.long_name = "database-password-file",
     .type = OPTION_TYPE_STRING,
     .offset = offsetof(options_t, discovery_database_password_file),
     .default_value = OPT_FLAG_DATABASE_PASSWORD_FILE_DEFAULT,
     .default_value_size =
         sizeof(((options_t *)0)->discovery_database_password_file),
     .arg_placeholder = "FILE",
     .env_var_name = "ASCII_CHAT_DATABASE_PASSWORD_FILE",
     .help_text = OPTION_HELP_DATABASE_PASSWORD_FILE,
     .group = "DATABASE",
     .mode_bitmask = OPTION_MODE_DISCOVERY_SVC,
     .metadata = {.input_type = OPTION_INPUT_FILEPATH}},
    {.long_name = MIGRATE_OPTION,
     .type = OPTION_TYPE_BOOL,
     .offset = offsetof(options_t, discovery_database_migrate),
     .default_value = OPT_FLAG_DATABASE_MIGRATE_DEFAULT,
     .help_text = OPTION_HELP_DATABASE_MIGRATE,
     .group = "DATABASE",
     .mode_bitmask = OPTION_MODE_DISCOVERY_SVC},
    REGISTRY_TERMINATOR()};

/** @} */
