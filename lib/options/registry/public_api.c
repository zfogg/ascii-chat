/**
 * @file
 * @ingroup options
 * @brief Public API functions for the options registry
 *
 * This file contains all the public-facing functions that external code
 * uses to interact with the options registry. These functions are declared
 * in registry.h.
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
#include <ascii-chat/options/registry/common.h>
#include <errno.h>
#include <libflags/builder.h>
#include <libflags/config/keys.h>
#include <libflags/flags.h>
#include <limits.h>
#include <options/actions.h>
#include <options/registry/core.h>
#include <options/registry/registry.h>
#include <stdlib.h>
#include <string.h>

static bool registry_flags_validate_impl(const registry_entry_t *entry,
                                         const flags_value_t *value,
                                         bool allow_zero_dimensions) {
  if (entry && value && entry->type == OPTION_TYPE_INT) {
    if (value->integer < INT_MIN || value->integer > INT_MAX)
      return false;
    if (entry->metadata.numeric_range.min != 0 ||
        entry->metadata.numeric_range.max != 0) {
      if (allow_zero_dimensions && value->integer == 0 &&
          (entry->offset == offsetof(options_t, width) ||
           entry->offset == offsetof(options_t, height))) {
        return true;
      }
      return value->integer >= entry->metadata.numeric_range.min &&
             value->integer <= entry->metadata.numeric_range.max;
    }
    return true;
  }
  if (entry && value &&
      (entry->type == OPTION_TYPE_SIZE || entry->type == OPTION_TYPE_UINT64)) {
    uint64_t limit =
        entry->type == OPTION_TYPE_UINT64 ? UINT32_MAX : SIZE_MAX - 1;
    bool allow_zero = entry->offset == offsetof(options_t, http_upload_limit);
    return (allow_zero || value->unsigned_integer > 0) &&
           value->unsigned_integer <= limit;
  }
  if (!entry || strcmp(entry->long_name, "snapshot-delay") != 0 || !value)
    return true;
  return value->number >= 0.0;
}

static bool registry_flags_validate(const flags_context_t *context,
                                    const char *name,
                                    const flags_value_t *value, char *error,
                                    size_t error_size, void *user_data) {
  (void)context;
  (void)name;
  (void)error;
  (void)error_size;
  return registry_flags_validate_impl(user_data, value, false);
}

static bool registry_flags_validate_config(const flags_context_t *context,
                                           const char *name,
                                           const flags_value_t *value,
                                           char *error, size_t error_size,
                                           void *user_data) {
  (void)context;
  (void)name;
  (void)error;
  (void)error_size;
  return registry_flags_validate_impl(user_data, value, true);
}

static void registry_flags_change(flags_context_t *context, const char *name,
                                  const flags_value_t *old_value,
                                  const flags_value_t *new_value,
                                  void *user_data) {
  (void)name;
  (void)old_value;
  const registry_entry_t *entry = user_data;
  if (!context || !entry || !new_value)
    return;
  if (entry->type == OPTION_TYPE_ACTION) {
    option_action_fn action = options_action_callback(entry->long_name, false);
    if (action)
      action();
    return;
  }
  if (!entry->parse_fn)
    return;
  void *storage = flags_context_storage(context);
  if (!storage)
    return;
  char *error = NULL;
  entry->parse_fn(new_value->string, (char *)storage + entry->offset, &error);
  free(error);
  if (strcmp(entry->long_name, "palette-chars") == 0) {
    options_t *options = storage;
    options->palette_custom_set = true;
    options->palette_type = PALETTE_CUSTOM;
  }
}

static bool registry_flags_parse(flags_context_t *context, const char *text,
                                 flags_value_t *value, void *user_data) {
  const registry_entry_t *entry = user_data;
  if (!context || !entry || !value || !entry->parse_fn ||
      (!text && !entry->optional_arg))
    return false;
  void *storage = flags_context_storage(context);
  if (!storage)
    return false;
  char *error = NULL;
  bool parsed = entry->parse_fn(text, (char *)storage + entry->offset, &error);
  free(error);
  if (!parsed)
    return false;
  if (strcmp(entry->long_name, "palette-chars") == 0) {
    options_t *options = storage;
    options->palette_custom_set = true;
    options->palette_type = PALETTE_CUSTOM;
  }
  value->string = text;
  return true;
}

// libflags presents 64-bit integers, while registry accessors use C int.
static const void *registry_help_default(const registry_entry_t *entry) {
#include <ascii-chat/options/flag-help.inc>
  return entry->default_value;
}

// Parser type and behavior are independent. Callback and action entries
// both use a custom value but have different dispatch paths.
static bool registry_flag_type(option_type_t type,
                               flags_option_spec_t *option) {
  switch (type) {
  case OPTION_TYPE_BOOL:
    option->type = FLAGS_TYPE_BOOL;
    break;
  case OPTION_TYPE_INT:
    option->type = FLAGS_TYPE_INT64;
    break;
  case OPTION_TYPE_DOUBLE:
    option->type = FLAGS_TYPE_DOUBLE;
    break;
  case OPTION_TYPE_STRING:
    option->type = FLAGS_TYPE_STRING;
    break;
  case OPTION_TYPE_SIZE:
    option->type = FLAGS_TYPE_SIZE;
    break;
  case OPTION_TYPE_UINT64:
    option->type = FLAGS_TYPE_UINT64;
    break;
  case OPTION_TYPE_CALLBACK:
    option->type = FLAGS_TYPE_CUSTOM;
    option->behavior = FLAGS_BEHAVIOR_CALLBACK;
    break;
  case OPTION_TYPE_ACTION:
    option->type = FLAGS_TYPE_CUSTOM;
    option->behavior = FLAGS_BEHAVIOR_ACTION;
    break;
  default:
    return false;
  }
  return true;
}

static size_t registry_flag_storage_size(const registry_entry_t *entry) {
  // Custom parsers and actions handle storage through their callbacks.
  // An owned string stores a pointer where a fixed string stores bytes.
  if (entry->type == OPTION_TYPE_CALLBACK || entry->type == OPTION_TYPE_ACTION)
    return 0;
  if (entry->type == OPTION_TYPE_STRING && entry->owns_memory)
    return sizeof(char *);
  if (entry->default_value_size)
    return entry->default_value_size;

  // Older entries can omit a size. The registry stores ints even when
  // libflags represents their values as 64-bit integers.
  switch (entry->type) {
  case OPTION_TYPE_STRING:
    return OPTIONS_BUFF_SIZE;
  case OPTION_TYPE_DOUBLE:
    return sizeof(double);
  case OPTION_TYPE_BOOL:
    return sizeof(bool);
  default:
    return sizeof(int);
  }
}

static bool registry_flag_is_secret(const char *name) {
  static const char *const secrets[] = {
      "key",           "password",        "tls-key",     "tls-key-password",
      "turn-username", "turn-credential", "turn-secret", "database-password",
  };
  for (size_t i = 0; i < sizeof(secrets) / sizeof(secrets[0]); ++i)
    if (strcmp(name, secrets[i]) == 0)
      return true;
  return false;
}

static asciichat_error_t registry_add_flag(flags_schema_builder_t *builder,
                                           const registry_entry_t *entry,
                                           bool for_help, bool for_config,
                                           bool is_seed) {
  // The help schema can supply display defaults. The parsing schema uses
  // the value in the registry when initializing option storage.
  flags_option_spec_t option = {
      .name = entry->long_name,
      .short_name = entry->short_name,
      .description = entry->help_text,
      .group = entry->group && strcmp(entry->group, "NETWORK") == 0
                   ? "NETWORKING"
                   : entry->group,
      .required = entry->required,
      .secret = registry_flag_is_secret(entry->long_name),
      .metavar = entry->arg_placeholder,
      .environment_name = entry->env_var_name,
      .behavior = FLAGS_BEHAVIOR_VALUE,
      .default_operation =
          (entry->type == OPTION_TYPE_BOOL &&
           !(entry->default_value && *(const bool *)entry->default_value))
              ? FLAGS_VALUE_TOGGLE
              : FLAGS_VALUE_ASSIGN,
      .argument_requirement =
          entry->type == OPTION_TYPE_BOOL || entry->type == OPTION_TYPE_ACTION
              ? FLAGS_ARGUMENT_NONE
          : entry->optional_arg ? FLAGS_ARGUMENT_OPTIONAL
                                : FLAGS_ARGUMENT_REQUIRED,
      .storage_offset = entry->offset,
      .storage_size = registry_flag_storage_size(entry),
      .enum_values = entry->metadata.enum_values,
      .enum_value_count = 0,
      .dynamic_string = entry->owns_memory,
      .parse =
          entry->type == OPTION_TYPE_CALLBACK ? registry_flags_parse : NULL,
      .validate =
          (entry->type == OPTION_TYPE_INT ||
           entry->type == OPTION_TYPE_DOUBLE ||
           entry->type == OPTION_TYPE_SIZE || entry->type == OPTION_TYPE_UINT64)
              ? (for_config ? registry_flags_validate_config
                            : registry_flags_validate)
              : NULL,
      .validation_regex = entry->metadata.validation_pattern,
      .on_change =
          entry->type == OPTION_TYPE_ACTION ||
                  (entry->type == OPTION_TYPE_STRING && entry->parse_fn)
              ? registry_flags_change
              : NULL,
      .user_data = (void *)entry};
  if (!registry_flag_type(entry->type, &option))
    return ASCIICHAT_OK;
  option.default_value =
      for_help ? registry_help_default(entry) : entry->default_value;

  // The registry uses a NULL terminator, while libflags takes a count.
  if (entry->metadata.enum_values) {
    while (entry->metadata.enum_values[option.enum_value_count])
      ++option.enum_value_count;
  }
  // The [otel] table supplies the prefix that command-line flags spell
  // explicitly. Seed is supplied by the command line or environment.
  char config_key[256];
  static const char *const port_environment_aliases[] = {"PORT"};
  static const char *const tls_ca_aliases[] = {"tls-ca-file"};
  static const char *const tls_ca_environment_aliases[] = {
      "ASCII_CHAT_TLS_CA_FILE"};
  const char *config_field = entry->long_name;
  if (entry->env_var_name &&
      strcmp(entry->env_var_name, "ASCII_CHAT_PORT") == 0) {
    option.environment_aliases = port_environment_aliases;
    option.environment_alias_count = 1;
  }
  if (strcmp(entry->long_name, "tls-ca-cert") == 0) {
    option.aliases = tls_ca_aliases;
    option.alias_count = 1;
    option.environment_aliases = tls_ca_environment_aliases;
    option.environment_alias_count = 1;
    // Preserve the established network.tls_ca_file configuration key.
    config_field = tls_ca_aliases[0];
  }
  if (entry->group && strcmp(entry->group, "OTEL") == 0 &&
      strncmp(config_field, "otel-", 5) == 0)
    config_field += 5;
  if (!is_seed && !options_database_cli_only(entry->long_name) &&
      entry->group &&
      flags_config_make_toml_key(entry->group, config_field, config_key,
                                 sizeof(config_key)))
    option.config_key = config_key;
  if (!flags_schema_builder_add_option(builder, &option))
    return SET_ERRNO(ERROR_MEMORY, "Failed to add %s to libflags schema",
                     entry->long_name);
  return ASCIICHAT_OK;
}

static asciichat_error_t registry_add_flags(flags_schema_builder_t *builder,
                                            option_mode_bitmask_t mode_mask,
                                            bool for_help, bool for_config) {
  // Callers may append several groups to the same builder.
  // This pass adds the options backed by the native registry.
  if (!builder)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Flags builder is NULL");

  // The table is statically allocated and its size is initialized here.
  // Schema callbacks borrow entries from that table, so their metadata
  // remains available after this function returns.
  registry_init_size();
  for (size_t i = 0; i < g_registry_size; ++i) {
    const registry_entry_t *entry = &g_options_registry[i];

    // An unset name denotes a slot without a flag.
    // A zero mode mask makes an entry available to every mode.
    // Otherwise its mask must overlap the requested mode, except for
    // binary-level flags that libflags must recognize after selecting
    // a subcommand as well as during the initial parse.
    // Apply that rule to both schemas. Help can substitute a display
    // default without changing whether the option belongs to this mode.
    if (!entry->long_name || (entry->mode_bitmask != OPTION_MODE_NONE &&
                              !(entry->mode_bitmask & mode_mask) &&
                              !(entry->mode_bitmask & OPTION_MODE_BINARY)))
      continue;

    // Seed is the exception to inheriting binary-level flags. The CLI
    // consumes it before selecting a mode, and subcommand help must
    // follow the same rule as the subcommand parser. Match the canonical
    // long name so aliases and short spellings inherit the same rule.
    const bool is_seed = strcmp(entry->long_name, "seed") == 0;
    if (is_seed && !(mode_mask & OPTION_MODE_BINARY))
      continue;

    // Dispatcher-owned commands also have string metadata. A zero
    // offset and size identify commands that have no options_t storage,
    // which the dispatcher handles outside libflags' value schemas.
    // This also keeps them out of generated configuration keys.
    // Checking the size as well as the offset protects real options at
    // the start of options_t from being mistaken for dispatcher entries.
    if (entry->type == OPTION_TYPE_STRING && entry->default_value_size == 0 &&
        entry->offset == 0)
      continue;

    // Register in the same order as the native catalog so parse and help
    // schemas stay aligned. The caller owns the builder and can discard
    // it if any registration fails. A partially filled builder cannot
    // describe the complete set of options available for this mode.
    // An unrecognized registry type is skipped by the adapter, just as
    // an entry outside the requested mode is skipped here.
    // The adapter submits one complete spec at a time, including any TOML
    // key. The builder can then report a failure at the flag that caused it.
    // The parse and help entry points both propagate that same result.
    asciichat_error_t result =
        registry_add_flag(builder, entry, for_help, for_config, is_seed);
    if (result != ASCIICHAT_OK)
      return result;
  }
  return ASCIICHAT_OK;
}

asciichat_error_t
registry_add_all_to_flags_builder(flags_schema_builder_t *builder,
                                  option_mode_bitmask_t mode_mask) {
  return registry_add_flags(builder, mode_mask, false, false);
}

asciichat_error_t
registry_add_all_to_flags_config_builder(flags_schema_builder_t *builder,
                                         option_mode_bitmask_t mode_mask) {
  return registry_add_flags(builder, mode_mask, false, true);
}

asciichat_error_t
registry_add_all_to_flags_help_builder(flags_schema_builder_t *builder,
                                       option_mode_bitmask_t mode_mask) {
  return registry_add_flags(builder, mode_mask, true, false);
}

asciichat_error_t
options_registry_add_all_to_builder(options_builder_t *builder) {
  if (!builder)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Builder is NULL");
  registry_init_size();
  for (size_t i = 0; i < g_registry_size; ++i) {
    if (g_options_registry[i].long_name) {
      option_descriptor_t descriptor =
          registry_entry_to_descriptor(&g_options_registry[i]);
      options_builder_add_descriptor(builder, &descriptor);
    }
  }
  return ASCIICHAT_OK;
}

const option_descriptor_t *options_registry_get_for_mode(asciichat_mode_t mode,
                                                         size_t *num_options) {
  if (!num_options)
    return NULL;
  registry_init_size();
  const option_mode_bitmask_t mask =
      mode == MODE_SERVER              ? OPTION_MODE_SERVER
      : mode == MODE_CLIENT            ? OPTION_MODE_CLIENT
      : mode == MODE_MIRROR            ? OPTION_MODE_MIRROR
      : mode == MODE_DISCOVERY_SERVICE ? OPTION_MODE_DISCOVERY_SVC
      : mode == MODE_DISCOVERY         ? OPTION_MODE_DISCOVERY
      : mode == MODE_MCP_SERVER        ? OPTION_MODE_MCP_SERVER
                                       : OPTION_MODE_NONE;
  size_t count = 0;
  for (size_t i = 0; i < g_registry_size; ++i)
    count += (g_options_registry[i].mode_bitmask & mask) != 0;
  option_descriptor_t *result =
      count ? SAFE_MALLOC(count * sizeof(*result), option_descriptor_t *)
            : NULL;
  if (!result) {
    *num_options = 0;
    return NULL;
  }
  size_t out = 0;
  for (size_t i = 0; i < g_registry_size; ++i)
    if (g_options_registry[i].mode_bitmask & mask)
      result[out++] = registry_entry_to_descriptor(&g_options_registry[i]);
  *num_options = out;
  return result;
}

const option_descriptor_t *
options_registry_get_for_display(asciichat_mode_t mode, bool for_binary_help,
                                 size_t *num_options) {
  if (!num_options)
    return NULL;
  registry_init_size();
  size_t count = 0;
  for (size_t i = 0; i < g_registry_size; ++i)
    count += registry_entry_applies_to_mode(&g_options_registry[i], mode,
                                            for_binary_help);
  option_descriptor_t *result =
      count ? SAFE_MALLOC(count * sizeof(*result), option_descriptor_t *)
            : NULL;
  if (!result) {
    *num_options = 0;
    return NULL;
  }
  size_t out = 0;
  for (size_t i = 0; i < g_registry_size; ++i)
    if (registry_entry_applies_to_mode(&g_options_registry[i], mode,
                                       for_binary_help))
      result[out++] = registry_entry_to_descriptor(&g_options_registry[i]);
  *num_options = out;
  return result;
}

/**
 * @brief Get raw access to registry for completions filtering
 *
 * Returns a pointer to the internal registry array. The array is
 * NULL-terminated (final entry has long_name == NULL). Used by completions
 * generators.
 *
 * @return Pointer to registry array (read-only), or NULL on error
 */
