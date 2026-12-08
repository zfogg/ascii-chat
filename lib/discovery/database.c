#include <ascii-chat/common/limits.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/otel.h>
#include <ascii-chat/stats/runtime.h>
/**
 * @file
 * @ingroup acds_database
 * @brief 💾 SQLite-based session management implementation
 *
 * SQLite is the single source of truth for all session data.
 * All session operations go directly to the database.
 * WAL mode provides good concurrent read performance.
 */

/**
 * @weakgroup acds_database
 * @{
 */

#include <ascii-chat/discovery/database.h>
#include <ascii-chat/discovery/strings.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/network/acip/acds_client.h>
#include <ascii-chat/network/webrtc/turn_credentials.h>
#include <ascii-chat/util/time.h>
#include <inttypes.h>
#include <sodium.h>
#include <string.h>
#include <time.h>

// ============================================================================
// SQL Query Constants (Defined Once - Compile-time string concatenation)
// ============================================================================

#include "queries.h"
#include "database_crypto.h"
#include <ascii-chat/util/password.h>

/** Generate a random RFC 4122 version 4 UUID. */
static void generate_uuid(uint8_t uuid_out[SESSION_ID_SIZE]) {
  randombytes_buf(uuid_out, 16);
  uuid_out[6] = (uuid_out[6] & 0x0F) | 0x40; // Version 4
  uuid_out[8] = (uuid_out[8] & 0x3F) | 0x80; // RFC4122 variant
}

/**
 * @brief Get current time in milliseconds
 */
static uint64_t database_get_current_time_ms(void) {
  uint64_t current_time_ns = time_get_realtime_ns();
  return time_ns_to_ms(current_time_ns);
}

/**
 * @brief Verify password against hash
 */
static bool verify_password(const char *password, const char *hash) {
  return crypto_pwhash_str_verify(hash, password, strlen(password)) == 0;
}

/**
 * @brief Load session from SQLite row
 *
 * @param stmt Prepared statement positioned at a row
 * @return Allocated session_entry_t or NULL on error
 */
static session_entry_t *load_session_from_row(sqlite3_stmt *stmt) {
  session_entry_t *session =
      SAFE_MALLOC(sizeof(session_entry_t), session_entry_t *);
  if (!session) {
    return NULL;
  }
  memset(session, 0, sizeof(*session));

  // Column order from SELECT statements must match:
  // 0: session_string, 1: session_id, 2: host_pubkey, 3: password_hash,
  // 4: max_participants, 5: current_participants, 6: capabilities,
  // 7: has_password, 8: expose_ip_publicly, 9: session_type,
  // 10: server_address, 11: server_port, 12: created_at, 13: expires_at,
  // 14: last_activity_at, 15: initiator_id, 16: host_established, 17:
  // host_participant_id, 18: host_address, 19: host_port, 20:
  // host_connection_type, 21: in_migration, 22: migration_start_ns

  const char *str = (const char *)sqlite3_column_text(stmt, 0);
  if (str) {
    SAFE_STRNCPY(session->session_string, str, sizeof(session->session_string));
  }

  const void *blob = sqlite3_column_blob(stmt, 1);
  if (blob) {
    memcpy(session->session_id, blob, SESSION_ID_SIZE);
  }

  blob = sqlite3_column_blob(stmt, 2);
  if (blob) {
    memcpy(session->host_pubkey, blob, ED25519_PUBLIC_KEY_SIZE);
  }

  str = (const char *)sqlite3_column_text(stmt, 3);
  if (str) {
    SAFE_STRNCPY(session->password_hash, str, sizeof(session->password_hash));
  }

  session->max_participants = (uint8_t)sqlite3_column_int(stmt, 4);
  session->current_participants = (uint8_t)sqlite3_column_int(stmt, 5);
  session->capabilities = (uint8_t)sqlite3_column_int(stmt, 6);
  session->has_password = sqlite3_column_int(stmt, 7) != 0;
  session->expose_ip_publicly = sqlite3_column_int(stmt, 8) != 0;
  session->session_type = (uint8_t)sqlite3_column_int(stmt, 9);

  str = (const char *)sqlite3_column_text(stmt, 10);
  if (str) {
    SAFE_STRNCPY(session->server_address, str, sizeof(session->server_address));
  }

  session->server_port = (uint16_t)sqlite3_column_int(stmt, 11);
  session->created_at = (uint64_t)sqlite3_column_int64(stmt, 12);
  session->expires_at = (uint64_t)sqlite3_column_int64(stmt, 13);
  session->last_activity_at = (uint64_t)sqlite3_column_int64(stmt, 14);

  // Discovery mode host negotiation fields
  blob = sqlite3_column_blob(stmt, 15);
  if (blob) {
    memcpy(session->initiator_id, blob, SESSION_ID_SIZE);
  }

  session->host_established = sqlite3_column_int(stmt, 16) != 0;

  blob = sqlite3_column_blob(stmt, 17);
  if (blob) {
    memcpy(session->host_participant_id, blob, SESSION_ID_SIZE);
  }

  str = (const char *)sqlite3_column_text(stmt, 18);
  if (str) {
    SAFE_STRNCPY(session->host_address, str, sizeof(session->host_address));
  }

  session->host_port = (uint16_t)sqlite3_column_int(stmt, 19);
  session->host_connection_type = (uint8_t)sqlite3_column_int(stmt, 20);

  // Host migration state
  session->in_migration = sqlite3_column_int(stmt, 21) != 0;
  session->migration_start_ns = (uint64_t)sqlite3_column_int64(stmt, 22);

  return session;
}

/**
 * @brief Load participants for a session from database
 */
