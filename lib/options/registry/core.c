/**
 * @file
 * @ingroup options
 * @brief Internal helper functions for registry implementation
 *
 * This file contains all the static helper functions used internally
 * by the registry implementation. These functions are not part of the
 * public API and are only used by public_api.c.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

/**
 * @weakgroup options
 * @{
 */

#include <ascii-chat/options/registry/common.h>
#include <options/registry/core.h>
#include <options/registry/registry.h>
#include <string.h>

/**
 * @brief Initialize registry from category builders
 * Populates g_options_registry by concatenating all category arrays
 */
void registry_init_from_builders(void) {
  static bool initialized = false;
  if (initialized) {
    return;
  }

  size_t offset = 0;
  for (int i = 0; g_category_builders[i].entries != NULL; i++) {
    // Count entries in this category (until sentinel terminator)
    size_t count = 0;
    for (const registry_entry_t *e = g_category_builders[i].entries;
         e->long_name != NULL; e++) {
      count++;
    }

    // Copy category entries (count already excludes sentinel)
    if (offset + count <= OPTIONS_REGISTRY_CAPACITY) {
      memcpy(&g_options_registry[offset], g_category_builders[i].entries,
             count * sizeof(registry_entry_t));
      offset += count;
    }
  }

  // Add final null terminator
  if (offset < OPTIONS_REGISTRY_CAPACITY) {
    g_options_registry[offset] =
        (registry_entry_t){.long_name = NULL,
                           .short_name = '\0',
                           .type = OPTION_TYPE_BOOL,
                           .offset = 0,
                           .default_value = NULL,
                           .default_value_size = 0,
                           .help_text = NULL,
                           .group = NULL,
                           .required = false,
                           .env_var_name = NULL,
                           .validate_fn = NULL,
                           .parse_fn = NULL,
                           .owns_memory = false,
                           .optional_arg = false,
                           .mode_bitmask = OPTION_MODE_NONE,
                           .metadata = {0}};
  }

  initialized = true;
}

/**
 * @brief Validate that no short or long options appear more than once in the
 * registry
 * @return Result of SET_ERRNO if duplicates found, ASCIICHAT_OK if valid
 */
asciichat_error_t registry_validate_unique_options(void) {
  // Check for duplicate long options
  for (size_t i = 0; g_options_registry[i].long_name != NULL; i++) {
    const char *long_name = g_options_registry[i].long_name;
    if (!long_name || long_name[0] == '\0') {
      continue; // Skip empty long names
    }

    for (size_t j = i + 1; g_options_registry[j].long_name != NULL; j++) {
      if (strcmp(g_options_registry[j].long_name, long_name) == 0) {
        return SET_ERRNO(
            ERROR_CONFIG,
            "Duplicate long option '--%s' at registry indices %zu and %zu",
            long_name, i, j);
      }
    }
  }

  // Check for duplicate short options (skip if '\0')
  for (size_t i = 0; g_options_registry[i].long_name != NULL; i++) {
    char short_name = g_options_registry[i].short_name;
    if (short_name == '\0') {
      continue; // Skip if no short option
    }

    for (size_t j = i + 1; g_options_registry[j].long_name != NULL; j++) {
      if (g_options_registry[j].short_name == short_name) {
        return SET_ERRNO(ERROR_CONFIG,
                         "Duplicate short option '-%c' for '--%s' and '--%s' "
                         "at registry indices %zu and %zu",
                         short_name, g_options_registry[i].long_name,
                         g_options_registry[j].long_name, i, j);
      }
    }
  }

  return ASCIICHAT_OK;
}

/**
 * @brief Initialize registry size and metadata
 */
void registry_init_size(void) {
  registry_init_from_builders();

  if (g_registry_size == 0) {
    for (size_t i = 0; g_options_registry[i].long_name != NULL; i++) {
      g_registry_size++;
    }
    // Validate that all options have unique short and long names
    registry_validate_unique_options();
    // DEPRECATED: Metadata is now initialized compile-time in registry entries
    // registry_populate_metadata_for_critical_options();
    g_metadata_populated = true;
  }
}

/**
 * @brief Get a registry entry by long name
 * @note This is used internally for option lookup
 */
const registry_entry_t *registry_find_entry_by_name(const char *long_name) {
  if (!long_name) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Long name is NULL");
    return NULL;
  }

  if (g_registry_size == 0) {
    registry_init_size();
  }

  for (size_t i = 0; g_options_registry[i].long_name != NULL; i++) {
    if (strcmp(g_options_registry[i].long_name, long_name) == 0) {
      return &g_options_registry[i];
    }
  }
  return NULL;
}

/**
 * @brief Get a registry entry by short name
 * @note This is used internally for option lookup
 */
const registry_entry_t *registry_find_entry_by_short(char short_name) {
  if (short_name == '\0') {
    return NULL;
  }

  if (g_registry_size == 0) {
    registry_init_size();
  }

  for (size_t i = 0; g_options_registry[i].long_name != NULL; i++) {
    if (g_options_registry[i].short_name == short_name) {
      return &g_options_registry[i];
    }
  }
  return NULL;
}

option_descriptor_t
registry_entry_to_descriptor(const registry_entry_t *entry) {
  option_descriptor_t descriptor = {0};
  if (!entry)
    return descriptor;
  descriptor.long_name = entry->long_name;
  descriptor.short_name = entry->short_name;
  descriptor.type = entry->type;
  descriptor.offset = entry->offset;
  // Legacy descriptors store string defaults in a pointer slot. The registry
  // and libflags use the string itself.
  descriptor.default_value =
      entry->type == OPTION_TYPE_STRING && entry->default_value
          ? &entry->default_value
          : entry->default_value;
  descriptor.help_text = entry->help_text;
  descriptor.group = entry->group;
  descriptor.arg_placeholder = entry->arg_placeholder;
  descriptor.required = entry->required;
  descriptor.env_var_name = entry->env_var_name;
  descriptor.validate = entry->validate_fn;
  descriptor.parse_fn = entry->parse_fn;
  descriptor.owns_memory = entry->owns_memory;
  descriptor.optional_arg = entry->optional_arg;
  descriptor.mode_bitmask = entry->mode_bitmask;
  descriptor.metadata = entry->metadata;
  descriptor.mode_default_getter = entry->mode_default_getter;
  descriptor.hide_from_binary_help =
      entry->mode_bitmask == OPTION_MODE_DISCOVERY_SVC;
  return descriptor;
}

bool registry_entry_applies_to_mode(const registry_entry_t *entry,
                                    asciichat_mode_t mode,
                                    bool for_binary_help) {
  if (!entry)
    return false;
  if (for_binary_help)
    return (entry->mode_bitmask & OPTION_MODE_ALL) != 0;
  if (mode < 0 || mode >= MODE_INVALID)
    return false;
  const option_mode_bitmask_t mode_bit = (option_mode_bitmask_t)(1U << mode);
  return (entry->mode_bitmask & mode_bit) != 0;
}

/** @} */
