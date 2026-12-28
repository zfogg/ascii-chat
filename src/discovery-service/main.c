
/* Storage capacities in elements; text buffers include the terminating NUL. */
#define DISCOVERY_SERVICE_MAIN_MSG_BUFFER_SIZE 256

/* Existing buffer budgets in bytes, including NUL for text storage. */
#define DISCOVERY_STATS_ROW_CAPACITY 64

#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/discovery/database.h>
#include <ascii-chat/stats/runtime.h>
/**
 * @file
 * @ingroup acds_server
 * @brief ascii-chat Discovery Service (acds) main entry point
 *
 * Discovery server for session management and WebRTC signaling using
 * ACIP binary protocol over raw TCP. Uses the server_like abstraction
 * for TCP/WebSocket/mDNS/UPnP lifecycle management.
 */

/**
 * @weakgroup acds_server
 * @{
 */

#include <ascii-chat/crypto/key_identity/display.h>
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../main.h"
#include "common/session/server_like.h"
#include "discovery-service/main.h"
#include "discovery-service/server.h"
#include "windows_service.h"
#include <ascii-chat/common.h>
#include <ascii-chat/common/sync.h>
#include <ascii-chat/discovery/identity.h>
#include <ascii-chat/discovery/strings.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/password.h>
#include <ascii-chat/util/path.h>
#include <ascii-chat/version.h>
#include <libplatform/compiler.h>
#include <libplatform/filesystem.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <options/options.h>
#include <options/rcu.h>
#include <options/registry/database.h>
#include <sodium.h>
#include <util/string.h>

/* ============================================================================
 * Static State
 * ============================================================================
 */

static acds_server_t g_server;

typedef struct {
  char bytes[PASSWORD_POLICY_MAX_BYTES + 3];
  size_t size;
} database_password_t;

static asciichat_error_t load_database_password(const options_t *opts,
                                                database_password_t *password) {
  const char *file_path = opts->discovery_database_password_file;
  const bool env_password = options_database_environment_password_present();
  if ((opts->discovery_database_password_cli && (*file_path || env_password)) ||
      (*file_path && env_password))
    return SET_ERRNO(ERROR_CONFIG,
                     "Use one discovery database password source");

  if (opts->discovery_database_password_cli) {
    if (platform_isatty(STDIN_FILENO))
      log_warn("--database-password can expose the password in shell history "
               "and process listings. Use ASCII_CHAT_DATABASE_PASSWORD or "
               "--database-password-file instead, and delete this command "
               "from your shell history file.");
    password->size = options_database_password_take(password->bytes);
  } else if (env_password) {
    password->size =
        options_database_environment_password_take(password->bytes);
  } else if (*file_path) {
    FILE *file = platform_fopen_private_read(file_path);
    if (!file)
      return SET_ERRNO(
          ERROR_CONFIG,
          "Cannot open the protected discovery database password file");
    size_t size = fread(password->bytes, 1, sizeof(password->bytes), file);
    const bool complete = !ferror(file) && feof(file);
    fclose(file);
    if (!complete)
      return SET_ERRNO(
          ERROR_CONFIG,
          "Cannot read a complete discovery database password from the file");
    if (size && password->bytes[size - 1] == '\n') {
      --size;
      if (size && password->bytes[size - 1] == '\r')
        --size;
    }
    password->size = size;
  } else if (strcmp(opts->discovery_database_path, ":memory:") == 0 &&
             !opts->discovery_database_migrate) {
    return ASCIICHAT_OK;
  } else {
    return SET_ERRNO(ERROR_CONFIG,
                     "A persistent discovery database needs "
                     "--database-password-file, ASCII_CHAT_DATABASE_PASSWORD, "
                     "or --database-password");
  }

  if (strcmp(opts->discovery_database_path, ":memory:") == 0)
    return SET_ERRNO(ERROR_CONFIG,
                     "Database passwords require a persistent database path");
  const password_policy_result_t result =
      password_validate(password->bytes, password->size);
  return result == PASSWORD_POLICY_OK
             ? ASCIICHAT_OK
             : SET_ERRNO(ERROR_CONFIG, "%s", password_policy_message(result));
}

/* ============================================================================
 * server_like Callbacks
 * ============================================================================
 */

static void acds_interrupt_fn(int sig) {
  (void)sig;

  network_server_request_stop(session_server_like_get_network_server());
}