static void load_session_participants(sqlite3 *db, session_entry_t *session) {
  const char *sql = database_queries[DATABASE_QUERY_GetSessionParticipants].sql;

  sqlite3_stmt *stmt = NULL;
  if (ascii_otel_sqlite_prepare(db, sql, &stmt) != SQLITE_OK) {
    return;
  }

  if ((sqlite3_bind_text(
           stmt, sqlite3_bind_parameter_index(stmt, ":session_string"),
           session->session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    log_error("Failed to bind SQLite query parameters");
    return;
  }

  size_t idx = 0;
  while (sqlite3_step(stmt) == SQLITE_ROW && idx < MAX_SESSION_PARTICIPANTS) {
    participant_t *p = SAFE_MALLOC(sizeof(participant_t), participant_t *);
    if (!p) {
      break;
    }
    memset(p, 0, sizeof(*p));

    const void *blob = sqlite3_column_blob(stmt, 0);
    if (blob) {
      memcpy(p->participant_id, blob, SESSION_ID_SIZE);
    }

    blob = sqlite3_column_blob(stmt, 1);
    if (blob) {
      memcpy(p->identity_pubkey, blob, ED25519_PUBLIC_KEY_SIZE);
    }

    p->joined_at = (uint64_t)sqlite3_column_int64(stmt, 2);

    session->participants[idx++] = p;
  }

  sqlite3_finalize(stmt);
}

// ============================================================================
// Database Lifecycle
// ============================================================================

static int read_wal_mode(void *context, int columns, char **values, char **names) {
  (void)names;
  if (columns == 1 && values[0] && strcmp(values[0], "wal") == 0)
    *(bool *)context = true;
  return 0;
}

static asciichat_error_t database_init_impl(const char *db_path, const char *password,
                                            size_t password_size, sqlite3 **db) {
  ASCII_OTEL_SCOPE(DATABASE_INIT);
  if (!db_path || !db) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "db_path or db is NULL");
  }

  log_info("Opening database: %s", db_path);

  // Signaling workers share this connection; macOS SQLite defaults to
  // multi-thread mode.
  int rc = password
               ? discovery_database_open_encrypted(db_path, password, password_size, db)
               : sqlite3_open_v2(db_path, db,
                     SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, NULL);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    sqlite3_close(*db);
    *db = NULL;
    return SET_ERRNO(ERROR_CONFIG,
        "Failed to open discovery database (SQLite status %d). Check the password, file integrity and whether plaintext migration is needed",
        rc);
  }

  const gotel_query_catalog_t query_catalog = {
      database_queries, DATABASE_QUERY_COUNT, database_query_get};
  ascii_otel_sqlite_catalog(*db, &query_catalog);
  // Enable Write-Ahead Logging for concurrent reads
  char *err_msg = NULL;
  bool wal_enabled = false;
  rc = sqlite3_exec(*db, database_queries[DATABASE_QUERY_EnableWAL].sql,
                    read_wal_mode, &wal_enabled, &err_msg);
  if (password && (rc != SQLITE_OK || !wal_enabled)) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    sqlite3_free(err_msg);
    sqlite3_close(*db);
    *db = NULL;
    return SET_ERRNO(ERROR_CONFIG, "Cannot enable WAL for encrypted discovery database (SQLite status %d)", rc);
  }
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    log_warn("Failed to enable WAL mode: %s",
             err_msg ? err_msg : "unknown error");
    sqlite3_free(err_msg);
  }

  // Enable foreign key constraints
  rc = sqlite3_exec(*db, database_queries[DATABASE_QUERY_EnableForeignKeys].sql,
                    NULL, NULL, &err_msg);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    log_error("Failed to enable foreign keys: %s",
              err_msg ? err_msg : "unknown error");
    sqlite3_free(err_msg);
    sqlite3_close(*db);
    *db = NULL;
    return SET_ERRNO(ERROR_CONFIG, "Failed to enable foreign keys");
  }

  // Create schema
  const database_query_id_t schema[] = {
      DATABASE_QUERY_SchemaSessions,
      DATABASE_QUERY_SchemaParticipants,
      DATABASE_QUERY_SchemaRateEvents,
      DATABASE_QUERY_SchemaIdxSessionsId,
      DATABASE_QUERY_SchemaIdxSessionsActivity,
      DATABASE_QUERY_SchemaIdxParticipantsSession,
      DATABASE_QUERY_SchemaIdxRateEvents};
  for (size_t i = 0; i < sizeof(schema) / sizeof(schema[0]); ++i) {
    rc = sqlite3_exec(*db, database_queries[schema[i]].sql, NULL, NULL,
                      &err_msg);
    if (rc != SQLITE_OK)
      break;
  }
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    log_error("Failed to create schema: %s",
              err_msg ? err_msg : "unknown error");
    sqlite3_free(err_msg);
    sqlite3_close(*db);
    *db = NULL;
    return SET_ERRNO(ERROR_CONFIG, "Failed to create database schema");
  }

  rc = sqlite3_exec(
      *db, database_queries[DATABASE_QUERY_SchemaSessionTransports].sql, NULL,
      NULL, NULL);
  if (rc == SQLITE_OK)
    rc = sqlite3_exec(
        *db, database_queries[DATABASE_QUERY_SchemaSessionTransportHosts].sql,
        NULL, NULL, NULL);
  if (rc == SQLITE_OK)
    rc = sqlite3_exec(
        *db, database_queries[DATABASE_QUERY_SchemaClearTransportsTrigger].sql,
        NULL, NULL, NULL);
  if (rc != SQLITE_OK) {
    sqlite3_close(*db);
    *db = NULL;
    return SET_ERRNO(ERROR_CONFIG,
                     "Cannot create discovery transport metadata table");
  }

  // Idempotent, transactional migration from the untyped key table. A policy
  // row is also the migration marker: reopening must never restore revoked
  // keys.
  sqlite3_stmt *legacy_table = NULL;
  rc = ascii_otel_sqlite_prepare(
      *db, database_queries[DATABASE_QUERY_HasLegacySessionKeys].sql,
      &legacy_table);
  bool has_legacy_keys = false;
  if (rc == SQLITE_OK) {
    rc = sqlite3_step(legacy_table);
    has_legacy_keys = rc == SQLITE_ROW;
    if (rc == SQLITE_ROW || rc == SQLITE_DONE)
      rc = SQLITE_OK;
  }
  sqlite3_finalize(legacy_table);
  const database_query_id_t migration_schema[] = {
      DATABASE_QUERY_BeginTransaction, DATABASE_QUERY_SchemaKeyPolicy,
      DATABASE_QUERY_SchemaIdentityKeys};
  for (size_t i = 0; rc == SQLITE_OK &&
                     i < sizeof(migration_schema) / sizeof(migration_schema[0]);
       ++i)
    rc = sqlite3_exec(*db, database_queries[migration_schema[i]].sql, NULL,
                      NULL, &err_msg);
  if (rc == SQLITE_OK && has_legacy_keys) {
    // Read legacy keys only during migration; new databases do not create the
    // superseded table or its indexes. Existing tables remain intact.
    const char *legacy_import =
        database_queries[DATABASE_QUERY_ImportLegacySessionKeys].sql;
    rc = sqlite3_exec(*db, legacy_import, NULL, NULL, &err_msg);
  }
  const database_query_id_t migration_backfill[] = {
      DATABASE_QUERY_BackfillSessionIdentityKeys,
      DATABASE_QUERY_BackfillSessionKeyPolicy,
      DATABASE_QUERY_CommitTransaction};
  for (size_t i = 0; rc == SQLITE_OK && i < sizeof(migration_backfill) /
                                                sizeof(migration_backfill[0]);
       ++i)
    rc = sqlite3_exec(*db, database_queries[migration_backfill[i]].sql, NULL,
                      NULL, &err_msg);
  if (rc != SQLITE_OK) {
    log_error("Failed to migrate session keys: %s",
              err_msg ? err_msg : "unknown error");
    sqlite3_free(err_msg);
    sqlite3_exec(*db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    sqlite3_close(*db);
    *db = NULL;
    return SET_ERRNO(ERROR_CONFIG, "Failed to migrate session keys");
  }

  log_info(
      "Database initialized successfully (SQLite as single source of truth)");
  return ASCIICHAT_OK;
}

asciichat_error_t database_init(const char *db_path, sqlite3 **db) {
  return database_init_impl(db_path, NULL, 0, db);
}

asciichat_error_t database_init_encrypted(const char *db_path, const char *password,
                                         size_t password_size, sqlite3 **db) {
  if (db)
    *db = NULL;
  if (!password || !password_size)
    return SET_ERRNO(ERROR_CONFIG, "A password is required for a persistent discovery database");
  const password_policy_result_t policy = password_validate(password, password_size);
  if (policy != PASSWORD_POLICY_OK)
    return SET_ERRNO(ERROR_CONFIG, "%s", password_policy_message(policy));
  if (!db_path || !*db_path || strcmp(db_path, ":memory:") == 0)
    return SET_ERRNO(ERROR_INVALID_PARAM, "An encrypted discovery database needs a file path");
  return database_init_impl(db_path, password, password_size, db);
}

void database_close(sqlite3 *db) {
  ASCII_OTEL_SCOPE(DATABASE_CLOSE);
  if (!db) {
    return;
  }
  sqlite3_close(db);
  log_debug("Database closed");
}

// ============================================================================
// Session Operations
// ============================================================================

