/**
 * @file
 * @ingroup config
 * @brief 📋 Configuration file parser with schema validation and CLI
 * override support
 */

/**
 * @weakgroup config
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define OPTIONS_CONFIG_QUESTION_BUFFER_SIZE 4096

#include <ascii-chat/tui/notice.h>

#include <ascii-chat/common.h>
#include <ascii-chat/common/error_codes.h>
#include <ascii-chat/crypto/crypto.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/path.h>
#include <ascii-chat/util/utf8.h>
#include <ascii-chat/version.h>
#include <ascii-chat/video/ascii/palette.h>
#include <ascii-chat/video/rgba/color_filter.h>
#include <defer.h>
#include <libflags/builder.h>
#include <libflags/config.h>
#include <libflags/explicit.h>
#include <libflags/format.h>
#include <libplatform/filesystem.h>
#include <libplatform/question.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <libplatform/util/string.h>
#include <options/config.h>
#include <options/enums.h>
#include <options/options.h>
#include <options/rcu.h>
#include <options/registry/mode_defaults.h>
#include <options/registry/registry.h>
#include <options/validation.h>
#include <util/string.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/**
 * Build the scalar and string portion of ascii-chat's configuration schema.
 *
 * The application registry remains authoritative for mode filtering and
 * callbacks while libflags owns storage binding and format conversion.
 */
flags_schema_builder_t *
options_config_build_flags_schema(option_mode_bitmask_t mode_mask) {
  flags_schema_builder_t *builder = flags_schema_builder_create();
  if (!builder)
    return NULL;
  if (registry_add_all_to_flags_config_builder(builder, mode_mask) !=
      ASCIICHAT_OK) {
    flags_schema_builder_destroy(builder);
    return NULL;
  }

  return builder;
}

/**
 * @brief Print configuration debug message
 *
 * Debug messages use the logging system if it's initialized, otherwise
 * they are silently dropped.
 */