static void acds_stats_provider(stats_view_t *view, void *data) {
  acds_server_t *server = data;
  database_session_stats_t rows[DISCOVERY_STATS_ROW_CAPACITY];
  size_t count = 0;
  uint64_t sessions = 0, participants = 0;
  if (database_stats_snapshot(server->db, rows, 64, &count, &sessions,
                              &participants) != ASCIICHAT_OK) {
    stats_view_add(view, "Sessions: unavailable (database query failed)");
    return;
  }
  if (view->page) {
    stats_view_add(view, "");
    stats_view_add(
        view,
        "SESSION                          PARTICIPANTS   HOST / MIGRATION");
    for (size_t i = 0; i < count; ++i)
      stats_view_add(view, "%-32.32s %12u   %s / %s", rows[i].session_string,
                     rows[i].participants,
                     rows[i].host_ready ? "ready" : "negotiating",
                     rows[i].migrating ? "active" : "none");
    if (sessions > count)
      stats_view_add(view, "Showing first %zu of %llu sessions", count,
                     (unsigned long long)sessions);
  }
  stats_gauge_set(stats_runtime_scope(), STATS_GAUGE_SESSIONS_ACTIVE, sessions);
  stats_gauge_set(stats_runtime_scope(), STATS_GAUGE_PARTICIPANTS_ACTIVE,
                  participants);
  stats_view_add(view, "Active sessions: %llu   Participants: %llu",
                 (unsigned long long)sessions,
                 (unsigned long long)participants);
}