static asciichat_error_t
database_session_create_row(sqlite3 *db, const acip_session_create_t *req,
                            const acds_config_t *config,
                            acip_session_created_t *resp) {
  ASCII_OTEL_SCOPE(DATABASE_SESSION_CREATE);
  if (!db || !req || !config || !resp) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "db, req, config, or resp is NULL");
  }

  memset(resp, 0, sizeof(*resp));

  // Generate or use reserved session string
  char session_string[ACIP_MAX_SESSION_STRING_LEN] = {0};
  if (req->reserved_string_len > 0) {
    const char *reserved_str = (const char *)(req + 1);
    size_t len = req->reserved_string_len < (ACIP_MAX_SESSION_STRING_LEN - 1)
                     ? req->reserved_string_len
                     : (ACIP_MAX_SESSION_STRING_LEN - 1);
    memcpy(session_string, reserved_str, len);
    session_string[len] = '\0';

    if (!is_session_string(session_string)) {
      asciichat_error_context_t ctx;
      if (HAS_ERRNO(&ctx)) {
        return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid session string: %s (%s)",
                         session_string, ctx.context_message);
      }
      return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid session string: %s",
                       session_string);
    }
  } else {
    asciichat_error_t result =
        acds_string_generate(session_string, sizeof(session_string));
    if (result != ASCIICHAT_OK) {
      return result;
    }
  }

  // Generate session ID
  uint8_t session_id[SESSION_ID_SIZE];
  generate_uuid(session_id);

  // Set timestamps
  uint64_t now = database_get_current_time_ms();
  uint64_t expires_at = now + ACIP_SESSION_EXPIRATION_MS;

  // Calculate max_participants
  uint8_t max_participants =
      req->max_participants > 0 &&
              req->max_participants <= MAX_SESSION_PARTICIPANTS
          ? req->max_participants
          : MAX_SESSION_PARTICIPANTS;

  // Insert into database
  const char *sql = database_queries[DATABASE_QUERY_CreateSession].sql;

  sqlite3_stmt *stmt = NULL;
  int rc = ascii_otel_sqlite_prepare(db, sql, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare session insert: %s",
                     sqlite3_errmsg(db));
  }

  log_info("expose_ip_publicly=%d, server_address='%s' server_port=%u, "
           "session_type=%u, "
           "has_password=%u",
           req->expose_ip_publicly, req->server_address, req->server_port,
           req->session_type, req->has_password);
  if ((sqlite3_bind_text(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_string"),
                         session_string, -1, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_id"),
                         session_id, 16, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_blob(
           stmt, sqlite3_bind_parameter_index(stmt, ":host_pubkey"),
           req->identity_pubkey, 32, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_text(
           stmt, sqlite3_bind_parameter_index(stmt, ":password_hash"),
           req->has_password ? (const char *)req->password_hash : NULL, -1,
           SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_int(stmt,
                        sqlite3_bind_parameter_index(stmt, ":max_participants"),
                        max_participants) != SQLITE_OK) ||
      (sqlite3_bind_int(stmt,
                        sqlite3_bind_parameter_index(stmt, ":capabilities"),
                        req->capabilities) != SQLITE_OK) ||
      (sqlite3_bind_int(stmt,
                        sqlite3_bind_parameter_index(stmt, ":has_password"),
                        req->has_password ? 1 : 0) != SQLITE_OK) ||
      (sqlite3_bind_int(
           stmt, sqlite3_bind_parameter_index(stmt, ":expose_ip_publicly"),
           req->expose_ip_publicly ? 1 : 0) != SQLITE_OK) ||
      (sqlite3_bind_int(stmt,
                        sqlite3_bind_parameter_index(stmt, ":session_type"),
                        req->session_type) != SQLITE_OK) ||
      (sqlite3_bind_text(
           stmt, sqlite3_bind_parameter_index(stmt, ":server_address"),
           req->server_address, -1, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_int(stmt,
                        sqlite3_bind_parameter_index(stmt, ":server_port"),
                        req->server_port) != SQLITE_OK) ||
      (sqlite3_bind_int64(stmt,
                          sqlite3_bind_parameter_index(stmt, ":created_at"),
                          (sqlite3_int64)now) != SQLITE_OK) ||
      (sqlite3_bind_int64(stmt,
                          sqlite3_bind_parameter_index(stmt, ":expires_at"),
                          (sqlite3_int64)expires_at) != SQLITE_OK) ||
      (sqlite3_bind_int64(
           stmt, sqlite3_bind_parameter_index(stmt, ":last_activity_at"),
           (sqlite3_int64)now) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  sqlite3_finalize(stmt);

  if (rc != SQLITE_DONE) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    if (rc == SQLITE_CONSTRAINT) {
      return SET_ERRNO(ERROR_INVALID_STATE, "Session string already exists: %s",
                       session_string);
    }
    return SET_ERRNO(ERROR_CONFIG, "Failed to insert session: %s",
                     sqlite3_errmsg(db));
  }

  // Fill response
  resp->session_string_len = (uint8_t)strlen(session_string);
  SAFE_STRNCPY(resp->session_string, session_string,
               sizeof(resp->session_string));
  memcpy(resp->session_id, session_id, SESSION_ID_SIZE);
  resp->expires_at = expires_at;
  resp->stun_count = config->stun_count;
  resp->turn_count = config->turn_count;

  log_info("Session created: %s (session_id=%02x%02x%02x%02x..., "
           "max_participants=%d, has_password=%d)",
           session_string, session_id[0], session_id[1], session_id[2],
           session_id[3], max_participants, req->has_password ? 1 : 0);

  return ASCIICHAT_OK;
}

asciichat_error_t database_session_create(sqlite3 *db,
                                          const acip_session_create_t *req,
                                          const acds_config_t *config,
                                          acip_session_created_t *resp) {
  if (!req)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing create request");
  return database_session_create_keys(
      db, req, (const uint8_t (*)[32]) & req->identity_pubkey, 1, config, resp);
}

/** Persist a validated set as one savepoint, rolling back session and policy
 * together when any member insert fails. The caller owns the connection mutex.
 */
static asciichat_error_t database_session_create_keys_locked(
    sqlite3 *db, const acip_session_create_t *req, const uint8_t (*keys)[32],
    size_t count, const acds_config_t *config, acip_session_created_t *resp,
    const void *metadata, size_t metadata_length) {
  if (!db || !req || !keys || !config || !resp || count == 0 ||
      count > MAX_SESSION_KEYS)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid session key set");
  memset(resp, 0, sizeof(*resp));
  if ((req->total_keys ? req->total_keys : 1) != count || req->key_index != 0)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Create count does not match key set");
  if (memcmp(keys[0], req->identity_pubkey, sizeof(req->identity_pubkey)) != 0)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Primary key does not match create request");
  for (size_t i = 0; i < count; ++i) {
    if (count > 1 && sodium_is_zero(keys[i], 32))
      return SET_ERRNO(ERROR_INVALID_PARAM,
                       "Anonymous keys cannot authorize a restricted session");
    for (size_t j = 0; j < i; ++j)
      if (memcmp(keys[i], keys[j], sizeof(keys[i])) == 0)
        return SET_ERRNO(ERROR_INVALID_PARAM, "Duplicate Ed25519 key");
  }
  if (sqlite3_exec(db, database_queries[DATABASE_QUERY_BeginKeySet].sql, NULL,
                   NULL, NULL) != SQLITE_OK)
    return SET_ERRNO(ERROR_CONFIG, "Could not begin key-set creation");
  asciichat_error_t result = database_session_create_row(db, req, config, resp);
  sqlite3_stmt *stmt = NULL;
  if (result == ASCIICHAT_OK) {
    int rc = ascii_otel_sqlite_prepare(
        db, database_queries[DATABASE_QUERY_InsertSessionKeyPolicy].sql, &stmt);
    if (rc == SQLITE_OK) {
      rc = sqlite3_bind_text(
          stmt, sqlite3_bind_parameter_index(stmt, ":session_string"),
          resp->session_string, -1, SQLITE_STATIC);
      if (rc == SQLITE_OK)
        rc = sqlite3_bind_int(
            stmt, sqlite3_bind_parameter_index(stmt, ":restricted"), count > 1);
      if (rc == SQLITE_OK)
        rc = sqlite3_step(stmt);
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE)
      result = SET_ERRNO(ERROR_CONFIG, "Could not persist session key policy");
  }
  for (size_t i = 0; result == ASCIICHAT_OK && i < count; ++i) {
    if (!sodium_is_zero(keys[i], 32))
      result = database_session_add_key(db, resp->session_string, keys[i],
                                        (uint32_t)i);
  }
  if (result == ASCIICHAT_OK && metadata_length)
    result = database_session_transport_set(db, resp->session_id, metadata,
                                            metadata_length);
  if (result == ASCIICHAT_OK &&
      sqlite3_exec(db, database_queries[DATABASE_QUERY_CommitKeySet].sql, NULL,
                   NULL, NULL) != SQLITE_OK)
    result = SET_ERRNO(ERROR_CONFIG, "Could not commit session key set");
  if (result != ASCIICHAT_OK) {
    if (sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackToKeySet].sql,
                     NULL, NULL, NULL) == SQLITE_OK)
      sqlite3_exec(db, database_queries[DATABASE_QUERY_CommitKeySet].sql, NULL,
                   NULL, NULL);
    memset(resp, 0, sizeof(*resp));
  }
  return result;
}

asciichat_error_t database_session_create_keys_with_transport(
    sqlite3 *db, const acip_session_create_t *req, const uint8_t (*keys)[32],
    size_t count, const acds_config_t *config, acip_session_created_t *resp,
    const void *metadata, size_t metadata_length) {
  if (!db)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing database");
  // SQLite serializes statements, but a shared connection also needs to keep
  // other client threads out of this multi-statement savepoint.
  sqlite3_mutex *mutex = sqlite3_db_mutex(db);
  sqlite3_mutex_enter(mutex);
  asciichat_error_t result = database_session_create_keys_locked(
      db, req, keys, count, config, resp, metadata, metadata_length);
  sqlite3_mutex_leave(mutex);
  return result;
}

asciichat_error_t database_session_create_keys(
    sqlite3 *db, const acip_session_create_t *req, const uint8_t (*keys)[32],
    size_t count, const acds_config_t *config, acip_session_created_t *resp) {
  return database_session_create_keys_with_transport(db, req, keys, count,
                                                     config, resp, NULL, 0);
}

asciichat_error_t database_session_lookup(sqlite3 *db,
                                          const char *session_string,
                                          const acds_config_t *config,
                                          acip_session_info_t *resp) {
  ASCII_OTEL_SCOPE(DATABASE_SESSION_LOOKUP);
  if (!db || !session_string || !config || !resp) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "db, session_string, config, or resp is NULL");
  }

  memset(resp, 0, sizeof(*resp));

  const char *sql = database_queries[DATABASE_QUERY_LookupSession].sql;

  sqlite3_stmt *stmt = NULL;
  int rc = ascii_otel_sqlite_prepare(db, sql, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare session lookup: %s",
                     sqlite3_errmsg(db));
  }

  if ((sqlite3_bind_text(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_string"),
                         session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  if (rc != SQLITE_ROW) {
    sqlite3_finalize(stmt);
    resp->found = 0;
    log_debug("Session lookup failed: %s (not found)", session_string);
    return ASCIICHAT_OK;
  }

  // Load session data
  resp->found = 1;

  const void *blob = sqlite3_column_blob(stmt, 1);
  if (blob) {
    memcpy(resp->session_id, blob, SESSION_ID_SIZE);
  }

  blob = sqlite3_column_blob(stmt, 2);
  if (blob) {
    memcpy(resp->host_pubkey, blob, ED25519_PUBLIC_KEY_SIZE);
  }

  resp->max_participants = (uint8_t)sqlite3_column_int(stmt, 4);
  resp->current_participants = (uint8_t)sqlite3_column_int(stmt, 5);
  resp->capabilities = (uint8_t)sqlite3_column_int(stmt, 6);
  resp->has_password = sqlite3_column_int(stmt, 7) != 0;
  resp->session_type = (uint8_t)sqlite3_column_int(stmt, 9);
  resp->created_at = (uint64_t)sqlite3_column_int64(stmt, 12);
  resp->expires_at = (uint64_t)sqlite3_column_int64(stmt, 13);

  // ACDS policy flags
  resp->require_server_verify = config->require_server_verify ? 1 : 0;
  resp->require_client_verify = config->require_client_verify ? 1 : 0;

  sqlite3_finalize(stmt);

  log_debug("Session lookup: %s (found, participants=%d/%d)", session_string,
            resp->current_participants, resp->max_participants);

  return ASCIICHAT_OK;
}

/** Check the current policy and proof while the caller holds the connection
 * mutex. A protocol rejection is ASCIICHAT_OK with a nonzero ACIP response
 * error. */
static asciichat_error_t database_session_authorize_join(
    sqlite3 *db, const acip_session_join_t *req, const acds_config_t *config,
    const char *session_string, acip_session_joined_t *resp) {
  sqlite3_stmt *policy = NULL;
  int policy_rc = ascii_otel_sqlite_prepare(
      db, database_queries[DATABASE_QUERY_GetSessionKeyPolicy].sql, &policy);
  if (policy_rc == SQLITE_OK) {
    policy_rc = sqlite3_bind_text(
        policy, sqlite3_bind_parameter_index(policy, ":session_string"),
        session_string, -1, SQLITE_STATIC);
    if (policy_rc == SQLITE_OK)
      policy_rc = sqlite3_step(policy);
  }
  bool restricted =
      policy_rc == SQLITE_ROW && sqlite3_column_int(policy, 0) != 0;
  sqlite3_finalize(policy);
  if (policy_rc != SQLITE_ROW) {
    return SET_ERRNO(ERROR_CONFIG, "Missing session key policy");
  }
  // Restricted admission always requires a current proof, regardless of the
  // service-wide optional identity setting. An advertised key alone is no
  // proof.
  if ((restricted && !database_session_verify_key(db, session_string,
                                                  req->identity_pubkey)) ||
      ((restricted || config->require_client_identity) &&
       (!acds_validate_timestamp(req->timestamp, 300) ||
        acds_verify_session_join(req->identity_pubkey, req->timestamp,
                                 session_string,
                                 req->signature) != ASCIICHAT_OK))) {
    resp->error_code = ACIP_ERROR_INVALID_SIGNATURE;
    SAFE_STRNCPY(resp->error_message, "Session key authorization failed",
                 sizeof(resp->error_message));
    return ASCIICHAT_OK;
  }

  return ASCIICHAT_OK;
}

/** Commit a join using fresh state; the caller holds the connection mutex.
 * Password verification has already completed against the supplied snapshot. */
static asciichat_error_t database_session_join_commit(
    sqlite3 *db, const acip_session_join_t *req, const acds_config_t *config,
    const session_entry_t *verified, acip_session_joined_t *resp,
    session_entry_t **joined) {
  // Generate participant ID
  uint8_t participant_id[SESSION_ID_SIZE];
  generate_uuid(participant_id);
  uint64_t now = database_get_current_time_ms();

  // Begin transaction
  char *err_msg = NULL;
  int rc =
      sqlite3_exec(db, database_queries[DATABASE_QUERY_BeginTransaction].sql,
                   NULL, NULL, &err_msg);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    log_error("Failed to begin transaction: %s", err_msg ? err_msg : "unknown");
    sqlite3_free(err_msg);
    return SET_ERRNO(ERROR_CONFIG, "Failed to begin transaction");
  }

  // Reload inside the transaction: other joins or key administration may have
  // run while this thread was verifying the password without the database lock.
  const char *session_string = verified->session_string;
  session_entry_t *session =
      database_session_find_by_string(db, session_string);
  if (!session || memcmp(session->session_id, verified->session_id,
                         sizeof(session->session_id)) != 0) {
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    session_entry_destroy(session);
    resp->error_code = ACIP_ERROR_SESSION_NOT_FOUND;
    SAFE_STRNCPY(resp->error_message, "Session changed during join",
                 sizeof(resp->error_message));
    return ASCIICHAT_OK;
  }
  asciichat_error_t result =
      database_session_authorize_join(db, req, config, session_string, resp);
  if (result != ASCIICHAT_OK || resp->error_code != ACIP_ERROR_NONE) {
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    session_entry_destroy(session);
    return result;
  }
  if (session->has_password != verified->has_password ||
      strcmp(session->password_hash, verified->password_hash) != 0) {
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    session_entry_destroy(session);
    resp->error_code = ACIP_ERROR_INVALID_PASSWORD;
    SAFE_STRNCPY(resp->error_message, "Session password changed; retry join",
                 sizeof(resp->error_message));
    return ASCIICHAT_OK;
  }
  if (session->current_participants >= session->max_participants) {
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    session_entry_destroy(session);
    resp->error_code = ACIP_ERROR_SESSION_FULL;
    SAFE_STRNCPY(resp->error_message, "Session is full",
                 sizeof(resp->error_message));
    return ASCIICHAT_OK;
  }

  // Insert participant
  const char *insert_sql =
      database_queries[DATABASE_QUERY_InsertParticipant].sql;
  sqlite3_stmt *stmt = NULL;
  rc = ascii_otel_sqlite_prepare(db, insert_sql, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    session_entry_destroy(session);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare participant insert: %s",
                     sqlite3_errmsg(db));
  }

  if ((sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":participant_id"),
                         participant_id, 16, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_text(
           stmt, sqlite3_bind_parameter_index(stmt, ":session_string"),
           session->session_string, -1, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_blob(
           stmt, sqlite3_bind_parameter_index(stmt, ":identity_pubkey"),
           req->identity_pubkey, 32, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_int64(stmt,
                          sqlite3_bind_parameter_index(stmt, ":joined_at"),
                          (sqlite3_int64)now) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    session_entry_destroy(session);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  sqlite3_finalize(stmt);

  if (rc != SQLITE_DONE) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    session_entry_destroy(session);
    return SET_ERRNO(ERROR_CONFIG, "Failed to insert participant: %s",
                     sqlite3_errmsg(db));
  }

  // Update participant count and last activity
  const char *update_sql =
      database_queries[DATABASE_QUERY_IncrementParticipants].sql;
  rc = ascii_otel_sqlite_prepare(db, update_sql, &stmt);
  if (rc == SQLITE_OK) {
    if ((sqlite3_bind_int64(
             stmt, sqlite3_bind_parameter_index(stmt, ":last_activity_at"),
             (sqlite3_int64)now) != SQLITE_OK) ||
        (sqlite3_bind_text(
             stmt, sqlite3_bind_parameter_index(stmt, ":session_string"),
             session->session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
      sqlite3_finalize(stmt);
      sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                   NULL, NULL, NULL);
      session_entry_destroy(session);
      return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
    }
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
  }

  // Set initiator_id if this is the first participant (for discovery mode
  // tiebreaker)
  bool is_first_participant = (session->current_participants == 0);
  bool is_zero_initiator = true;
  for (int i = 0; i < 16; i++) {
    if (session->initiator_id[i] != 0) {
      is_zero_initiator = false;
      break;
    }
  }

  if (is_first_participant || is_zero_initiator) {
    const char *initiator_sql =
        database_queries[DATABASE_QUERY_SetSessionInitiator].sql;
    rc = ascii_otel_sqlite_prepare(db, initiator_sql, &stmt);
    if (rc == SQLITE_OK) {
      if ((sqlite3_bind_blob(
               stmt, sqlite3_bind_parameter_index(stmt, ":initiator_id"),
               participant_id, 16, SQLITE_STATIC) != SQLITE_OK) ||
          (sqlite3_bind_text(
               stmt, sqlite3_bind_parameter_index(stmt, ":session_string"),
               session->session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
        sqlite3_finalize(stmt);
        sqlite3_exec(db,
                     database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                     NULL, NULL, NULL);
        session_entry_destroy(session);
        return SET_ERRNO(ERROR_CONFIG,
                         "Failed to bind SQLite query parameters");
      }
      sqlite3_step(stmt);
      sqlite3_finalize(stmt);
      memcpy(session->initiator_id, participant_id, SESSION_ID_SIZE);
      log_debug("Set initiator_id to new participant %02x%02x...",
                participant_id[0], participant_id[1]);
    }
  }

  // Commit transaction
  rc = sqlite3_exec(db, database_queries[DATABASE_QUERY_CommitTransaction].sql,
                    NULL, NULL, &err_msg);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    log_error("Failed to commit transaction: %s",
              err_msg ? err_msg : "unknown");
    sqlite3_free(err_msg);
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    session_entry_destroy(session);
    return SET_ERRNO(ERROR_CONFIG, "Failed to commit transaction");
  }

  memcpy(resp->participant_id, participant_id, sizeof(resp->participant_id));
  *joined = session;
  return ASCIICHAT_OK;
}

/** Format the committed snapshot after releasing the shared SQLite mutex. */
static void database_session_join_response(session_entry_t *session,
                                           const acds_config_t *config,
                                           acip_session_joined_t *resp) {
  const char *session_string = session->session_string;
  // Fill response
  resp->success = 1;
  resp->error_code = ACIP_ERROR_NONE;
  memcpy(resp->session_id, session->session_id, SESSION_ID_SIZE);

  // Discovery mode host negotiation fields
  memcpy(resp->initiator_id, session->initiator_id, SESSION_ID_SIZE);
  resp->host_established = session->host_established ? 1 : 0;
  if (session->host_established) {
    memcpy(resp->host_id, session->host_participant_id, SESSION_ID_SIZE);
  }
  // peer_count = current_participants (excluding self) that need to negotiate
  resp->peer_count =
      session->current_participants; // Will be incremented after this returns
  // The transport type is not private server-address data. WebRTC clients need
  // it to choose the signaling path even while the server IP remains hidden.
  resp->session_type = session->session_type;

  log_debug("SESSION_JOIN response: session_id=%02x%02x%02x%02x..., "
            "participant_id=%02x%02x%02x%02x..., "
            "initiator=%02x%02x..., host_established=%d, peer_count=%d",
            resp->session_id[0], resp->session_id[1], resp->session_id[2],
            resp->session_id[3], resp->participant_id[0],
            resp->participant_id[1], resp->participant_id[2],
            resp->participant_id[3], resp->initiator_id[0],
            resp->initiator_id[1], resp->host_established, resp->peer_count);

  // IP disclosure logic
  log_debug("has_password=%d, expose_ip_publicly=%d, server_address='%s'",
            session->has_password, session->expose_ip_publicly,
            session->server_address);
  bool reveal_ip = session->has_password || session->expose_ip_publicly;
  log_debug("reveal_ip=%d", reveal_ip);

  if (reveal_ip) {
    SAFE_STRNCPY(resp->server_address, session->server_address,
                 sizeof(resp->server_address));
    resp->server_port = session->server_port;
    // Generate TURN credentials for WebRTC sessions
    if (session->session_type == SESSION_TYPE_WEBRTC &&
        config->turn_secret[0] != '\0') {
      turn_credentials_t turn_creds;
      asciichat_error_t turn_result = turn_generate_credentials(
          session_string, config->turn_secret, 86400, &turn_creds);
      if (turn_result == ASCIICHAT_OK) {
        SAFE_STRNCPY(resp->turn_username, turn_creds.username,
                     sizeof(resp->turn_username));
        SAFE_STRNCPY(resp->turn_password, turn_creds.password,
                     sizeof(resp->turn_password));
        log_debug("Generated TURN credentials for session %s", session_string);
      }
    }

    log_info("Participant joined session %s (participants=%d/%d, server=%s:%d, "
             "type=%s)",
             session_string, session->current_participants + 1,
             session->max_participants, resp->server_address, resp->server_port,
             session->session_type == SESSION_TYPE_WEBRTC ? "WebRTC"
                                                          : "DirectTCP");
  } else {
    log_info("Participant joined session %s (participants=%d/%d, IP WITHHELD)",
             session_string, session->current_participants + 1,
             session->max_participants);
  }

  ascii_otel_call_session_used(session_string);

  session_entry_destroy(session);
}
asciichat_error_t database_session_join(sqlite3 *db,
                                        const acip_session_join_t *req,
                                        const acds_config_t *config,
                                        acip_session_joined_t *resp) {
  ASCII_OTEL_SCOPE(DATABASE_SESSION_JOIN);
  if (!db || !req || !config || !resp) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "db, req, config, or resp is NULL");
  }

  memset(resp, 0, sizeof(*resp));
  resp->success = 0;

  if (req->session_string_len == 0 ||
      req->session_string_len >= sizeof(req->session_string) ||
      memchr(req->session_string, '\0', (size_t)req->session_string_len) ||
      req->session_string[req->session_string_len] != '\0' ||
      (req->has_password &&
       !memchr(req->password, '\0', sizeof(req->password))))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Malformed join request");

  // Extract session string
  char session_string[ACIP_MAX_SESSION_STRING_LEN] = {0};
  size_t len = req->session_string_len < (ACIP_MAX_SESSION_STRING_LEN - 1)
                   ? req->session_string_len
                   : (ACIP_MAX_SESSION_STRING_LEN - 1);
  memcpy(session_string, req->session_string, len);
  session_string[len] = '\0';

  // Find session
  session_entry_t *session =
      database_session_find_by_string(db, session_string);
  if (!session) {
    ascii_otel_metric(ASCII_OTEL_METRIC_LOOKUP_MISS, 1);
    resp->error_code = ACIP_ERROR_SESSION_NOT_FOUND;
    SAFE_STRNCPY(resp->error_message, "Session not found",
                 sizeof(resp->error_message));
    log_warn("Session join failed: %s (not found)", session_string);
    return ASCIICHAT_OK;
  }

  // Reject unauthorized identities before spending Argon2 resources or
  // revealing a password result. This preliminary check is repeated in the
  // transaction.
  sqlite3_mutex *mutex = sqlite3_db_mutex(db);
  sqlite3_mutex_enter(mutex);
  asciichat_error_t result =
      database_session_authorize_join(db, req, config, session_string, resp);
  sqlite3_mutex_leave(mutex);
  if (result != ASCIICHAT_OK || resp->error_code != ACIP_ERROR_NONE) {
    session_entry_destroy(session);
    return result;
  }

  // Check if session is full
  if (session->current_participants >= session->max_participants) {
    session_entry_destroy(session);
    resp->error_code = ACIP_ERROR_SESSION_FULL;
    SAFE_STRNCPY(resp->error_message, "Session is full",
                 sizeof(resp->error_message));
    log_warn("Session join failed: %s (full)", session_string);
    return ASCIICHAT_OK;
  }

  // Verify password if required
  if (session->has_password && req->has_password) {
    if (!verify_password(req->password, session->password_hash)) {
      session_entry_destroy(session);
      resp->error_code = ACIP_ERROR_INVALID_PASSWORD;
      SAFE_STRNCPY(resp->error_message, "Invalid password",
                   sizeof(resp->error_message));
      log_warn("Session join failed: %s (invalid password)", session_string);
      return ASCIICHAT_OK;
    }
  } else if (session->has_password && !req->has_password) {
    session_entry_destroy(session);
    resp->error_code = ACIP_ERROR_INVALID_PASSWORD;
    SAFE_STRNCPY(resp->error_message, "Password required",
                 sizeof(resp->error_message));
    log_warn("Session join failed: %s (password required)", session_string);
    return ASCIICHAT_OK;
  }

  // The immutable snapshot records which session/password was verified. The
  // commit helper reloads mutable state after BEGIN and never hashes under
  // lock.
  session_entry_t *joined = NULL;
  sqlite3_mutex_enter(mutex);
  result =
      database_session_join_commit(db, req, config, session, resp, &joined);
  sqlite3_mutex_leave(mutex);
  session_entry_destroy(session);
  if (joined)
    database_session_join_response(joined, config, resp);
  return result;
}

asciichat_error_t
database_session_leave(sqlite3 *db, const uint8_t session_id[SESSION_ID_SIZE],
                       const uint8_t participant_id[SESSION_ID_SIZE]) {
  ASCII_OTEL_SCOPE(DATABASE_SESSION_LEAVE);
  if (!db || !session_id || !participant_id) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "db, session_id, or participant_id is NULL");
  }

  // Look up session_string from session_id
  char session_string[SESSION_STRING_BUFFER_SIZE] = {0};
  const char *lookup_sql =
      database_queries[DATABASE_QUERY_LookupSessionString].sql;
  sqlite3_stmt *stmt = NULL;
  int rc = ascii_otel_sqlite_prepare(db, lookup_sql, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare session lookup: %s",
                     sqlite3_errmsg(db));
  }

  int session_id_index = sqlite3_bind_parameter_index(stmt, ":session_id");
  rc = session_id_index ? sqlite3_bind_blob(stmt, session_id_index, session_id,
                                            SESSION_ID_SIZE, SQLITE_STATIC)
                        : SQLITE_RANGE;
  if (rc != SQLITE_OK) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind session lookup parameter");
  }
  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  if (rc != SQLITE_ROW) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_INVALID_STATE, "Session not found");
  }

  const char *str = (const char *)sqlite3_column_text(stmt, 0);
  if (str) {
    SAFE_STRNCPY(session_string, str, sizeof(session_string));
  }
  sqlite3_finalize(stmt);

  if (session_string[0] == '\0') {
    return SET_ERRNO(ERROR_INVALID_STATE, "Session string is empty");
  }

  // Begin transaction
  char *err_msg = NULL;
  rc = sqlite3_exec(db, database_queries[DATABASE_QUERY_BeginTransaction].sql,
                    NULL, NULL, &err_msg);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    log_error("Failed to begin transaction: %s", err_msg ? err_msg : "unknown");
    sqlite3_free(err_msg);
    return SET_ERRNO(ERROR_CONFIG, "Failed to begin transaction");
  }

  // Delete participant
  const char *del_sql = database_queries[DATABASE_QUERY_DeleteParticipant].sql;
  rc = ascii_otel_sqlite_prepare(db, del_sql, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare participant delete: %s",
                     sqlite3_errmsg(db));
  }

  if ((sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":participant_id"),
                         participant_id, 16, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_text(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_string"),
                         session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }
  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  sqlite3_finalize(stmt);

  if (rc != SQLITE_DONE) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    return SET_ERRNO(ERROR_CONFIG, "Failed to delete participant: %s",
                     sqlite3_errmsg(db));
  }

  int changes = sqlite3_changes(db);
  if (changes == 0) {
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    return SET_ERRNO(ERROR_INVALID_STATE, "Participant not in session");
  }

  uint64_t now = database_get_current_time_ms();

  // Decrement participant count and update last activity
  const char *update_sql =
      database_queries[DATABASE_QUERY_DecrementParticipants].sql;
  rc = ascii_otel_sqlite_prepare(db, update_sql, &stmt);
  if (rc == SQLITE_OK) {
    if ((sqlite3_bind_int64(
             stmt, sqlite3_bind_parameter_index(stmt, ":last_activity_at"),
             (sqlite3_int64)now) != SQLITE_OK) ||
        (sqlite3_bind_text(
             stmt, sqlite3_bind_parameter_index(stmt, ":session_string"),
             session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
      sqlite3_finalize(stmt);
      sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                   NULL, NULL, NULL);
      return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
    }
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
  }

  // Check if session is now empty and delete if so
  const char *check_sql =
      database_queries[DATABASE_QUERY_GetParticipantCount].sql;
  rc = ascii_otel_sqlite_prepare(db, check_sql, &stmt);
  if (rc == SQLITE_OK) {
    if ((sqlite3_bind_text(
             stmt, sqlite3_bind_parameter_index(stmt, ":session_string"),
             session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
      sqlite3_finalize(stmt);
      sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                   NULL, NULL, NULL);
      return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
    }
    if (sqlite3_step(stmt) == SQLITE_ROW) {
      int count = sqlite3_column_int(stmt, 0);

      if (count <= 0) {
        log_info("Session %s has no participants, deleting", session_string);
        sqlite3_finalize(stmt);

        // Delete empty session
        const char *del_session_sql =
            database_queries[DATABASE_QUERY_DeleteSession].sql;
        rc = ascii_otel_sqlite_prepare(db, del_session_sql, &stmt);
        if (rc == SQLITE_OK) {
          if ((sqlite3_bind_text(
                   stmt, sqlite3_bind_parameter_index(stmt, ":session_string"),
                   session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
            sqlite3_finalize(stmt);
            sqlite3_exec(
                db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                NULL, NULL, NULL);
            return SET_ERRNO(ERROR_CONFIG,
                             "Failed to bind SQLite query parameters");
          }
          sqlite3_step(stmt);
          sqlite3_finalize(stmt);
        }
        stmt = NULL;
      } else {
        log_info("Participant left session %s (participants=%d remaining)",
                 session_string, count);
      }
    }
    if (stmt) {
      sqlite3_finalize(stmt);
    }
  }

  // Commit transaction
  rc = sqlite3_exec(db, database_queries[DATABASE_QUERY_CommitTransaction].sql,
                    NULL, NULL, &err_msg);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    log_error("Failed to commit transaction: %s",
              err_msg ? err_msg : "unknown");
    sqlite3_free(err_msg);
    sqlite3_exec(db, database_queries[DATABASE_QUERY_RollbackTransaction].sql,
                 NULL, NULL, NULL);
    return SET_ERRNO(ERROR_CONFIG, "Failed to commit transaction");
  }

  return ASCIICHAT_OK;
}

session_entry_t *
database_session_find_by_id(sqlite3 *db,
                            const uint8_t session_id[SESSION_ID_SIZE]) {
  if (!db || !session_id) {
    return NULL;
  }

  const char *sql = database_queries[DATABASE_QUERY_GetSessionById].sql;

  sqlite3_stmt *stmt = NULL;
  if (ascii_otel_sqlite_prepare(db, sql, &stmt) != SQLITE_OK) {
    return NULL;
  }

  if ((sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_id"),
                         session_id, 16, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    log_error("Failed to bind SQLite query parameters");
    return NULL;
  }

  session_entry_t *session = NULL;
  if (sqlite3_step(stmt) == SQLITE_ROW) {
    session = load_session_from_row(stmt);
    if (session) {
      load_session_participants(db, session);
    }
  }

  sqlite3_finalize(stmt);
  return session;
}

session_entry_t *database_session_find_by_string(sqlite3 *db,
                                                 const char *session_string) {
  if (!db || !session_string) {
    return NULL;
  }

  const char *sql = database_queries[DATABASE_QUERY_GetSessionByString].sql;

  sqlite3_stmt *stmt = NULL;
  if (ascii_otel_sqlite_prepare(db, sql, &stmt) != SQLITE_OK) {
    return NULL;
  }

  if ((sqlite3_bind_text(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_string"),
                         session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    log_error("Failed to bind SQLite query parameters");
    return NULL;
  }

  session_entry_t *session = NULL;
  if (sqlite3_step(stmt) == SQLITE_ROW) {
    session = load_session_from_row(stmt);
    if (session) {
      load_session_participants(db, session);
    }
  }

  sqlite3_finalize(stmt);
  return session;
}

void database_session_cleanup_expired(sqlite3 *db) {
  ASCII_OTEL_SCOPE(DATABASE_SESSION_CLEANUP_EXPIRED);
  if (!db) {
    return;
  }

  uint64_t now = database_get_current_time_ms();
  // 3 hours in milliseconds
  uint64_t inactivity_threshold = 3ULL * SEC_PER_HOUR * MS_PER_SEC_INT;
  uint64_t cutoff_time = now - inactivity_threshold;

  // Log sessions about to be deleted
  const char *log_sql =
      database_queries[DATABASE_QUERY_FindExpiredSessions].sql;
  sqlite3_stmt *stmt = NULL;
  if (ascii_otel_sqlite_prepare(db, log_sql, &stmt) == SQLITE_OK) {
    if ((sqlite3_bind_int64(stmt,
                            sqlite3_bind_parameter_index(stmt, ":cutoff_time"),
                            (sqlite3_int64)cutoff_time) != SQLITE_OK)) {
      sqlite3_finalize(stmt);
      log_error("Failed to bind SQLite query parameters");
      return;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      const char *session_string = (const char *)sqlite3_column_text(stmt, 0);
      uint64_t last_activity = (uint64_t)sqlite3_column_int64(stmt, 1);
      uint64_t inactive_ms = now - last_activity;
      uint64_t inactive_hours = inactive_ms / (SEC_PER_HOUR * MS_PER_SEC_INT);
      log_info("Session %s inactive for %lu hours, deleting",
               session_string ? session_string : "<unknown>", inactive_hours);
    }
    sqlite3_finalize(stmt);
  }

  // Delete inactive sessions (CASCADE deletes participants)
  const char *del_sql =
      database_queries[DATABASE_QUERY_DeleteExpiredSessions].sql;
  if (ascii_otel_sqlite_prepare(db, del_sql, &stmt) == SQLITE_OK) {
    if ((sqlite3_bind_int64(stmt,
                            sqlite3_bind_parameter_index(stmt, ":cutoff_time"),
                            (sqlite3_int64)cutoff_time) != SQLITE_OK)) {
      sqlite3_finalize(stmt);
      log_error("Failed to bind SQLite query parameters");
      return;
    }
    sqlite3_step(stmt);
    int deleted = sqlite3_changes(db);
    sqlite3_finalize(stmt);

    if (deleted > 0) {
      stats_counter_add(stats_runtime_scope(),
                        STATS_COUNTER_SESSION_EXPIRATIONS, (uint64_t)deleted);
      log_info("Cleaned up %d inactive sessions (>3 hours)", deleted);
    }
  }
}

asciichat_error_t database_session_update_host(
    sqlite3 *db, const uint8_t session_id[SESSION_ID_SIZE],
    const uint8_t host_participant_id[SESSION_ID_SIZE],
    const char *host_address, uint16_t host_port, uint8_t connection_type) {
  ASCII_OTEL_SCOPE(DATABASE_SESSION_UPDATE_HOST);
  if (!db || !session_id || !host_participant_id) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "db, session_id, or host_participant_id is NULL");
  }

  bool migrating = database_session_is_migration_ready(db, session_id, 0);
  uint64_t now = database_get_current_time_ms();

  const char *sql = database_queries[DATABASE_QUERY_UpdateHost].sql;

  sqlite3_stmt *stmt = NULL;
  int rc = ascii_otel_sqlite_prepare(db, sql, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare host update: %s",
                     sqlite3_errmsg(db));
  }

  if ((sqlite3_bind_blob(
           stmt, sqlite3_bind_parameter_index(stmt, ":host_participant_id"),
           host_participant_id, 16, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_text(
           stmt, sqlite3_bind_parameter_index(stmt, ":host_address"),
           host_address ? host_address : "", -1, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_int(stmt, sqlite3_bind_parameter_index(stmt, ":host_port"),
                        host_port) != SQLITE_OK) ||
      (sqlite3_bind_int(
           stmt, sqlite3_bind_parameter_index(stmt, ":host_connection_type"),
           connection_type) != SQLITE_OK) ||
      (sqlite3_bind_int64(
           stmt, sqlite3_bind_parameter_index(stmt, ":last_activity_at"),
           (sqlite3_int64)now) != SQLITE_OK) ||
      (sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_id"),
                         session_id, 16, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  sqlite3_finalize(stmt);

  if (rc != SQLITE_DONE) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to update host: %s",
                     sqlite3_errmsg(db));
  }

  int changes = sqlite3_changes(db);
  if (changes == 0) {
    return SET_ERRNO(ERROR_INVALID_STATE, "Session not found for host update");
  }

  log_info(
      "Session host updated: participant=%02x%02x..., address=%s:%u, type=%d",
      host_participant_id[0], host_participant_id[1],
      host_address ? host_address : "(none)", host_port, connection_type);

  if (migrating)
    stats_counter_add(stats_runtime_scope(), STATS_COUNTER_HOST_MIGRATIONS, 1);
  return ASCIICHAT_OK;
}

asciichat_error_t
database_session_clear_host(sqlite3 *db,
                            const uint8_t session_id[SESSION_ID_SIZE]) {
  ASCII_OTEL_SCOPE(DATABASE_SESSION_CLEAR_HOST);
  if (!db || !session_id) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "db or session_id is NULL");
  }

  const char *sql = database_queries[DATABASE_QUERY_ClearHost].sql;

  sqlite3_stmt *stmt = NULL;
  int rc = ascii_otel_sqlite_prepare(db, sql, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare host clear: %s",
                     sqlite3_errmsg(db));
  }

  if ((sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_id"),
                         session_id, 16, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  sqlite3_finalize(stmt);

  if (rc != SQLITE_DONE) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to clear host: %s",
                     sqlite3_errmsg(db));
  }

  int changes = sqlite3_changes(db);
  if (changes == 0) {
    return SET_ERRNO(ERROR_INVALID_STATE, "Session not found for host clear");
  }

  log_info("Session host cleared (session=%02x%02x...) - ready for migration",
           session_id[0], session_id[1]);

  return ASCIICHAT_OK;
}

asciichat_error_t
database_session_start_migration(sqlite3 *db,
                                 const uint8_t session_id[SESSION_ID_SIZE]) {
  ASCII_OTEL_SCOPE(DATABASE_SESSION_START_MIGRATION);
  if (!db || !session_id) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "db or session_id is NULL");
  }

  uint64_t now_ns = time_get_realtime_ns();

  const char *sql = database_queries[DATABASE_QUERY_StartMigration].sql;

  sqlite3_stmt *stmt = NULL;
  int rc = ascii_otel_sqlite_prepare(db, sql, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare migration start: %s",
                     sqlite3_errmsg(db));
  }

  if ((sqlite3_bind_int64(
           stmt, sqlite3_bind_parameter_index(stmt, ":migration_start_ns"),
           (sqlite3_int64)now_ns) != SQLITE_OK) ||
      (sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_id"),
                         session_id, 16, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  sqlite3_finalize(stmt);

  if (rc != SQLITE_DONE) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to start migration: %s",
                     sqlite3_errmsg(db));
  }

  int changes = sqlite3_changes(db);
  if (changes == 0) {
    return SET_ERRNO(ERROR_INVALID_STATE,
                     "Session not found for migration start");
  }

  log_info("Session migration started (session=%02x%02x..., start_ns=%" PRIu64
           ")",
           session_id[0], session_id[1], now_ns);

  return ASCIICHAT_OK;
}