const registry_entry_t *registry_get_raw(void) {
  registry_init_size();
  return g_options_registry;
}

/**
 * @brief Get total number of registry entries
 *
 * @return Number of options in registry (not including NULL terminator)
 */
size_t registry_get_count(void) {
  registry_init_size();
  return g_registry_size;
}

// ============================================================================
// Completion Metadata Access (Phase 3 Implementation)
// ============================================================================

const option_metadata_t *options_registry_get_metadata(const char *long_name) {
  if (!long_name) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Long name is NULL");
    return NULL;
  }

  // Look up option in registry and return its metadata
  registry_init_size();
  for (size_t i = 0; i < g_registry_size; i++) {
    const registry_entry_t *entry = &g_options_registry[i];
    if (entry->long_name && strcmp(entry->long_name, long_name) == 0) {
      // Return the metadata from the registry entry
      return &entry->metadata;
    }
  }

  // If not found, return empty metadata
  static option_metadata_t empty_metadata = {0};
  return &empty_metadata;
}

const char **options_registry_get_enum_values(const char *option_name,
                                              const char ***descriptions,
                                              size_t *count) {
  if (!option_name || !count) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Option name is NULL or count is NULL");
    if (count)
      *count = 0;
    return NULL;
  }

  const option_metadata_t *meta = options_registry_get_metadata(option_name);
  if (!meta || meta->input_type != OPTION_INPUT_ENUM || !meta->enum_values ||
      meta->enum_values[0] == NULL) {
    SET_ERRNO(ERROR_NOT_FOUND, "Option '%s' not found", option_name);
    *count = 0;
    if (descriptions)
      *descriptions = NULL;
    return NULL;
  }

  // Count enum values (NULL-terminated array)
  size_t enum_count = 0;
  while (meta->enum_values[enum_count] != NULL) {
    enum_count++;
  }

  *count = enum_count;
  if (descriptions) {
    *descriptions = meta->enum_descriptions;
  }
  return meta->enum_values;
}

