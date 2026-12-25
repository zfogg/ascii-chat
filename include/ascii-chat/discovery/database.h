/**
 * @weakgroup acds_database
 * @{
 */

#pragma once

/**
 * @file
 * @ingroup acds_database
 * @brief 💾 SQLite-based session management for discovery service
 * @internal
 *
 * SQLite is the single source of truth for all session data.
 * All session operations (create, lookup, join, leave) go directly
 * to the database. WAL mode provides concurrent read access.
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define DISCOVERY_DATABASE_SESSION_STRING_BUFFER_SIZE 64

#include <ascii-chat/api.h>
#include <ascii-chat/crypto/sizes.h>
#include <sqlite3.h>
#include <stdbool.h>
#include <stdint.h>
// NOTE: Use explicit path to avoid Windows include resolution picking up
// options/common.h
#include "../common.h"
#include "../discovery/session.h"
#include "../network/acip/acds.h"
#include "discovery-service/main.h"

#ifdef __cplusplus
extern "C" {
#endif

asciichat_error_t
database_session_transport_set(sqlite3 *db,
                               const uint8_t session_id[SESSION_ID_SIZE],
                               const void *metadata, size_t length);
ASCIICHAT_API asciichat_error_t database_session_transport_get(
    sqlite3 *db, const uint8_t session_id[SESSION_ID_SIZE], void *metadata,
    size_t capacity, size_t *length);

/**
 * @brief Discovery database handle (sqlite3 wrapper)
 */
typedef sqlite3 discovery_database_t;

// ============================================================================
// Database Lifecycle
// ============================================================================

/**
 * @brief Initialize an explicitly unencrypted database and create schema
 *
 * @param db_path Path to SQLite database file
 * @param db Output database handle
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t database_init(const char *db_path,
                                              sqlite3 **db);

/** Open an encrypted persistent database using the exact UTF-8 password bytes.
 */
ASCIICHAT_API asciichat_error_t database_init_encrypted(const char *db_path,
                                                        const char *password,
                                                        size_t password_size,
                                                        sqlite3 **db);

/** Convert an offline plaintext or legacy ChaCha20 database and retain a
 * protected backup. */
ASCIICHAT_API asciichat_error_t database_migrate(const char *db_path,
                                                 const char *password,
                                                 size_t password_size);

/**
 * @brief Close database
 *
 * @param db Database handle to close
 */
ASCIICHAT_API void database_close(sqlite3 *db);

// ============================================================================
// Session Operations (SQLite as single source of truth)
// ============================================================================

/**
 * @brief Create new session
 *
 * @param db Database handle
 * @param req Session creation request
 * @param config ACDS server configuration
 * @param resp Session creation response (output)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t database_session_create(sqlite3 *db,
                                          const acip_session_create_t *req,
                                          const acds_config_t *config,
                                          acip_session_created_t *resp);

/** Create an explicit Ed25519 key set atomically. More than one key opts into
 * allowlisted joins; count=1 preserves the legacy admission policy. The caller
 * must verify each create proof before calling this persistence API. */
asciichat_error_t database_session_create_keys(
    sqlite3 *db, const acip_session_create_t *req, const uint8_t (*keys)[32],
    size_t count, const acds_config_t *config, acip_session_created_t *resp);

/** Persist advertised transports in the same transaction as the session and key
 * set. */
ASCIICHAT_API asciichat_error_t database_session_create_keys_with_transport(
    sqlite3 *db, const acip_session_create_t *req, const uint8_t (*keys)[32],
    size_t count, const acds_config_t *config, acip_session_created_t *resp,
    const void *metadata, size_t metadata_length);

/**
 * @brief Lookup session by string
 *
 * @param db Database handle
 * @param session_string Session string to look up
 * @param config ACDS server configuration (for policy flags)
 * @param resp Session info response (output)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t
database_session_lookup(sqlite3 *db, const char *session_string,
                        const acds_config_t *config, acip_session_info_t *resp);

/**
 * @brief Join existing session
 *
 * @param db Database handle
 * @param req Join request
 * @param config ACDS server configuration (for TURN credentials)
 * @param resp Join response (output)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t
database_session_join(sqlite3 *db, const acip_session_join_t *req,
                      const acds_config_t *config, acip_session_joined_t *resp);

/**
 * @brief Leave session
 *
 * @param db Database handle
 * @param session_id Session UUID
 * @param participant_id Participant UUID
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t
database_session_leave(sqlite3 *db, const uint8_t session_id[SESSION_ID_SIZE],
                       const uint8_t participant_id[SESSION_ID_SIZE]);

/**
 * @brief Find session by session_id
 *
 * Allocates and returns a session_entry_t. Caller must free with
 * session_entry_destroy().
 *
 * @param db Database handle
 * @param session_id Session UUID to find
 * @return Allocated session entry (caller owns), or NULL if not found
 */
ASCIICHAT_API session_entry_t *
database_session_find_by_id(sqlite3 *db,
                            const uint8_t session_id[SESSION_ID_SIZE]);

/**
 * @brief Find session by session_string
 *
 * Allocates and returns a session_entry_t. Caller must free with
 * session_entry_destroy().
 *
 * @param db Database handle
 * @param session_string Session string to find
 * @return Allocated session entry (caller owns), or NULL if not found
 */
session_entry_t *database_session_find_by_string(sqlite3 *db,
                                                 const char *session_string);