bool database_session_is_migration_ready(
    sqlite3 *db, const uint8_t session_id[SESSION_ID_SIZE],
    uint64_t migration_window_ms) {
  ASCII_OTEL_SCOPE(DATABASE_MIGRATION_READY);
  if (!db || !session_id) {
    return false;
  }

  uint64_t now_ns = time_get_realtime_ns();
  const char *sql = database_queries[DATABASE_QUERY_GetMigrationState].sql;

  sqlite3_stmt *stmt = NULL;
  if (ascii_otel_sqlite_prepare(db, sql, &stmt) != SQLITE_OK) {
    return false;
  }

  if ((sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_id"),
                         session_id, 16, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    log_error("Failed to bind SQLite query parameters");
    return false;
  }

  bool ready = false;
  if (sqlite3_step(stmt) == SQLITE_ROW) {
    int in_migration = sqlite3_column_int(stmt, 0);
    uint64_t migration_start_ns = (uint64_t)sqlite3_column_int64(stmt, 1);

    if (in_migration) {
      uint64_t elapsed_ns = now_ns - migration_start_ns;
      uint64_t migration_window_ns = migration_window_ms * NS_PER_MS_INT;
      if (elapsed_ns >= migration_window_ns) {
        ready = true;
        log_debug("Migration window complete (session=%02x%02x..., elapsed=%lu "
                  "ns, window=%lu ns)",
                  session_id[0], session_id[1], elapsed_ns,
                  migration_window_ns);
      }
    }
  }

  sqlite3_finalize(stmt);
  return ready;
}

// ============================================================================
// Multi-Key Management Functions
// ============================================================================

asciichat_error_t
database_session_add_key(sqlite3 *db, const char *session_string,
                         const uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE],
                         uint32_t key_version) {
  ASCII_OTEL_SCOPE(DATABASE_ADD_KEY);
  if (!db || !session_string || !identity_pubkey ||
      sodium_is_zero(identity_pubkey, 32)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters for add_key");
  }

  const char *sql = database_queries[DATABASE_QUERY_AddSessionKey].sql;

  sqlite3_stmt *stmt = NULL;
  if (ascii_otel_sqlite_prepare(db, sql, &stmt) != SQLITE_OK) {
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare add_key statement: %s",
                     sqlite3_errmsg(db));
  }

  if ((sqlite3_bind_text(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_string"),
                         session_string, -1, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":identity_pubkey"),
                         identity_pubkey, 32, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_int(stmt,
                        sqlite3_bind_parameter_index(stmt, ":key_version"),
                        key_version) != SQLITE_OK) ||
      (sqlite3_bind_int64(stmt, sqlite3_bind_parameter_index(stmt, ":added_at"),
                          database_get_current_time_ms()) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  int rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  if (rc != SQLITE_DONE) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to add session key: %s",
                     sqlite3_errmsg(db));
  }

  log_debug("Added key to session %s (version=%u)", session_string,
            key_version);
  return ASCIICHAT_OK;
}