#define CONFIG_DEBUG(fmt, ...)                                                 \
  do {                                                                         \
    /* Debug messages are only shown in debug builds after logging is          \
     * initialized */                                                          \
    /* Use log_dev which safely checks initialization itself */                \
    log_dev(fmt, ##__VA_ARGS__);                                               \
  } while (0)

/** @} */

static bool config_write_example_string(FILE *output, const char *value) {
  if (fputc('"', output) == EOF)
    return false;
  for (const unsigned char *p = (const unsigned char *)value; *p; ++p) {
    if (*p < 0x20 || *p == 0x7f) {
      if (fprintf(output, "\\u%04x", (unsigned int)*p) < 0)
        return false;
    } else {
      if ((*p == '"' || *p == '\\') && fputc('\\', output) == EOF)
        return false;
      if (fputc(*p, output) == EOF)
        return false;
    }
  }
  return fputs("\"\n", output) != EOF;
}

static bool config_write_template(FILE *output,
                                  const flags_context_t *context) {
  if (fputs("# ascii-chat configuration file\n"
            "# Leave entries commented to use the runtime defaults for your "
            "mode.\n"
            "# Uncomment and edit the settings you want to override.\n"
            "# For a single mode, prefix the section, e.g. [server.network].\n",
            output) == EOF)
    return false;

  const flags_schema_t *schema = flags_context_schema(context);
  const char *group = "";
  size_t group_length = 0;
  for (size_t i = 0; i < schema->option_count; ++i) {
    const flags_option_spec_t *option = &schema->options[i];
    if (!option->config_key || option->behavior == FLAGS_BEHAVIOR_ACTION ||
        strcmp(option->name, "config") == 0)
      continue;

    const char *separator = strchr(option->config_key, '.');
    if (!separator)
      continue;
    size_t length = (size_t)(separator - option->config_key);
    if (length != group_length ||
        strncmp(group, option->config_key, length) != 0) {
      group = option->config_key;
      group_length = length;
      if (fprintf(output, "\n[%.*s]\n", (int)group_length, group) < 0)
        return false;
    }

    if (option->description) {
      int description_length = (int)strcspn(option->description, "\r\n");
      if (fprintf(output, "# %.*s\n", description_length, option->description) <
          0)
        return false;
    }
    if (fprintf(output, "# %s = ", separator + 1) < 0)
      return false;

    if (option->type == FLAGS_TYPE_CUSTOM) {
      const char *example =
          option->enum_value_count ? option->enum_values[0] : "";
      if (!config_write_example_string(output, example))
        return false;
      continue;
    }

    flags_value_t value = {0};
    if (!flags_get(context, option->name, &value))
      return false;
    if (option->type == FLAGS_TYPE_STRING) {
      if (!config_write_example_string(output,
                                       value.string ? value.string : ""))
        return false;
    } else {
      char example[64] = {0};
      if (option->type == FLAGS_TYPE_DOUBLE)
        // Quoted numbers use the option's text parser and keep full precision.
        snprintf(example, sizeof(example), "\"%.17g\"", value.number);
      else
        flags_format_default_value(option->type, &value, example,
                                   sizeof(example));
      if (fprintf(output, "%s\n", example) < 0)
        return false;
    }
  }
  return true;
}

static asciichat_error_t config_confirm_write(const char *path,
                                              flags_config_format_t format) {
  const char *filename = strrchr(path, PATH_DELIM);
  filename = filename ? filename + 1 : path;
  const char *extension = strrchr(filename, '.');
  if (!extension || !extension[1]) {
    // Extensionless files are loaded as TOML. Stdout bypasses this check.
    if (format == FLAGS_CONFIG_JSON || format == FLAGS_CONFIG_YAML)
      return SET_ERRNO(ERROR_CONFIG, "Use %s for this configuration file: %s",
                       format == FLAGS_CONFIG_JSON
                           ? "a .json extension"
                           : "a .yaml or .yml extension",
                       path);
    return ASCIICHAT_OK;
  }

  char question[OPTIONS_CONFIG_QUESTION_BUFFER_SIZE];
  if (format != FLAGS_CONFIG_AUTO &&
      flags_config_format_from_path(filename) != format) {
    const char *name = format == FLAGS_CONFIG_YAML   ? "YAML"
                       : format == FLAGS_CONFIG_JSON ? "JSON"
                                                     : "TOML";
    safe_snprintf(
        question, sizeof(question),
        "The %s format conflicts with the '%s' file extension. "
        "Automatic loading uses the filename extension.\n\nWrite anyway",
        name, extension);
    if (!ui_notice_confirm(UI_NOTICE_WARNING, question, 30))
      return SET_ERRNO(ERROR_CONFIG, "User declined the format mismatch");
  }

  static const char *const names[] = {"config.toml", "config.json",
                                      "config.yaml", "config.yml"};
  char existing[sizeof("config.toml, config.json, config.yaml, config.yml")] = {
      0};
  size_t used = 0;
  for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i) {
    const char *name = names[i];
    if (platform_strcasecmp(extension, strchr(name, '.')) == 0)
      continue;
    char sibling[PLATFORM_MAX_PATH_LENGTH];
    int length = safe_snprintf(sibling, sizeof(sibling), "%.*s%s",
                               (int)(filename - path), path, name);
    if (length < 0 || (size_t)length >= sizeof(sibling))
      return SET_ERRNO(ERROR_CONFIG,
                       "Configuration directory path is too long");
    if (!platform_is_regular_file(sibling))
      continue;
    used += (size_t)safe_snprintf(existing + used, sizeof(existing) - used,
                                  "%s%s", used ? ", " : "", name);
  }

  if (used) {
    safe_snprintf(question, sizeof(question),
                  "Config files with different extensions already exist in "
                  "this directory: %s. Automatic discovery requires one "
                  "config extension.\n\nWrite anyway",
                  existing);
    if (!ui_notice_confirm(UI_NOTICE_WARNING, question, 30))
      return SET_ERRNO(ERROR_CONFIG,
                       "User declined to write beside an existing config");
  }
  return ASCIICHAT_OK;
}

