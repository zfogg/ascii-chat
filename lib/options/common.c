/**
 * @file
 * @ingroup options
 * @brief Common utilities and helpers for option parsing
 *
 * Shared helper functions, validators, and global variables used by all
 * option parsing modules (client.c, server.c, mirror.c).
 */

/**
 * @weakgroup options
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define OPTIONS_COMMON_BUFFER_BUFFER_SIZE 256
#define OPTIONS_COMMON_SUGGESTION_BUFFER_SIZE 256

#include <errno.h>
#include <libflags/builder.h>
#include <libflags/format.h>
#include <libflags/help.h>
#include <libflags/values.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <limits.h>
#include <options/builder.h>
#include <options/common.h>
#include <options/enums.h>
#include <options/registry/registry.h>
#include <stdlib.h>

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/common.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/string.h>
#include <ascii-chat/util/utf8.h>
#include <options/levenshtein.h>
#include <options/validation.h>

int strtoint_safe(const char *str) {
  if (!str || !*str)
    return INT_MIN;
  errno = 0;
  char *end = NULL;
  long value = strtol(str, &end, 10);
  if (errno == ERANGE || end == str || *end != '\0' || value < INT_MIN ||
      value > INT_MAX)
    return INT_MIN;
  return (int)value;
}

bool validate_port_opt(const char *value_str, uint16_t *out_port) {
  if (!out_port || !value_str)
    return false;
  return flags_parse_port(value_str, out_port);
}

bool validate_fps_opt(const char *value_str, int *out_fps) {
  int32_t fps = 0;
  if (!out_fps || !flags_parse_int32(value_str, &fps) || fps <= 0)
    return false;
  *out_fps = fps;
  return true;
}

const char *options_get_type_placeholder(option_type_t type) {
  switch (type) {
  case OPTION_TYPE_INT:
    return "INTEGER";
  case OPTION_TYPE_DOUBLE:
    return "NUMBER";
  case OPTION_TYPE_STRING:
    return "STRING";
  case OPTION_TYPE_CALLBACK:
    return "VALUE";
  case OPTION_TYPE_BOOL:
    return "BOOLEAN";
  default:
    return "";
  }
}

int options_format_default_value(option_type_t type, const void *default_value,
                                 char *buf, size_t bufsize) {
  if (!default_value || !buf || !bufsize)
    return 0;
  switch (type) {
  case OPTION_TYPE_BOOL:
    return safe_snprintf(buf, bufsize, "%s",
                         *(const bool *)default_value ? OPT_VALUE_TRUE
                                                      : OPT_VALUE_FALSE);
  case OPTION_TYPE_INT:
    return safe_snprintf(buf, bufsize, "%d", *(const int *)default_value);
  case OPTION_TYPE_STRING: {
    const char *text;
    memcpy(&text, default_value, sizeof(text));
    return text ? safe_snprintf(buf, bufsize, "%s", text) : 0;
  }
  case OPTION_TYPE_DOUBLE:
    return safe_snprintf(buf, bufsize, "%.2f", *(const double *)default_value);
  default:
    return 0;
  }
}

const char *
find_similar_option_with_mode(const char *unknown_opt,
                              const options_config_t *config,
                              option_mode_bitmask_t current_mode_bitmask) {
  if (!unknown_opt || !config)
    return NULL;
  const char *name =
      unknown_opt +
      (unknown_opt[0] == '-' ? (unknown_opt[1] == '-' ? 2 : 1) : 0);
  const option_descriptor_t *best = NULL;
  size_t distance = SIZE_MAX;
  for (size_t i = 0; i < config->num_descriptors; ++i) {
    const option_descriptor_t *candidate = &config->descriptors[i];
    if (!candidate->long_name)
      continue;
    size_t d = asciichat_levenshtein(name, candidate->long_name);
    if (d < distance) {
      distance = d;
      best = candidate;
    }
  }
  if (!best || distance > LEVENSHTEIN_SUGGESTION_THRESHOLD)
    return NULL;
  static char suggestion[OPTIONS_COMMON_SUGGESTION_BUFFER_SIZE];
  safe_snprintf(suggestion, sizeof(suggestion), "Did you mean '--%s'?",
                best->long_name);
  (void)current_mode_bitmask;
  return suggestion;
}
#include <ascii-chat/util/parsing.h>
#include <ascii-chat/util/password.h>
#include <ascii-chat/util/path.h>
#include <ascii-chat/util/string.h>
#include <libplatform/terminal.h>
#include <sys/stat.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// ============================================================================
// Helper Functions
// ============================================================================

// Helper to format all available modes for an option (used in error messages)
// Returns comma-separated list like "server, client, mirror" or "global
// options"
const char *format_available_modes(option_mode_bitmask_t mode_bitmask) {
  static char buffer[OPTIONS_COMMON_BUFFER_BUFFER_SIZE];
  buffer[0] = '\0';

  bool first = true;

  // Check if it's a global/binary option
  if (mode_bitmask & OPTION_MODE_BINARY) {
    SAFE_SNPRINTF(buffer, sizeof(buffer), "global options");
    return buffer;
  }

  // Build comma-separated list of modes (ordered: default, client, server,
  // mirror, discovery-service)
  if (mode_bitmask & OPTION_MODE_DISCOVERY) {
    safe_snprintf(buffer + strlen(buffer), sizeof(buffer) - strlen(buffer),
                  "%sdefault", first ? "" : ", ");
    first = false;
  }
  if (mode_bitmask & OPTION_MODE_CLIENT) {
    safe_snprintf(buffer + strlen(buffer), sizeof(buffer) - strlen(buffer),
                  "%sclient", first ? "" : ", ");
    first = false;
  }
  if (mode_bitmask & OPTION_MODE_SERVER) {
    safe_snprintf(buffer + strlen(buffer), sizeof(buffer) - strlen(buffer),
                  "%sserver", first ? "" : ", ");
    first = false;
  }
  if (mode_bitmask & OPTION_MODE_MIRROR) {
    safe_snprintf(buffer + strlen(buffer), sizeof(buffer) - strlen(buffer),
                  "%smirror", first ? "" : ", ");
    first = false;
  }
  if (mode_bitmask & OPTION_MODE_DISCOVERY_SVC) {
    safe_snprintf(buffer + strlen(buffer), sizeof(buffer) - strlen(buffer),
                  "%sdiscovery-service", first ? "" : ", ");
    first = false;
  }

  if (mode_bitmask & OPTION_MODE_MCP_SERVER) {
    safe_snprintf(buffer + strlen(buffer), sizeof(buffer) - strlen(buffer),
                  "%smcp-server", first ? "" : ", ");
    first = false;
  }
  if (mode_bitmask & OPTION_MODE_API_SERVER) {
    safe_snprintf(buffer + strlen(buffer), sizeof(buffer) - strlen(buffer),
                  "%sapi-server", first ? "" : ", ");
  }

  // Fallback if no modes matched
  if (buffer[0] == '\0') {
    SAFE_SNPRINTF(buffer, sizeof(buffer), "unknown mode");
  }

  return buffer;
}

// Forward declaration for get_required_argument (defined later in file)
char *get_required_argument(const char *opt_value, char *buffer,
                            size_t buffer_size, const char *option_name,
                            asciichat_mode_t mode);

// Validate and retrieve required argument for an option
char *validate_required_argument(const char *option_arg, char *argbuf,
                                 size_t argbuf_size, const char *option_name,
                                 asciichat_mode_t mode) {
  char *value =
      get_required_argument(option_arg, argbuf, argbuf_size, option_name, mode);
  if (!value) {
    (void)option_error_invalid();
  }
  return value;
}

// Detect default SSH key path for the current user
asciichat_error_t detect_default_ssh_key(char *key_path, size_t path_size) {
  // Use expand_path utility to resolve ~/.ssh/id_ed25519
  char *full_path = expand_path("~/.ssh/id_ed25519");
  if (!full_path) {
    return SET_ERRNO(ERROR_CONFIG, "Could not expand SSH key path");
  }

  // Check if the Ed25519 private key file exists
  struct stat st;
  bool found = (stat(full_path, &st) == 0 && S_ISREG(st.st_mode));

  if (found) {
    SAFE_SNPRINTF(key_path, path_size, "%s", full_path);
    log_debug("Found default SSH key: %s", full_path);
    SAFE_FREE(full_path);
    return ASCIICHAT_OK;
  }

  log_error("No Ed25519 SSH key found at %s", full_path);
  SAFE_FREE(full_path);
  return SET_ERRNO(ERROR_CRYPTO_KEY,
                   "Only Ed25519 keys are supported (modern, secure, fast). "
                   "Generate a new key with: ssh-keygen -t ed25519");
}

// ============================================================================
// Argument Processing Helpers
// ============================================================================

// Helper function to strip equals sign from optarg if present
char *strip_equals_prefix(const char *opt_value, char *buffer,
                          size_t buffer_size) {
  if (!opt_value)
    return NULL;

  SAFE_SNPRINTF(buffer, buffer_size, "%s", opt_value);
  char *value_str = buffer;
  if (value_str[0] == '=') {
    value_str++; // Skip the equals sign
  }

  // Return NULL for empty strings (treat as missing argument)
  if (strlen(value_str) == 0) {
    return NULL;
  }

  return value_str;
}

// Helper function to handle required arguments with consistent error messages
// Returns NULL on error (caller should check and return error code)
char *get_required_argument(const char *opt_value, char *buffer,
                            size_t buffer_size, const char *option_name,
                            asciichat_mode_t mode) {
  // Check if opt_value is NULL or empty
  if (!opt_value || strlen(opt_value) == 0) {
    goto error;
  }

  // Check if getopt_long returned the option name itself as the argument
  // This happens when a long option requiring an argument is at the end of argv
  if (opt_value && option_name && strcmp(opt_value, option_name) == 0) {
    goto error;
  }

  // Process the argument normally
  char *value_str = strip_equals_prefix(opt_value, buffer, buffer_size);
  if (!value_str) {
    goto error;
  }

  return value_str;

error:
  (void)0;
  const char *mode_name =
      (mode == MODE_SERVER ? "server"
                           : (mode == MODE_MIRROR ? "mirror" : "client"));
  log_error("%s: option '--%s' requires an argument", mode_name, option_name);
  return NULL; // Signal error to caller
}

// Read password from stdin with prompt (returns allocated string or NULL on
// error)
char *read_password_from_stdin(const char *prompt) {
  char *password_buf = SAFE_MALLOC(PASSWORD_MAX_LEN, char *);
  if (!password_buf) {
    return NULL;
  }

  if (prompt_password_simple(prompt, password_buf, PASSWORD_MAX_LEN) != 0) {
    SAFE_FREE(password_buf);
    return NULL;
  }

  return password_buf; // Caller must free
}

// ============================================================================
// Global Variable Definitions
// ============================================================================
// Removed: All opt_* global variables moved to RCU options_t struct
// Access these via GET_OPTION(field_name) for thread-safe lock-free reads
// Modify via options_set_*() functions for thread-safe updates
// ============================================================================

// These flags are used during parsing, not part of RCU options
bool auto_width = true, auto_height = true;

// Default weights; must add up to 1.0
ASCIICHAT_API const float weight_red = 0.2989f;
ASCIICHAT_API const float weight_green = 0.5866f;
ASCIICHAT_API const float weight_blue = 0.1145f;

// Color channel lookup tables (used by image.c for palette precomputation)
// Size must match ASCII_LUMINANCE_LEVELS (256) from ascii.h
unsigned short int RED[256];
unsigned short int GREEN[256];
unsigned short int BLUE[256];
unsigned short int GRAY[256];

// ============================================================================
// Shared Option Parsers (Client + Mirror Common Options)
// ============================================================================

asciichat_error_t parse_color_mode_option(const char *value_str,
                                          options_t *opts) {
  if (!value_str || !opts) {
    return ERROR_INVALID_PARAM;
  }

  if (strcmp(value_str, OPT_VALUE_AUTO) == 0 || strcmp(value_str, "a") == 0) {
    opts->color_mode = COLOR_MODE_AUTO;
  } else if (strcmp(value_str, OPT_COLOR_MODE_NONE) == 0 ||
             strcmp(value_str, OPT_COLOR_MODE_MONO) == 0) {
    opts->color_mode = COLOR_MODE_NONE;
  } else if (strcmp(value_str, OPT_COLOR_MODE_16) == 0 ||
             strcmp(value_str, "16color") == 0 ||
             strcmp(value_str, "ansi") == 0) {
    opts->color_mode = COLOR_MODE_16_COLOR;
  } else if (strcmp(value_str, OPT_COLOR_MODE_256) == 0 ||
             strcmp(value_str, "256color") == 0) {
    opts->color_mode = COLOR_MODE_256_COLOR;
  } else if (strcmp(value_str, OPT_COLOR_MODE_TRUECOLOR) == 0 ||
             strcmp(value_str, "24bit") == 0 || strcmp(value_str, "tc") == 0 ||
             strcmp(value_str, "rgb") == 0 ||
             strcmp(value_str, OPT_VALUE_TRUE) == 0) {
    opts->color_mode = COLOR_MODE_TRUECOLOR;
  } else {
    log_error(
        "Invalid color mode '%s'. Valid modes: auto, none, 16, 256, truecolor",
        value_str);
    return ERROR_INVALID_PARAM;
  }

  return ASCIICHAT_OK;
}

asciichat_error_t parse_render_mode_option(const char *value_str,
                                           options_t *opts) {
  if (!value_str || !opts) {
    return ERROR_INVALID_PARAM;
  }

  if (strcmp(value_str, OPT_RENDER_MODE_FOREGROUND) == 0 ||
      strcmp(value_str, OPT_RENDER_MODE_FG) == 0) {
    opts->render_mode = RENDER_MODE_FOREGROUND;
  } else if (strcmp(value_str, OPT_RENDER_MODE_BACKGROUND) == 0 ||
             strcmp(value_str, OPT_RENDER_MODE_BG) == 0) {
    opts->render_mode = RENDER_MODE_BACKGROUND;
  } else if (strcmp(value_str, OPT_RENDER_MODE_HALF_BLOCK) == 0 ||
             strcmp(value_str, "halfblock") == 0) {
    opts->render_mode = RENDER_MODE_HALF_BLOCK;
  } else {
    log_error("Invalid render mode '%s'. Valid modes: foreground, background, "
              "half-block",
              value_str);
    return ERROR_INVALID_PARAM;
  }

  return ASCIICHAT_OK;
}

asciichat_error_t parse_palette_option(const char *value_str, options_t *opts) {
  if (!value_str || !opts) {
    return ERROR_INVALID_PARAM;
  }

  if (strcmp(value_str, OPT_PALETTE_STANDARD) == 0) {
    opts->palette_type = PALETTE_STANDARD;
  } else if (strcmp(value_str, OPT_PALETTE_BLOCKS) == 0) {
    opts->palette_type = PALETTE_BLOCKS;
  } else if (strcmp(value_str, OPT_PALETTE_DIGITAL) == 0) {
    opts->palette_type = PALETTE_DIGITAL;
  } else if (strcmp(value_str, OPT_PALETTE_MINIMAL) == 0) {
    opts->palette_type = PALETTE_MINIMAL;
  } else if (strcmp(value_str, OPT_PALETTE_COOL) == 0) {
    opts->palette_type = PALETTE_COOL;
  } else if (strcmp(value_str, OPT_PALETTE_BRAILLE) == 0) {
    opts->palette_type = PALETTE_BRAILLE;
  } else if (strcmp(value_str, OPT_PALETTE_CUSTOM) == 0) {
    opts->palette_type = PALETTE_CUSTOM;
  } else {
    log_error("Invalid palette '%s'. Valid palettes: standard, blocks, "
              "digital, minimal, cool, braille, custom",
              value_str);
    return ERROR_INVALID_PARAM;
  }

  return ASCIICHAT_OK;
}

asciichat_error_t parse_palette_chars_option(const char *value_str,
                                             options_t *opts) {
  if (!value_str || !opts) {
    return ERROR_INVALID_PARAM;
  }

  if (strlen(value_str) >= sizeof(opts->palette_custom)) {
    log_error("Invalid palette-chars: too long (%zu chars, max %zu)",
              strlen(value_str), sizeof(opts->palette_custom) - 1);
    return ERROR_INVALID_PARAM;
  }

  SAFE_STRNCPY(opts->palette_custom, value_str, sizeof(opts->palette_custom));
  opts->palette_custom[sizeof(opts->palette_custom) - 1] = '\0';
  opts->palette_custom_set = true;
  opts->palette_type = PALETTE_CUSTOM;

  return ASCIICHAT_OK;
}

asciichat_error_t parse_width_option(const char *value_str, options_t *opts) {
  if (!opts) {
    return ERROR_INVALID_PARAM;
  }

  int32_t width_val;
  if (!flags_parse_int32(value_str, &width_val) || width_val <= 0) {
    log_error("Invalid width value '%s'. Width must be a positive integer.",
              value_str ? value_str : "(null)");
    return ERROR_INVALID_PARAM;
  }

  opts->width = width_val;
  opts->auto_width = false;

  return ASCIICHAT_OK;
}

asciichat_error_t parse_height_option(const char *value_str, options_t *opts) {
  if (!opts) {
    return ERROR_INVALID_PARAM;
  }

  int32_t height_val;
  if (!flags_parse_int32(value_str, &height_val) || height_val <= 0) {
    log_error("Invalid height value '%s'. Height must be a positive integer.",
              value_str ? value_str : "(null)");
    return ERROR_INVALID_PARAM;
  }

  opts->height = height_val;
  opts->auto_height = false;

  return ASCIICHAT_OK;
}

asciichat_error_t parse_webcam_index_option(const char *value_str,
                                            options_t *opts) {
  if (!opts) {
    return ERROR_INVALID_PARAM;
  }

  int32_t index_val;
  if (!flags_parse_int32(value_str, &index_val) || index_val < 0 ||
      index_val > USHRT_MAX) {
    log_error("Invalid webcam index '%s'. Webcam index must be a non-negative "
              "integer.",
              value_str ? value_str : "(null)");
    return ERROR_INVALID_PARAM;
  }

  opts->webcam_index = (unsigned short int)index_val;

  return ASCIICHAT_OK;
}

asciichat_error_t parse_snapshot_delay_option(const char *value_str,
                                              options_t *opts) {
  if (!value_str || !opts) {
    return ERROR_INVALID_PARAM;
  }

  char *endptr;
  float delay = strtof(value_str, &endptr);
  if (endptr == value_str || *endptr != '\0' || delay < 0.0f) {
    log_error("Invalid snapshot delay '%s'. Must be a non-negative number.",
              value_str);
    return ERROR_INVALID_PARAM;
  }

  opts->snapshot_delay = delay;

  return ASCIICHAT_OK;
}

asciichat_error_t parse_log_level_option(const char *value_str,
                                         options_t *opts) {
  if (!opts) {
    return ERROR_INVALID_PARAM;
  }

  char error_msg[BUFFER_SIZE_SMALL];
  int log_level =
      validate_opt_log_level(value_str, error_msg, sizeof(error_msg));

  if (log_level == -1) {
    log_error("%s", error_msg);
    return ERROR_INVALID_PARAM;
  }

  opts->log_level = (log_level_t)log_level;

  return ASCIICHAT_OK;
}

// ============================================================================
// Option Formatting Utilities
// ============================================================================

// ============================================================================
// Terminal Dimension Utilities
// ============================================================================

void update_dimensions_for_full_height(options_t *opts) {
  if (!opts) {
    return;
  }

  unsigned short int term_width, term_height;

  // Note: Logging is not available during options_init, so we can't use
  // log_debug here
  asciichat_error_t result = get_terminal_size(&term_width, &term_height);

  if (result == ASCIICHAT_OK) {
    // If both dimensions are auto, set height to terminal height and let
    // aspect_ratio calculate width
    if (opts->auto_height && opts->auto_width) {
      opts->height = term_height;
      opts->width = term_width; // Also set width when both are auto
    }
    // If only height is auto, use full terminal height
    else if (opts->auto_height) {
      opts->height = term_height;
    }
    // If only width is auto, use full terminal width
    else if (opts->auto_width) {
      opts->width = term_width;
    }
  } else {
    // Terminal size detection failed, but we can still continue with defaults
  }
}

void update_dimensions_to_terminal_size(options_t *opts) {
  if (!opts) {
    return;
  }

  unsigned short int term_width, term_height;
  // Get current terminal size (get_terminal_size already handles ioctl first,
  // then $COLUMNS/$LINES fallback)
  asciichat_error_t terminal_result =
      get_terminal_size(&term_width, &term_height);
  if (terminal_result == ASCIICHAT_OK) {
    // Use INFO level so this is visible without -v flag (important for
    // debugging dimension issues)
    log_dev("Terminal size detected: %ux%u (auto_width=%d, auto_height=%d)",
            term_width, term_height, opts->auto_width, opts->auto_height);
    if (opts->auto_width) {
      opts->width = term_width;
      log_dev("Auto-width: set width to %u", opts->width);
    }
    if (opts->auto_height) {
      opts->height = term_height;
      log_dev("Auto-height: set height to %u", opts->height);
    }
    log_dev("Final dimensions: %ux%u", opts->width, opts->height);
  } else {
    // Terminal detection failed - keep the default values set in options_init()
    log_warn("TERMINAL_DETECT_FAIL: Could not detect terminal size, using "
             "defaults: %ux%u",
             opts->width, opts->height);
  }
}

// ============================================================================
// Generic Usage Function (Unified Implementation)
// ============================================================================

/**
 * @brief Mode metadata for usage display
 * @brief Mode metadata for usage display
 */