asciichat_error_t database_session_revoke_key(
    sqlite3 *db, const char *session_string,
    const uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE]) {
  ASCII_OTEL_SCOPE(DATABASE_REVOKE_KEY);
  if (!db || !session_string || !identity_pubkey) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters for revoke_key");
  }

  const char *sql = database_queries[DATABASE_QUERY_RevokeSessionKey].sql;

  sqlite3_stmt *stmt = NULL;
  if (ascii_otel_sqlite_prepare(db, sql, &stmt) != SQLITE_OK) {
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare revoke_key statement: %s",
                     sqlite3_errmsg(db));
  }

  if ((sqlite3_bind_text(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_string"),
                         session_string, -1, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":identity_pubkey"),
                         identity_pubkey, 32, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  int rc = sqlite3_step(stmt);
  sqlite3_finalize(stmt);

  if (rc != SQLITE_DONE) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to revoke session key: %s",
                     sqlite3_errmsg(db));
  }

  log_debug("Revoked key from session %s", session_string);
  return ASCIICHAT_OK;
}

bool database_session_verify_key(
    sqlite3 *db, const char *session_string,
    const uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE]) {
  ASCII_OTEL_SCOPE(DATABASE_VERIFY_KEY);
  if (!db || !session_string || !identity_pubkey) {
    return false;
  }

  const char *sql = database_queries[DATABASE_QUERY_VerifySessionKey].sql;

  sqlite3_stmt *stmt = NULL;
  if (ascii_otel_sqlite_prepare(db, sql, &stmt) != SQLITE_OK) {
    return false;
  }

  if ((sqlite3_bind_text(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_string"),
                         session_string, -1, SQLITE_STATIC) != SQLITE_OK) ||
      (sqlite3_bind_blob(stmt,
                         sqlite3_bind_parameter_index(stmt, ":identity_pubkey"),
                         identity_pubkey, 32, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    log_error("Failed to bind SQLite query parameters");
    return false;
  }

  bool valid = (sqlite3_step(stmt) == SQLITE_ROW);
  sqlite3_finalize(stmt);

  return valid;
}

asciichat_error_t database_session_get_keys(sqlite3 *db,
                                            const char *session_string,
                                            uint8_t (*keys_out)[32],
                                            size_t max_keys,
                                            size_t *count_out) {
  ASCII_OTEL_SCOPE(DATABASE_GET_KEYS);
  if (!db || !session_string || !keys_out || !count_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters for get_keys");
  }

  const char *sql = database_queries[DATABASE_QUERY_GetSessionKeys].sql;

  sqlite3_stmt *stmt = NULL;
  if (ascii_otel_sqlite_prepare(db, sql, &stmt) != SQLITE_OK) {
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare get_keys statement: %s",
                     sqlite3_errmsg(db));
  }

  if ((sqlite3_bind_text(stmt,
                         sqlite3_bind_parameter_index(stmt, ":session_string"),
                         session_string, -1, SQLITE_STATIC) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  size_t count = 0;
  while (sqlite3_step(stmt) == SQLITE_ROW && count < max_keys) {
    const void *blob = sqlite3_column_blob(stmt, 0);
    if (blob && sqlite3_column_bytes(stmt, 0) == 32) {
      memcpy(keys_out[count], blob, ED25519_PUBLIC_KEY_SIZE);
      count++;
    }
  }

  sqlite3_finalize(stmt);
  *count_out = count;

  log_debug("Retrieved %zu keys for session %s", count, session_string);
  return ASCIICHAT_OK;
}

// ============================================================================
// Statistics Queries
// ============================================================================

asciichat_error_t database_stats_session_count(sqlite3 *db,
                                               int64_t *count_out) {
  ASCII_OTEL_SCOPE(DATABASE_SESSION_COUNT);
  if (!db || !count_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "db or count_out is NULL");
  }

  const char *query = database_queries[DATABASE_QUERY_CountSessions].sql;
  sqlite3_stmt *stmt;
  int rc = ascii_otel_sqlite_prepare(db, query, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare statement: %s",
                     sqlite3_errmsg(db));
  }

  time_t now = time(NULL);
  if ((sqlite3_bind_int64(stmt, sqlite3_bind_parameter_index(stmt, ":now"),
                          (sqlite3_int64)now) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }

  int64_t count = 0;
  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  if (rc == SQLITE_ROW) {
    count = sqlite3_column_int64(stmt, 0);
  } else if (rc != SQLITE_DONE) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to execute query: %s",
                     sqlite3_errmsg(db));
  }

  sqlite3_finalize(stmt);
  *count_out = count;

  log_debug("Active session count: %lld", (long long)count);
  return ASCIICHAT_OK;
}