static asciichat_error_t acds_init_fn(void *user_data) {
  database_password_t *database_password = user_data;
  asciichat_error_t result;

  const options_t *opts = options_get();

  log_info("ascii-chat Discovery Service (acds) starting...");
  log_info("Version: %s (%s, %s)", ASCII_CHAT_VERSION_FULL,
           ASCII_CHAT_BUILD_TYPE, ASCII_CHAT_BUILD_DATE);

  // Initialize session string generator (libsodium)
  result = acds_string_init();
  if (result != ASCIICHAT_OK) {
    log_error("Failed to initialize session string generator");
    return result;
  }

  // Load or generate identity keys
  uint8_t public_key[ED25519_PUBLIC_KEY_SIZE];
  uint8_t secret_key[ED25519_PRIVATE_KEY_SIZE];

  const char *acds_key_path = GET_OPTION(encrypt_key);
  bool explicit_identity = acds_key_path && acds_key_path[0];
  char default_key_path[PLATFORM_MAX_PATH_LENGTH] = {0};
  if (!acds_key_path || acds_key_path[0] == '\0') {
    if (windows_service_is_active()) {
      acds_key_path = "discovery_identity";
    } else {
      char *config_dir = get_config_dir();
      if (config_dir) {
        safe_snprintf(default_key_path, sizeof(default_key_path),
                      "%sdiscovery_identity", config_dir);
        free(config_dir);
        acds_key_path = default_key_path;
      }
    }
  }
  log_info("Loading discovery identity key");
  result = acds_identity_load(acds_key_path, public_key, secret_key);

  if (result != ASCIICHAT_OK) {
    if (explicit_identity ||
        platform_access(acds_key_path, PLATFORM_ACCESS_EXISTS) == 0) {
      log_error("Failed to load discovery identity key");
      return result;
    }
    log_info("Identity key not found, generating new key...");

    result = acds_identity_generate(public_key, secret_key);
    if (result != ASCIICHAT_OK) {
      log_error("Failed to generate identity key");
      return result;
    }

    result = acds_identity_save(acds_key_path, public_key, secret_key);
    if (result != ASCIICHAT_OK) {
      log_error("Failed to save identity key to %s", acds_key_path);
      return result;
    }

    log_info("Saved new identity key to %s", acds_key_path);
  }

  public_key_t identity = {.type = KEY_TYPE_ED25519};
  memcpy(identity.key, public_key, sizeof(identity.key));
  key_identity_announce("DISCOVERY SERVER PUBLIC IDENTITY", &identity);

  // Display server fingerprint
  char fingerprint[HEX_STRING_SIZE_32];
  acds_identity_fingerprint(public_key, fingerprint);
  log_info("Discovery server identity: SHA256:%s", fingerprint);
  char msg[DISCOVERY_SERVICE_MAIN_MSG_BUFFER_SIZE];
  safe_snprintf(msg, sizeof(msg), "Server fingerprint: SHA256:%s", fingerprint);
  log_console(LOG_INFO, msg);

  // Create config from options for server initialization
  acds_config_t config = {0};
  int port_num = GET_OPTION(port);
  if (port_num < 1 || port_num > 65535) {
    log_error("Invalid port: %d (must be 1-65535)", port_num);
    return ERROR_INVALID_PARAM;
  }
  config.port = port_num;

  const char *address =
      opts && opts->address[0] != '\0' ? opts->address : "127.0.0.1";
  const char *address6 =
      opts && opts->address6[0] != '\0' ? opts->address6 : "::1";
  const char *log_file =
      opts && opts->log_file[0] != '\0' ? opts->log_file : "acds.log";
  SAFE_STRNCPY(config.address, address, sizeof(config.address));
  SAFE_STRNCPY(config.address6, address6, sizeof(config.address6));
  SAFE_STRNCPY(config.database_path, GET_OPTION(discovery_database_path),
               sizeof(config.database_path));
  SAFE_STRNCPY(config.key_path, acds_key_path, sizeof(config.key_path));
  SAFE_STRNCPY(config.log_file, log_file, sizeof(config.log_file));
  config.log_level = GET_OPTION(log_level);
  config.require_server_identity = GET_OPTION(require_server_identity) != 0;
  config.require_client_identity = GET_OPTION(require_client_identity) != 0;
  config.require_client_verify = GET_OPTION(require_client_verify) != 0;

  if (config.require_server_identity) {
    log_info(
        "Security: Requiring signed identity from servers creating sessions");
  }
  if (config.require_client_identity) {
    log_info(
        "Security: Requiring signed identity from clients joining sessions");
  }
  if (config.require_client_verify) {
    log_info("Security: Requiring clients to prove discovery server identity "
             "verification");
  }

  // Parse STUN servers from comma-separated list
  config.stun_count = 0;
  memset(config.stun_servers, 0, sizeof(config.stun_servers));
  const char *stun_servers_str = GET_OPTION(stun_servers);
  if (stun_servers_str && stun_servers_str[0] != '\0') {
    char stun_copy[OPTIONS_BUFF_SIZE];
    SAFE_STRNCPY(stun_copy, stun_servers_str, sizeof(stun_copy));

    char *saveptr = NULL;
    char *token = platform_strtok_r(stun_copy, ",", &saveptr);
    while (token && config.stun_count < 4) {
      while (*token == ' ' || *token == '\t')
        token++;
      size_t len = strlen(token);
      while (len > 0 && (token[len - 1] == ' ' || token[len - 1] == '\t')) {
        token[--len] = '\0';
      }

      if (len > 0 && len < sizeof(config.stun_servers[0].host)) {
        config.stun_servers[config.stun_count].host_len = (uint8_t)len;
        SAFE_STRNCPY(config.stun_servers[config.stun_count].host, token,
                     sizeof(config.stun_servers[config.stun_count].host));
        log_info("Added STUN server: %s", token);
        config.stun_count++;
      } else if (len > 0) {
        log_warn("STUN server URL too long (max 63 chars): %s", token);
      }

      token = platform_strtok_r(NULL, ",", &saveptr);
    }
  }

  // Parse TURN servers from comma-separated list
  config.turn_count = 0;
  memset(config.turn_servers, 0, sizeof(config.turn_servers));
  const char *turn_servers_str = GET_OPTION(turn_servers);
  const char *turn_username_str = GET_OPTION(turn_username);
  const char *turn_credential_str = GET_OPTION(turn_credential);

  if (turn_servers_str && turn_servers_str[0] != '\0') {
    char turn_copy[OPTIONS_BUFF_SIZE];
    SAFE_STRNCPY(turn_copy, turn_servers_str, sizeof(turn_copy));

    char *saveptr = NULL;
    char *token = platform_strtok_r(turn_copy, ",", &saveptr);
    while (token && config.turn_count < 4) {
      while (*token == ' ' || *token == '\t')
        token++;
      size_t len = strlen(token);
      while (len > 0 && (token[len - 1] == ' ' || token[len - 1] == '\t')) {
        token[--len] = '\0';
      }

      if (len > 0 && len < sizeof(config.turn_servers[0].url)) {
        config.turn_servers[config.turn_count].url_len = (uint8_t)len;
        SAFE_STRNCPY(config.turn_servers[config.turn_count].url, token,
                     sizeof(config.turn_servers[config.turn_count].url));

        if (turn_username_str && turn_username_str[0] != '\0') {
          size_t username_len = strlen(turn_username_str);
          if (username_len < sizeof(config.turn_servers[0].username)) {
            config.turn_servers[config.turn_count].username_len =
                (uint8_t)username_len;
            SAFE_STRNCPY(
                config.turn_servers[config.turn_count].username,
                turn_username_str,
                sizeof(config.turn_servers[config.turn_count].username));
          }
        }

        if (turn_credential_str && turn_credential_str[0] != '\0') {
          size_t credential_len = strlen(turn_credential_str);
          if (credential_len < sizeof(config.turn_servers[0].credential)) {
            config.turn_servers[config.turn_count].credential_len =
                (uint8_t)credential_len;
            SAFE_STRNCPY(
                config.turn_servers[config.turn_count].credential,
                turn_credential_str,
                sizeof(config.turn_servers[config.turn_count].credential));
          }
        }

        log_info("Added TURN server: %s (username: %s)", token,
                 turn_username_str && turn_username_str[0] ? turn_username_str
                                                           : "<none>");
        config.turn_count++;
      } else if (len > 0) {
        log_warn("TURN server URL too long (max 63 chars): %s", token);
      }

      token = platform_strtok_r(NULL, ",", &saveptr);
    }
  }

  // Copy TURN secret for dynamic credential generation
  const char *turn_secret_str = GET_OPTION(turn_secret);
  if (turn_secret_str && turn_secret_str[0] != '\0') {
    SAFE_STRNCPY(config.turn_secret, turn_secret_str,
                 sizeof(config.turn_secret));
    log_info("TURN dynamic credential generation enabled");
  } else {
    config.turn_secret[0] = '\0';
  }

  // Check for shutdown request during startup
  if (session_server_like_shutdown_requested()) {
    log_info(
        "Shutdown signal received during initialization, aborting startup");
    return ASCIICHAT_OK;
  }

  // Initialize server (DB, rate limiter, worker pool — TCP server comes from
  // server_like)
  if (database_password && database_password->size) {
    config.database_password = database_password->bytes;
    config.database_password_size = database_password->size;
  }
  result = acds_server_init(&g_server, &config);
  if (database_password)
    sodium_memzero(database_password, sizeof(*database_password));
  if (result != ASCIICHAT_OK) {
    log_error("Server initialization failed");
    return result;
  }

  // acds_server_init clears the server struct, so install the identity only
  // after initialization. WebSocket crypto handshakes sign with these keys.
  memcpy(g_server.identity_public, public_key,
         sizeof(g_server.identity_public));
  memcpy(g_server.identity_secret, secret_key,
         sizeof(g_server.identity_secret));

  // Check again after server init in case SIGTERM arrived during init
  if (session_server_like_shutdown_requested()) {
    log_info("Shutdown signal received after server initialization");
    return ASCIICHAT_OK;
  }

  stats_runtime_set_provider(acds_stats_provider, &g_server);
  log_info("Discovery service initialized");
  return ASCIICHAT_OK;
}