asciichat_error_t
config_create_default_with_format(const char *config_path,
                                  flags_config_format_t format) {
  char *expanded_path = NULL;
  defer(SAFE_FREE(expanded_path));

  const char *output_path = "-";
  if (config_path && config_path[0] != '\0' && strcmp(config_path, "-") != 0) {
    expanded_path = expand_path(config_path);
    if (!expanded_path)
      SAFE_STRDUP(expanded_path, config_path);
    if (!expanded_path)
      return SET_ERRNO(ERROR_MEMORY, "Failed to resolve config file path");

    char *validated_path = NULL;
    asciichat_error_t validation = path_validate_user_path(
        expanded_path, PATH_ROLE_CONFIG_FILE, &validated_path);
    if (validation != ASCIICHAT_OK) {
      SAFE_FREE(validated_path);
      return validation;
    }
    SAFE_FREE(expanded_path);
    expanded_path = validated_path;
    output_path = expanded_path;

    asciichat_error_t confirmation = config_confirm_write(output_path, format);
    if (confirmation != ASCIICHAT_OK)
      return confirmation;

    struct stat st;
    if (stat(output_path, &st) == 0) {
      if (!platform_is_regular_file(output_path) ||
          platform_access(output_path, PLATFORM_ACCESS_READ) != 0)
        return SET_ERRNO(ERROR_CONFIG, "Not a readable configuration file: %s",
                         output_path);
      log_plain("Config file already exists: %s", output_path);
      char question[OPTIONS_CONFIG_QUESTION_BUFFER_SIZE];
      safe_snprintf(question, sizeof(question),
                    "File already exists: %s\n\nOverwrite", output_path);
      if (!ui_notice_confirm_kind(UI_PROMPT_CONFIG_OVERWRITE, UI_NOTICE_WARNING,
                                  question, 30))
        return SET_ERRNO(ERROR_CONFIG, "User cancelled overwrite");
    } else if (errno != ENOENT) {
      return SET_ERRNO(ERROR_CONFIG,
                       "Unable to access configuration file '%s': %s",
                       output_path, platform_strerror(errno));
    }

    const char *separator = strrchr(output_path, PATH_DELIM);
    if (separator && separator != output_path) {
      char directory[PLATFORM_MAX_PATH_LENGTH];
      const size_t length = (size_t)(separator - output_path);
      if (length >= sizeof(directory))
        return SET_ERRNO(ERROR_CONFIG,
                         "Configuration directory path is too long");
      memcpy(directory, output_path, length);
      directory[length] = '\0';
      asciichat_error_t mkdir_result =
          platform_mkdir_recursive(directory, DIR_PERM_PRIVATE);
      if (mkdir_result != ASCIICHAT_OK)
        return mkdir_result;
    }
  }

  if (format == FLAGS_CONFIG_AUTO)
    format = flags_config_format_from_path(output_path);
  if (format == FLAGS_CONFIG_JSON || format == FLAGS_CONFIG_YAML) {
    // A fresh template preserves each mode's runtime defaults.
    const flags_schema_t schema = {0};
    flags_context_t *context = flags_create(&schema, NULL, 0);
    if (!context)
      return SET_ERRNO(ERROR_MEMORY, "Failed to create configuration context");
    bool written = flags_config_write(context, output_path, format);
    flags_destroy(context);
    if (!written)
      return SET_ERRNO(ERROR_CONFIG, "Failed to write configuration to '%s'",
                       output_path);
    return ASCIICHAT_OK;
  }

  options_t defaults = options_t_new();
  flags_schema_builder_t *builder =
      options_config_build_flags_schema(OPTION_MODE_ALL);
  if (!builder)
    return SET_ERRNO(ERROR_CONFIG, "Failed to build configuration schema");
  flags_context_t *context = flags_create(flags_schema_builder_schema(builder),
                                          &defaults, sizeof(defaults));
  if (!context) {
    flags_schema_builder_destroy(builder);
    return SET_ERRNO(ERROR_CONFIG, "Failed to create configuration context");
  }

  FILE *output = strcmp(output_path, "-") == 0
                     ? stdout
                     : platform_fopen("file_stream", output_path, "wb");
  bool written = output && config_write_template(output, context);
  if (output == stdout)
    written = fflush(output) == 0 && written;
  else if (output)
    written = fclose(output) == 0 && written;
  flags_destroy(context);
  flags_schema_builder_destroy(builder);
  if (!written)
    return SET_ERRNO(ERROR_CONFIG, "Failed to write configuration to '%s'",
                     output_path);
  return ASCIICHAT_OK;
}