asciichat_error_t database_stats_unique_clients(sqlite3 *db,
                                                int64_t *count_out) {
  ASCII_OTEL_SCOPE(DATABASE_UNIQUE_CLIENTS);
  if (!db || !count_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "db or count_out is NULL");
  }

  const char *query = database_queries[DATABASE_QUERY_CountUniqueClients].sql;
  sqlite3_stmt *stmt;
  int rc = ascii_otel_sqlite_prepare(db, query, &stmt);
  if (rc != SQLITE_OK) {
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      ascii_otel_metric(ASCII_OTEL_METRIC_DB_BUSY, 1);
    return SET_ERRNO(ERROR_CONFIG, "Failed to prepare statement: %s",
                     sqlite3_errmsg(db));
  }

  int64_t count = 0;
  rc = sqlite3_step(stmt);
  if (rc == SQLITE_DONE && !sqlite3_stmt_readonly(stmt))
    ascii_otel_metric(ASCII_OTEL_METRIC_DB_ROWS, sqlite3_changes(db));
  if (rc == SQLITE_ROW) {
    count = sqlite3_column_int64(stmt, 0);
  } else if (rc != SQLITE_DONE) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to execute query: %s",
                     sqlite3_errmsg(db));
  }

  sqlite3_finalize(stmt);
  *count_out = count;

  log_debug("Unique clients count: %lld", (long long)count);
  return ASCIICHAT_OK;
}