static void acds_cleanup_fn(void *user_data) {
  stats_runtime_set_provider(NULL, NULL);
  (void)user_data;
  log_info("Shutting down discovery server...");
  acds_server_shutdown(&g_server);
  log_info("Discovery server stopped");
}

/* ============================================================================
 * Entry Point
 * ============================================================================
 */

static void acds_status_fn(void *user_data, ui_status_t *status) {
  (void)user_data;
  network_server_t *tcp = session_server_like_get_network_server();
  if (tcp)
    ui_status_gather(tcp, NULL, network_server_config(tcp)->ipv4_address,
                     network_server_config(tcp)->ipv6_address,
                     (uint16_t)GET_OPTION(port), g_server.stats.start_time,
                     "Discovery Service", false, status);
}

int acds_main(void) {
  const options_t *opts = options_get();
  database_password_t password = {0};
  asciichat_error_t result = load_database_password(opts, &password);
  if (result != ASCIICHAT_OK) {
    sodium_memzero(&password, sizeof(password));
    return result;
  }
  if (opts->discovery_database_migrate) {
    result = database_migrate(opts->discovery_database_path, password.bytes,
                              password.size);
    sodium_memzero(&password, sizeof(password));
    if (result == ASCIICHAT_OK)
      log_info("Discovery database encrypted. Protected recovery copy retained "
               "in the .migration directory.");
    return result;
  }
  session_server_like_config_t config = {
      // Required callbacks
      .init_fn = acds_init_fn,
      .ready_fn = windows_service_ready,
      .init_user_data = &password,
      .interrupt_fn = acds_interrupt_fn,

      // Cleanup
      .cleanup_fn = acds_cleanup_fn,
      .cleanup_user_data = NULL,

      .status_fn = acds_status_fn,
      .status_user_data = NULL,

      .connections = acds_network_callbacks,
      .connection_user_data = &g_server,
      .websocket_enabled = true,
      .max_payload =
          CONSENSUS_HANDOFF_HEADER + CONSENSUS_HANDOFF_PROBE_BYTES + 1024,
      .partial_timeout_ms = 5000,
      .idle_timeout_ms = 60000,

      // mDNS
      .mdns =
          {
              .enabled = true,
              .service_name = "ascii-chat-Discovery-Service",
              .service_type = "_ascii-chat-discovery-service._tcp",
          },

      // UPnP
      .upnp =
          {
              .enabled = true,
              .description = "ascii-chat ACDS",
          },

      // System
      .raise_fd_limit = true,
      .fd_limit_target = 65536,
  };

  // Native Windows console events reach signal_exit(), not the CRT signal
  // handler. Route them through the owner so the listener stops and its mapping
  // is removed.
  set_interrupt_callback(session_server_like_request_shutdown);
  result = session_server_like_run(&config);
  set_interrupt_callback(NULL);
  sodium_memzero(&password, sizeof(password));
  return result;
}

/** @} */