/**
 * @brief Clean up inactive sessions
 *
 * Removes sessions that have been inactive for more than 3 hours.
 * Inactivity is measured by last_activity_at (updated on join/leave/host
 * updates). Called periodically by background cleanup thread.
 *
 * @param db Database handle
 */
ASCIICHAT_API void database_session_cleanup_expired(sqlite3 *db);

/**
 * @brief Update session host (discovery mode)
 *
 * Called when a participant announces they are hosting. Updates the
 * session's host fields so new joiners know where to connect.
 *
 * @param db Database handle
 * @param session_id Session UUID
 * @param host_participant_id Host's participant UUID
 * @param host_address Host's reachable address
 * @param host_port Host's port
 * @param connection_type How to reach host (ACIP_CONNECTION_TYPE_*)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t database_session_update_host(
    sqlite3 *db, const uint8_t session_id[SESSION_ID_SIZE],
    const uint8_t host_participant_id[SESSION_ID_SIZE],
    const char *host_address, uint16_t host_port, uint8_t connection_type);

/**
 * @brief Clear session host (discovery mode - host migration)
 *
 * Called when the current host disconnects or fails. Clears host fields
 * so remaining participants can negotiate a new host.
 *
 * @param db Database handle
 * @param session_id Session UUID
 * @return ASCIICHAT_OK on success, error code otherwise
 */
ASCIICHAT_API asciichat_error_t database_session_clear_host(
    sqlite3 *db, const uint8_t session_id[SESSION_ID_SIZE]);

/**
 * @brief Start host migration (discovery mode)
 *
 * Called when the current host disconnects. Marks session as in_migration
 * and starts a collection window for HOST_LOST candidates.
 *
 * @param db Database handle
 * @param session_id Session UUID
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t
database_session_start_migration(sqlite3 *db,
                                 const uint8_t session_id[SESSION_ID_SIZE]);

/**
 * @brief Check if migration window has completed
 *
 * Called periodically to check if migration collection window timeout has
 * expired. Returns the session if migration is ready for host election.
 *
 * @param db Database handle
 * @param session_id Session UUID
 * @param migration_window_ms Collection window duration in milliseconds
 * @return true if collection window has completed, false otherwise
 */
bool database_session_is_migration_ready(
    sqlite3 *db, const uint8_t session_id[SESSION_ID_SIZE],
    uint64_t migration_window_ms);

// ============================================================================
// Multi-Key Management (for session key rotation and multiple identities)
// ============================================================================

/**
 * @brief Add a key to a session
 *
 * @param db Database handle
 * @param session_string Session string
 * @param identity_pubkey Ed25519 public key (32 bytes)
 * @param key_version Key version for tracking rotation
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t
database_session_add_key(sqlite3 *db, const char *session_string,
                         const uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE],
                         uint32_t key_version);

/**
 * @brief Revoke a key from a session
 *
 * @param db Database handle
 * @param session_string Session string
 * @param identity_pubkey Ed25519 public key to revoke (32 bytes)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t database_session_revoke_key(
    sqlite3 *db, const char *session_string,
    const uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Check if a key is valid for a session (exists and not revoked)
 *
 * @param db Database handle
 * @param session_string Session string
 * @param identity_pubkey Ed25519 public key to check (32 bytes)
 * @return true if key is valid, false otherwise
 */
bool database_session_verify_key(
    sqlite3 *db, const char *session_string,
    const uint8_t identity_pubkey[ED25519_PUBLIC_KEY_SIZE]);

/**
 * @brief Get all active keys for a session
 *
 * @param db Database handle
 * @param session_string Session string
 * @param keys_out Output array for keys (caller must provide buffer)
 * @param max_keys Maximum number of keys to retrieve
 * @param count_out Output: number of keys retrieved
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t database_session_get_keys(sqlite3 *db,
                                            const char *session_string,
                                            uint8_t (*keys_out)[32],
                                            size_t max_keys, size_t *count_out);

// ============================================================================
// Statistics Queries
// ============================================================================

/**
 * @brief Get total number of active sessions
 *
 * @param db Database handle
 * @param count_out Output: number of active sessions
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t database_stats_session_count(sqlite3 *db, int64_t *count_out);

/**
 * @brief Get total number of unique clients/participants
 *
 * @param db Database handle
 * @param count_out Output: number of unique participants
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t database_stats_unique_clients(sqlite3 *db,
                                                int64_t *count_out);

/** Active-session snapshot for statistics; rows are copied and truncated to
 * capacity. */
/**
 * @brief The useful part of database session stats is in `participants`,
 * `host_ready`, `migrating`: together they describe what is pending, who owns
 * it, and how much data is valid. Keep the object with its parent operation and
 * use the parent cleanup path.
 */
typedef struct {
  char session_string[DISCOVERY_DATABASE_SESSION_STRING_BUFFER_SIZE];
  uint32_t participants;
  bool host_ready;
  bool migrating;
} database_session_stats_t;
ASCIICHAT_API asciichat_error_t database_stats_snapshot(
    sqlite3 *db, database_session_stats_t *rows, size_t capacity,
    size_t *row_count, uint64_t *sessions, uint64_t *participants);

ASCIICHAT_API asciichat_error_t database_session_update_host_with_transport(
    sqlite3 *db, const uint8_t session[SESSION_ID_SIZE],
    const uint8_t host[SESSION_ID_SIZE], const char *address, uint16_t port,
    uint8_t type, const void *metadata, size_t length);

#ifdef __cplusplus
}
#endif

/** @} */