typedef struct {
  asciichat_mode_t mode;   ///< Application mode
  const char *command;     ///< Subcommand, or NULL for top-level help
  const char *description; ///< One-line description of mode
} mode_metadata_t;

static const mode_metadata_t mode_info[] = {
    {MODE_API_SERVER, "api-server", "HTTP image-to-ASCII API"},
    {MODE_MCP_SERVER, "mcp-server", "MCP rendering tools over stdio or HTTP"},
    {MODE_SERVER, "server",
     "host a server mixing video and audio for ascii-chat clients"},
    {MODE_CLIENT, "client", "connect to an ascii-chat server"},
    {MODE_MIRROR, "mirror",
     "use the webcam or files or urls without network connections"},
    {MODE_DISCOVERY_SERVICE, "discovery-service",
     "secure p2p session signalling"},
    {MODE_DISCOVERY, NULL, "Video chat in your terminal"},
};

void usage(FILE *desc, asciichat_mode_t mode) {
  if (!desc)
    return;

  const mode_metadata_t *metadata = NULL;
  for (size_t i = 0; i < sizeof(mode_info) / sizeof(mode_info[0]); i++) {
    if (mode_info[i].mode == mode) {
      metadata = &mode_info[i];
      break;
    }
  }
  if (!metadata) {
    fprintf(desc, "error: Unknown mode\n");
    return;
  }

  char program[BUFFER_SIZE_SMALL];
  safe_snprintf(program, sizeof(program), "ascii-chat%s%s",
                metadata->command ? " " : "",
                metadata->command ? metadata->command : "");
  const char *title = !metadata->command && utf8_output_enabled()
                          ? "💻📸 ascii-chat 🔡💬"
                          : program;

#ifndef __EMSCRIPTEN__
  options_config_t *config =
      options_preset_unified(title, metadata->description);
  if (!config) {
    fprintf(desc, "Error: Failed to create options config\n");
    return;
  }
  // The preset supplies usage and examples. Its legacy parser descriptors
  // are disabled, so populate the renderer from the current option registry.
  size_t option_count;
  const option_descriptor_t *options = options_registry_get_for_display(
      mode, mode == MODE_DISCOVERY, &option_count);
  if (!options) {
    fprintf(desc, "Error: Failed to load options for help\n");
    options_config_destroy(config);
    return;
  }
  SAFE_FREE(config->descriptors);
  config->descriptors = (option_descriptor_t *)options;
  config->num_descriptors = option_count;

  const int previous_fd = colored_string_set_output_fd(platform_fileno(desc));
  options_print_help_for_mode(config, mode, title, metadata->description, desc);
  colored_string_set_output_fd(previous_fd);
  options_config_destroy(config);
#else
  flags_schema_builder_t *builder = flags_schema_builder_create();
  const option_mode_bitmask_t mode_mask =
      (option_mode_bitmask_t)(OPTION_MODE_BINARY | (1U << mode));
  if (!builder ||
      registry_add_all_to_flags_builder(builder, mode_mask) != ASCIICHAT_OK ||
      !flags_help_write_grouped_options(flags_schema_builder_schema(builder),
                                        title, metadata->description, desc))
    fprintf(desc, "Error: Failed to render options\n");
  if (builder)
    flags_schema_builder_destroy(builder);
#endif
}