bool options_registry_get_numeric_range(const char *option_name, int *min_out,
                                        int *max_out, int *step_out) {
  if (!option_name || !min_out || !max_out || !step_out) {
    SET_ERRNO(ERROR_INVALID_PARAM,
              "Option name is NULL or min_out, max_out, or step_out is NULL");
    return false;
  }

  const option_metadata_t *meta = options_registry_get_metadata(option_name);
  if (!meta || meta->input_type != OPTION_INPUT_NUMERIC) {
    *min_out = 0;
    *max_out = 0;
    *step_out = 0;
    return false;
  }

  *min_out = meta->numeric_range.min;
  *max_out = meta->numeric_range.max;
  *step_out = meta->numeric_range.step;
  return true;
}

const char **options_registry_get_examples(const char *option_name,
                                           size_t *count) {
  if (!option_name || !count) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Option name is NULL or count is NULL");
    if (count)
      *count = 0;
    return NULL;
  }

  const option_metadata_t *meta = options_registry_get_metadata(option_name);
  if (!meta || !meta->examples || meta->examples[0] == NULL) {
    *count = 0;
    return NULL;
  }

  // Count examples by finding NULL terminator
  size_t example_count = 0;
  for (size_t i = 0; meta->examples[i] != NULL; i++) {
    example_count++;
  }

  *count = example_count;
  return meta->examples;
}

option_input_type_t options_registry_get_input_type(const char *option_name) {
  if (!option_name) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Option name is NULL");
    return OPTION_INPUT_NONE;
  }

  const option_metadata_t *meta = options_registry_get_metadata(option_name);
  if (!meta) {
    SET_ERRNO(ERROR_NOT_FOUND, "Option '%s' not found", option_name);
    return OPTION_INPUT_NONE;
  }

  return meta->input_type;
}

/** @} */