asciichat_error_t config_create_default(const char *config_path) {
  return config_create_default_with_format(config_path, FLAGS_CONFIG_AUTO);
}

static bool config_validate_value(const flags_context_t *context,
                                  const flags_option_spec_t *option,
                                  void *user_data, char *error,
                                  size_t error_size) {
  const asciichat_mode_t detected_mode =
      user_data ? *(const asciichat_mode_t *)user_data : MODE_INVALID;
  const registry_entry_t *entry = option->user_data;
  if (detected_mode == MODE_MCP_SERVER && entry->type == OPTION_TYPE_STRING &&
      entry->parse_fn &&
      (entry->offset == offsetof(options_t, address) ||
       entry->offset == offsetof(options_t, address6))) {
    void *storage = flags_context_storage(context);
    if (!storage)
      return false;
    char *field_ptr = (char *)storage + entry->offset;
    char value_copy[OPTIONS_BUFF_SIZE];
    SAFE_STRNCPY(value_copy, field_ptr, sizeof(value_copy));
    const char *text = value_copy;
    if (entry->offset == offsetof(options_t, address) &&
        strcmp(text, "localhost") == 0)
      text = "127.0.0.1";
    char *callback_error = NULL;
    bool valid = entry->parse_fn(text, field_ptr, &callback_error);
    if (!valid) {
      safe_snprintf(error, error_size, "'%s' %s", option->config_key,
                    callback_error ? callback_error : "is invalid");
      free(callback_error);
      return false;
    }
    free(callback_error);
    return true;
  }
  if (entry->type != OPTION_TYPE_INT)
    return true;
  const bool dimension = entry->offset == offsetof(options_t, width) ||
                         entry->offset == offsetof(options_t, height);
  const int min = dimension ? 0 : entry->metadata.numeric_range.min;
  const int max = entry->metadata.numeric_range.max;
  flags_value_t value;
  if (min == max)
    return true;
  if (!flags_get(context, option->name, &value))
    return false;
  if (value.integer >= min && value.integer <= max)
    return true;
  safe_snprintf(error, error_size, "'%s' must be between %d and %d",
                option->config_key, min, max);
  return false;
}