// ============================================================================
// Options Validation Helper
// ============================================================================

asciichat_error_t validate_options_and_report(const void *config,
                                              const void *opts) {
  if (!opts) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Options are NULL");
  }

  const options_t *options = (const options_t *)opts;
  if (options->webrtc_relay_only && options->detected_mode == MODE_CLIENT) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Relay only requires discovery mode; connect using a session name");
  }
  if (options->webrtc_relay_only && options->detected_mode == MODE_SERVER &&
      !options->discovery) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Server relay only requires --discovery");
  }
  if (options->webrtc_relay_only &&
      (options->no_webrtc || options->webrtc_disable_turn)) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "--webrtc-relay-only conflicts with --no-webrtc or "
                     "--webrtc-disable-turn");
  }
  if ((options->turn_username[0] != '\0') !=
      (options->turn_credential[0] != '\0')) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Provide both --turn-username and --turn-credential, or "
                     "leave both blank");
  }
  if (strlen(options->turn_username) > 127 ||
      strlen(options->turn_credential) > 127) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "TURN username and credential must each fit 127 bytes");
  }
  (void)config;
  return options_validate_libflags((options_t *)options);
}

// ============================================================================
// Print Project Links
// ============================================================================

void print_project_links(FILE *desc) {
  if (!desc) {
    return;
  }

  const char *prefix = utf8_output_enabled() ? "🔗" : "-";
  (void)fprintf(desc, "%s %s\n", prefix,
                colored_string(LOG_COLOR_GREY, "https://ascii-chat.com"));
  (void)fprintf(
      desc, "%s %s\n", prefix,
      colored_string(LOG_COLOR_GREY, "https://github.com/zfogg/ascii-chat"));
}

/** @} */