asciichat_error_t database_stats_snapshot(sqlite3 *db,
                                          database_session_stats_t *rows,
                                          size_t capacity, size_t *row_count,
                                          uint64_t *sessions,
                                          uint64_t *participants) {
  ASCII_OTEL_SCOPE(DATABASE_STATS_SNAPSHOT);
  if (!db || (!rows && capacity) || !row_count || !sessions || !participants)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid database stats snapshot");
  *row_count = 0;
  *sessions = *participants = 0;
  sqlite3_stmt *stmt = NULL;
  const char *sql = database_queries[DATABASE_QUERY_GetStatsSnapshot].sql;
  if (ascii_otel_sqlite_prepare(db, sql, &stmt) != SQLITE_OK)
    return SET_ERRNO(ERROR_CONFIG, "Cannot query active session statistics");
  if ((sqlite3_bind_int64(stmt, sqlite3_bind_parameter_index(stmt, ":now"),
                          (sqlite3_int64)(time_get_realtime_ns() /
                                          NS_PER_MS_INT)) != SQLITE_OK)) {
    sqlite3_finalize(stmt);
    return SET_ERRNO(ERROR_CONFIG, "Failed to bind SQLite query parameters");
  }
  int result;
  while ((result = sqlite3_step(stmt)) == SQLITE_ROW) {
    (*sessions)++;
    int count = sqlite3_column_int(stmt, 1);
    if (count > 0)
      *participants += (uint64_t)count;
    if (*row_count < capacity) {
      database_session_stats_t *row = &rows[(*row_count)++];
      snprintf(row->session_string, sizeof(row->session_string), "%s",
               (const char *)sqlite3_column_text(stmt, 0));
      row->participants = count > 0 ? (uint32_t)count : 0;
      row->host_ready = sqlite3_column_int(stmt, 2) != 0;
      row->migrating = sqlite3_column_int(stmt, 3) != 0;
    }
  }
  sqlite3_finalize(stmt);
  if (result != SQLITE_DONE)
    return SET_ERRNO(ERROR_CONFIG, "Active session statistics query failed");
  stats_gauge_set(stats_runtime_scope(), STATS_GAUGE_SESSIONS_ACTIVE,
                  *sessions);
  stats_gauge_set(stats_runtime_scope(), STATS_GAUGE_PARTICIPANTS_ACTIVE,
                  *participants);
  return ASCIICHAT_OK;
}