asciichat_error_t config_load_and_apply(asciichat_mode_t detected_mode,
                                        const char *config_path, bool strict,
                                        options_t *opts) {
  if (!opts)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing configuration path or destination");
  if (!config_path)
    return strict ? SET_ERRNO(ERROR_CONFIG, "Missing configuration path")
                  : ASCIICHAT_OK;

  struct stat file_info;
  if (strcmp(config_path, "-") != 0 && stat(config_path, &file_info) != 0) {
    if (!strict && (errno == ENOENT || errno == ENOTDIR))
      return ASCIICHAT_OK;
    return SET_ERRNO(ERROR_CONFIG,
                     "Unable to access configuration file '%s': %s",
                     config_path, platform_strerror(errno));
  }

  const option_mode_bitmask_t mode_mask =
      detected_mode == MODE_DISCOVERY
          ? OPTION_MODE_ALL
          : (option_mode_bitmask_t)(OPTION_MODE_BINARY | (1U << detected_mode));
  flags_schema_builder_t *builder =
      options_config_build_flags_schema(mode_mask);
  if (!builder)
    return SET_ERRNO(ERROR_CONFIG, "Failed to build configuration schema");
  flags_context_t *context =
      flags_create(flags_schema_builder_schema(builder), opts, sizeof(*opts));
  if (!context) {
    flags_schema_builder_destroy(builder);
    return SET_ERRNO(ERROR_MEMORY, "Failed to create configuration context");
  }

  // Older generated files used an empty transport as a placeholder.
  char previous_transport[sizeof(opts->mcp_transport)];
  SAFE_STRNCPY(previous_transport, opts->mcp_transport,
               sizeof(previous_transport));
  flags_config_format_t format = flags_config_format_from_path(config_path);
  const mode_descriptor_t *mode = get_mode_descriptor(detected_mode);
  bool loaded = flags_config_load_scoped(
      context, config_path,
      format == FLAGS_CONFIG_AUTO ? FLAGS_CONFIG_TOML : format,
      mode ? mode->name : NULL);
  char validation_error[OPTIONS_BUFF_SIZE] = {0};
  if (loaded && strict)
    loaded =
        flags_validate_explicit(context, config_validate_value, &detected_mode,
                                validation_error, sizeof(validation_error));
  if (!opts->mcp_transport[0])
    SAFE_STRNCPY(opts->mcp_transport, previous_transport,
                 sizeof(opts->mcp_transport));
  if (loaded && !flags_explicit_state_merge(context)) {
    flags_destroy_preserving_storage(context);
    flags_schema_builder_destroy(builder);
    return SET_ERRNO(ERROR_MEMORY, "Failed to record explicit option state");
  }
  if (loaded)
    options_resolve_flip_x(opts, flags_was_explicitly_set(context, "flip-x"));
  flags_destroy_preserving_storage(context);
  flags_schema_builder_destroy(builder);
  if (!loaded && !strict)
    return ASCIICHAT_OK;
  if (!loaded && validation_error[0])
    return SET_ERRNO(ERROR_CONFIG,
                     "Invalid setting in configuration file '%s': %s",
                     config_path, validation_error);
  if (!loaded)
    return SET_ERRNO(ERROR_CONFIG,
                     "Invalid syntax or setting in configuration file '%s'",
                     config_path);
  return ASCIICHAT_OK;
}

asciichat_error_t config_load_system_and_user(asciichat_mode_t detected_mode,
                                              bool strict, options_t *opts) {
  config_file_list_t config_files = {0};
  flags_config_search_result_t search_result =
      flags_config_discover("config", &config_files, NULL);
  defer(config_file_list_destroy(&config_files));
  if (search_result == FLAGS_CONFIG_SEARCH_CONFLICT)
    return SET_ERRNO(ERROR_CONFIG,
                     "Configuration files have different extensions. "
                     "Use only one of config.toml, config.json, config.yaml, "
                     "and config.yml.");
  if (search_result != FLAGS_CONFIG_SEARCH_OK) {
    if (strict)
      return SET_ERRNO(ERROR_CONFIG,
                       "Failed to search for configuration files");
    CONFIG_DEBUG("Failed to search for configuration files");
    return ASCIICHAT_OK;
  }

  // Cascade load: Load all found configs in reverse order (lowest priority
  // first) This allows higher-priority configs to override lower-priority
  // values. Example: System configs load first, then user configs override
  // them.

  for (size_t i = config_files.count; i > 0; i--) {
    const config_file_result_t *file = &config_files.files[i - 1];
    CONFIG_DEBUG("Loading config from %s", file->path);

    asciichat_errno_scope_t load_scope = errno_scope_begin();
    asciichat_error_t load_result =
        config_load_and_apply(detected_mode, file->path, strict, opts);
    if (load_result != ASCIICHAT_OK && strict)
      return load_result;
    errno_scope_end(load_scope, load_result == ASCIICHAT_OK
                                    ? ASCIICHAT_ERRNO_HANDLED
                                    : ASCIICHAT_ERRNO_DISMISSED);
  }

  return ASCIICHAT_OK;
}

/** @} */
