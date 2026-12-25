#pragma once

#include <ascii-chat/api.h>
#include <stdbool.h>
#include <stddef.h>

/* Scrub writable, UTF-8 argv before any diagnostics or option parsing. */
ASCIICHAT_API bool options_database_password_scrub(int argc, char **argv);
/* Transfer the CLI password once into a buffer of PASSWORD_POLICY_MAX_BYTES. */
ASCIICHAT_API size_t options_database_password_take(char *out);
ASCIICHAT_API bool options_database_environment_password_present(void);
ASCIICHAT_API size_t options_database_environment_password_take(char *out);
ASCIICHAT_API void options_database_password_forget(void);
/* Literal secrets and offline actions do not belong in configuration files. */
bool options_database_cli_only(const char *name);