asciichat_error_t
database_session_transport_set(sqlite3 *db,
                               const uint8_t session_id[SESSION_ID_SIZE],
                               const void *metadata, size_t length) {
  if (!db || !session_id || !metadata || length < 10 || length > 521)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid discovery transport metadata");
  sqlite3_stmt *statement = NULL;
  int rc = ascii_otel_sqlite_prepare(
      db, database_queries[DATABASE_QUERY_SetSessionTransports].sql,
      &statement);
  if (rc == SQLITE_OK)
    rc = sqlite3_bind_blob(
        statement, sqlite3_bind_parameter_index(statement, ":session_id"),
        session_id, SESSION_ID_SIZE, SQLITE_TRANSIENT);
  if (rc == SQLITE_OK)
    rc = sqlite3_bind_blob(statement,
                           sqlite3_bind_parameter_index(statement, ":metadata"),
                           metadata, (int)length, SQLITE_TRANSIENT);
  if (rc == SQLITE_OK)
    rc = sqlite3_step(statement);
  sqlite3_finalize(statement);
  return rc == SQLITE_DONE
             ? ASCIICHAT_OK
             : SET_ERRNO(ERROR_CONFIG,
                         "Cannot store discovery transport metadata");
}

asciichat_error_t database_session_transport_get(
    sqlite3 *db, const uint8_t session_id[SESSION_ID_SIZE], void *metadata,
    size_t capacity, size_t *length) {
  if (!db || !session_id || !metadata || !length)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid discovery transport metadata output");
  *length = 0;
  sqlite3_stmt *statement = NULL;
  int rc = ascii_otel_sqlite_prepare(
      db, database_queries[DATABASE_QUERY_GetSessionTransports].sql,
      &statement);
  if (rc == SQLITE_OK)
    rc = sqlite3_bind_blob(
        statement, sqlite3_bind_parameter_index(statement, ":session_id"),
        session_id, SESSION_ID_SIZE, SQLITE_TRANSIENT);
  if (rc == SQLITE_OK)
    rc = sqlite3_step(statement);
  asciichat_error_t result = ASCIICHAT_OK;
  if (rc == SQLITE_ROW) {
    int bytes = sqlite3_column_bytes(statement, 0);
    if (bytes < 10 || (size_t)bytes > capacity)
      result = SET_ERRNO(ERROR_NETWORK_SIZE,
                         "Invalid stored discovery transport metadata size");
    else {
      memcpy(metadata, sqlite3_column_blob(statement, 0), (size_t)bytes);
      *length = (size_t)bytes;
    }
  } else if (rc != SQLITE_DONE) {
    result =
        SET_ERRNO(ERROR_CONFIG, "Cannot read discovery transport metadata");
  }
  sqlite3_finalize(statement);
  return result;
}

/* The authority check belongs to the signaling layer holding handoff_mutex.
 * Persist endpoint and transport ownership together so failure cannot leave a
 * successor paired with the previous host's transport advertisements. */
asciichat_error_t database_session_update_host_with_transport(
    sqlite3 *db, const uint8_t session[SESSION_ID_SIZE],
    const uint8_t host[SESSION_ID_SIZE], const char *address, uint16_t port,
    uint8_t type, const void *metadata, size_t length) {
  if (!db || !session || !host || (!metadata && length) ||
      (length && (length < 10 || length > 521)))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid host transport update");
  // Savepoints belong to the shared connection, so exclude other client
  // threads until this entire refresh has committed or rolled back.
  sqlite3_mutex *mutex = sqlite3_db_mutex(db);
  sqlite3_mutex_enter(mutex);
  if (sqlite3_exec(
          db, database_queries[DATABASE_QUERY_BeginHostTransportRefresh].sql,
          NULL, NULL, NULL) != SQLITE_OK) {
    sqlite3_mutex_leave(mutex);
    return SET_ERRNO(ERROR_CONFIG, "Cannot begin host transport update");
  }
  asciichat_error_t result =
      database_session_update_host(db, session, host, address, port, type);
  if (result == ASCIICHAT_OK && length)
    result = database_session_transport_set(db, session, metadata, length);
  if (result == ASCIICHAT_OK && length) {
    sqlite3_stmt *statement = NULL;
    int rc = ascii_otel_sqlite_prepare(
        db, database_queries[DATABASE_QUERY_SetSessionTransportHost].sql,
        &statement);
    if (rc == SQLITE_OK)
      rc = sqlite3_bind_blob(
          statement, sqlite3_bind_parameter_index(statement, ":session_id"),
          session, SESSION_ID_SIZE, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK)
      rc = sqlite3_bind_blob(
          statement, sqlite3_bind_parameter_index(statement, ":host_id"), host,
          SESSION_ID_SIZE, SQLITE_TRANSIENT);
    if (rc == SQLITE_OK)
      rc = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (rc != SQLITE_DONE)
      result =
          SET_ERRNO(ERROR_CONFIG, "Cannot bind transports to the new host");
  }
  if (result == ASCIICHAT_OK &&
      sqlite3_exec(
          db, database_queries[DATABASE_QUERY_CommitHostTransportRefresh].sql,
          NULL, NULL, NULL) != SQLITE_OK)
    result = SET_ERRNO(ERROR_CONFIG, "Cannot commit host transport update");
  if (result != ASCIICHAT_OK) {
    sqlite3_exec(
        db, database_queries[DATABASE_QUERY_RollbackHostTransportRefresh].sql,
        NULL, NULL, NULL);
    sqlite3_exec(
        db, database_queries[DATABASE_QUERY_CommitHostTransportRefresh].sql,
        NULL, NULL, NULL);
  }
  sqlite3_mutex_leave(mutex);
  return result;
}

/** @} */
