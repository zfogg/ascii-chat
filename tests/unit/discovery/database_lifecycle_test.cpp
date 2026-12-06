#include <ascii-chat/discovery/database.h>
#include <ascii-chat/tests/logging.h>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/system.h>
#include <libplatform/thread.h>
#include <stdatomic.h>
#include <string.h>

static sqlite3 *db;
static acds_config_t config;
static acip_session_created_t session;

struct DatabaseLifecycleFixture {
  DatabaseLifecycleFixture() {
    REQUIRE((database_init(":memory:", &db)) == (ASCIICHAT_OK));
    memset(&config, 0, sizeof(config));
    acip_session_create_t request = {0};
    request.session_type = SESSION_TYPE_DIRECT_TCP;
    request.max_participants = 4;
    request.expose_ip_publicly = true;
    SAFE_STRNCPY(request.server_address, "127.0.0.1",
                 sizeof(request.server_address));
    request.server_port = 27224;
    REQUIRE((database_session_create(db, &request, &config, &session)) ==
            (ASCIICHAT_OK));
  }

  ~DatabaseLifecycleFixture() {
    database_close(db);
    db = NULL;
  }
};
TEST_CASE_METHOD(DatabaseLifecycleFixture,
                 "database_lifecycle/shared_connection_is_serialized",
                 "[database_lifecycle] [unit]") {
  REQUIRE((sqlite3_db_mutex(db)) != nullptr);
}

typedef struct {
  sqlite3 *db;
  const uint8_t *session_id;
  atomic_bool *start;
  bool success;
} concurrent_lookup_t;

static void *concurrent_session_lookup(void *data) {
  concurrent_lookup_t *lookup = static_cast<concurrent_lookup_t *>(data);
  while (!atomic_load(lookup->start))
    platform_sleep_ms(1);
  lookup->success = true;
  for (int i = 0; i < 100; ++i) {
    session_entry_t *entry =
        database_session_find_by_id(lookup->db, lookup->session_id);
    if (!entry) {
      lookup->success = false;
      break;
    }
    session_entry_destroy(entry);
  }
  return NULL;
}

TEST_CASE_METHOD(
    DatabaseLifecycleFixture,
    "database_lifecycle/shared_connection_handles_concurrent_session_lookups",
    "[database_lifecycle] [unit]") {
  enum { WORKERS = 4 };
  atomic_bool start = false;
  concurrent_lookup_t lookups[WORKERS] = {0};
  platform_thread_t threads[WORKERS];
  int created = 0;
  for (int i = 0; i < WORKERS; ++i) {
    lookups[i] = (concurrent_lookup_t){
        .db = db, .session_id = session.session_id, .start = &start};
    if (platform_thread_create(&threads[i], "discovery_lookup",
                               concurrent_session_lookup,
                               &lookups[i]) != ASCIICHAT_OK)
      break;
    ++created;
  }
  atomic_store(&start, true);
  for (int i = 0; i < created; ++i)
    REQUIRE((thread_join(&threads[i], NULL)) == (ASCIICHAT_OK));
  REQUIRE((created) == (WORKERS));
  for (int i = 0; i < WORKERS; ++i)
    REQUIRE(lookups[i].success);
}

TEST_CASE_METHOD(
    DatabaseLifecycleFixture,
    "database_lifecycle/"
    "key_rotation_is_ordered_bounded_and_revocation_cannot_be_undone_by_"
    "readding",
    "[database_lifecycle] [unit]") {
  uint8_t first[32] = {1}, second[32] = {2}, missing[32] = {3},
          keys[3][32] = {{0}};
  const char *name = session.session_string;
  REQUIRE(!(database_session_verify_key(db, name, first)));
  REQUIRE((database_session_add_key(db, name, second, 20)) == (ASCIICHAT_OK));
  REQUIRE((database_session_add_key(db, name, first, 10)) == (ASCIICHAT_OK));
  REQUIRE(database_session_verify_key(db, name, first));
  REQUIRE(!(database_session_verify_key(db, name, missing)));
  size_t count = 99;
  REQUIRE((database_session_get_keys(db, name, keys, 1, &count)) ==
          (ASCIICHAT_OK));
  REQUIRE((count) == (1));
  REQUIRE(std::memcmp((keys[0]), (first), (32)) == 0);
  REQUIRE((database_session_get_keys(db, name, keys, 3, &count)) ==
          (ASCIICHAT_OK));
  REQUIRE((count) == (2));
  REQUIRE(std::memcmp((keys[1]), (second), (32)) == 0);
  REQUIRE((database_session_revoke_key(db, name, first)) == (ASCIICHAT_OK));
  REQUIRE((database_session_add_key(db, name, first, 30)) == (ASCIICHAT_OK));
  REQUIRE(!(database_session_verify_key(db, name, first)));
  REQUIRE((database_session_get_keys(db, name, keys, 3, &count)) ==
          (ASCIICHAT_OK));
  REQUIRE((count) == (1));
  REQUIRE(std::memcmp((keys[0]), (second), (32)) == 0);
  REQUIRE((database_session_get_keys(db, name, keys, 0, &count)) ==
          (ASCIICHAT_OK));
  REQUIRE((count) == (0));
  REQUIRE((database_session_add_key(NULL, name, first, 1)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE(!(database_session_verify_key(NULL, name, first)));
}

TEST_CASE_METHOD(
    DatabaseLifecycleFixture,
    "database_lifecycle/"
    "host_migration_and_inactivity_cleanup_update_the_persisted_session",
    "[database_lifecycle] [unit]") {
  uint8_t host[16] = {42};
  REQUIRE((database_session_update_host(db, session.session_id, host,
                                        "127.0.0.2", 30000, 0)) ==
          (ASCIICHAT_OK));
  session_entry_t *entry = database_session_find_by_id(db, session.session_id);
  REQUIRE((entry) != nullptr);
  REQUIRE(entry->host_established);
  REQUIRE(std::strcmp((entry->host_address), ("127.0.0.2")) == 0);
  REQUIRE((entry->host_port) == (30000));
  session_entry_destroy(entry);
  REQUIRE((database_session_start_migration(db, session.session_id)) ==
          (ASCIICHAT_OK));
  REQUIRE(database_session_is_migration_ready(db, session.session_id, 0));
  REQUIRE((database_session_clear_host(db, session.session_id)) ==
          (ASCIICHAT_OK));
  entry = database_session_find_by_string(db, session.session_string);
  REQUIRE((entry) != nullptr);
  REQUIRE(!(entry->host_established));
  session_entry_destroy(entry);
  database_session_stats_t rows[2];
  size_t count;
  uint64_t sessions, participants;
  REQUIRE((database_stats_snapshot(db, rows, 2, &count, &sessions,
                                   &participants)) == (ASCIICHAT_OK));
  REQUIRE((count) == (1));
  REQUIRE((sessions) == (1));
  REQUIRE(std::strcmp((rows[0].session_string), (session.session_string)) == 0);
  REQUIRE((sqlite3_exec(db, "UPDATE sessions SET last_activity_at = 0", NULL,
                        NULL, NULL)) == (SQLITE_OK));
  database_session_cleanup_expired(db);
  REQUIRE((database_session_find_by_id(db, session.session_id)) == nullptr);
}

TEST_CASE_METHOD(
    DatabaseLifecycleFixture,
    "database_lifecycle/transport_endpoints_are_hidden_after_host_changes",
    "[database_lifecycle] [unit]") {
  uint8_t metadata[10] = {'A', 'C', 'Q', 'T', 1}, output[10],
          new_host[16] = {42};
  size_t length = 0;
  REQUIRE((database_session_transport_set(db, session.session_id, metadata,
                                          sizeof(metadata))) == (ASCIICHAT_OK));
  REQUIRE((database_session_transport_get(db, session.session_id, output,
                                          sizeof(output), &length)) ==
          (ASCIICHAT_OK));
  REQUIRE((length) == (sizeof(metadata)));
  REQUIRE(std::memcmp((output), (metadata), (sizeof(metadata))) == 0);
  REQUIRE((database_session_update_host(db, session.session_id, new_host,
                                        "127.0.0.2", 30000, 0)) ==
          (ASCIICHAT_OK));
  REQUIRE((database_session_transport_get(db, session.session_id, output,
                                          sizeof(output), &length)) ==
          (ASCIICHAT_OK));
  REQUIRE((length) == (0));
}

TEST_CASE_METHOD(
    DatabaseLifecycleFixture,
    "database_lifecycle/transport_storage_failure_rolls_back_session_creation",
    "[database_lifecycle] [unit]") {
  REQUIRE(((sqlite3_exec(db,
                         "CREATE TRIGGER reject_transport BEFORE INSERT ON "
                         "session_transports BEGIN SELECT "
                         "RAISE(FAIL, 'test rejection'); END;",
                         NULL, NULL, NULL))) == (SQLITE_OK));
  acip_session_create_t request = {.session_type = SESSION_TYPE_WEBRTC,
                                   .max_participants = 4};
  uint8_t keys[1][32] = {{0}}, metadata[10] = {'A', 'C', 'Q', 'T', 1};
  acip_session_created_t response;
  REQUIRE((database_session_create_keys_with_transport(
              db, &request, keys, 1, &config, &response, metadata,
              sizeof(metadata))) != (ASCIICHAT_OK));
  REQUIRE((response.session_string[0]) == (0));
  sqlite3_stmt *statement = NULL;
  REQUIRE((sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM sessions", -1,
                              &statement, NULL)) == (SQLITE_OK));
  REQUIRE((sqlite3_step(statement)) == (SQLITE_ROW));
  REQUIRE((sqlite3_column_int(statement, 0)) == (1));
  sqlite3_finalize(statement);
}

TEST_CASE_METHOD(
    DatabaseLifecycleFixture,
    "database_lifecycle/"
    "successor_transports_follow_the_host_and_failed_refresh_rolls_back",
    "[database_lifecycle] [unit]") {
  uint8_t old_metadata[10] = {'A', 'C', 'Q', 'T', 1, 0, 0x75, 0x31, 0, 0};
  uint8_t fresh_metadata[10] = {'A', 'C', 'Q', 'T', 1, 0, 0x75, 0x32, 0, 0};
  uint8_t first[16] = {42}, second[16] = {43}, output[10];
  size_t length = 0;
  REQUIRE((database_session_transport_set(db, session.session_id, old_metadata,
                                          10)) == (ASCIICHAT_OK));
  REQUIRE((database_session_update_host(db, session.session_id, first,
                                        "127.0.0.2", 30000, 0)) ==
          (ASCIICHAT_OK));
  REQUIRE((database_session_transport_get(db, session.session_id, output, 10,
                                          &length)) == (ASCIICHAT_OK));
  REQUIRE((length) == (0));
  REQUIRE(((database_session_update_host_with_transport(
              db, session.session_id, first, "127.0.0.2", 30000, 0,
              fresh_metadata, 10))) == (ASCIICHAT_OK));
  REQUIRE((database_session_transport_get(db, session.session_id, output, 10,
                                          &length)) == (ASCIICHAT_OK));
  REQUIRE((length) == (10));
  REQUIRE(std::memcmp((output), (fresh_metadata), (10)) == 0);
  REQUIRE(((sqlite3_exec(db,
                         "CREATE TRIGGER reject_host_transport BEFORE INSERT "
                         "ON session_transport_hosts "
                         "BEGIN SELECT RAISE(FAIL, 'test rejection'); END;",
                         NULL, NULL, NULL))) == (SQLITE_OK));
  REQUIRE(((database_session_update_host_with_transport(
              db, session.session_id, second, "127.0.0.3", 31000, 0,
              old_metadata, 10))) != (ASCIICHAT_OK));
  session_entry_t *stored = database_session_find_by_id(db, session.session_id);
  REQUIRE((stored) != nullptr);
  REQUIRE(std::memcmp((stored->host_participant_id), (first), (16)) == 0);
  REQUIRE((stored->host_port) == (30000));
  session_entry_destroy(stored);
  REQUIRE((database_session_transport_get(db, session.session_id, output, 10,
                                          &length)) == (ASCIICHAT_OK));
  REQUIRE(std::memcmp((output), (fresh_metadata), (10)) == 0);
  REQUIRE((database_session_start_migration(db, session.session_id)) ==
          (ASCIICHAT_OK));
  REQUIRE((database_session_transport_get(db, session.session_id, output, 10,
                                          &length)) == (ASCIICHAT_OK));
  REQUIRE((length) == (0));
  REQUIRE((database_session_clear_host(db, session.session_id)) ==
          (ASCIICHAT_OK));
  REQUIRE((database_session_transport_get(db, session.session_id, output, 10,
                                          &length)) == (ASCIICHAT_OK));
  REQUIRE((length) == (0));
}

TEST_CASE_METHOD(DatabaseLifecycleFixture,
                 "database_lifecycle/"
                 "clearing_a_failed_host_cannot_republish_its_old_transport",
                 "[database_lifecycle] [unit]") {
  uint8_t metadata[10] = {'A', 'C', 'Q', 'T', 1}, host[16] = {42}, output[10];
  size_t length = 0;
  REQUIRE((database_session_update_host_with_transport(
              db, session.session_id, host, "127.0.0.2", 30000, 0, metadata,
              10)) == (ASCIICHAT_OK));
  REQUIRE((database_session_clear_host(db, session.session_id)) ==
          (ASCIICHAT_OK));
  REQUIRE((database_session_transport_get(db, session.session_id, output, 10,
                                          &length)) == (ASCIICHAT_OK));
  REQUIRE((length) == (0));
  sqlite3_stmt *statement = NULL;
  REQUIRE((sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM session_transports", -1,
                              &statement, NULL)) == (SQLITE_OK));
  REQUIRE((sqlite3_step(statement)) == (SQLITE_ROW));
  REQUIRE((sqlite3_column_int(statement, 0)) == (0));
  sqlite3_finalize(statement);
}

// A failed host refresh must not roll back another caller's successful creation
// on the same connection, even when the two callers repeatedly contend.
enum { CONCURRENT_HOST_REFRESHES = 128 };
typedef struct {
  atomic_bool start;
  bool refresh_ok, creation_ok;
  uint8_t created[CONCURRENT_HOST_REFRESHES][SESSION_ID_SIZE];
} host_refresh_race_t;

static void *concurrent_failed_host_refresh(void *data) {
  host_refresh_race_t *race = static_cast<host_refresh_race_t *>(data);
  while (!atomic_load(&race->start))
    platform_sleep_ms(1);
  race->refresh_ok = true;
  uint8_t host[SESSION_ID_SIZE] = {42};
  uint8_t metadata[10] = {'A', 'C', 'Q', 'T', 1};
  for (int i = 0; i < CONCURRENT_HOST_REFRESHES; ++i) {
    if (database_session_update_host_with_transport(
            db, session.session_id, host, "127.0.0.2", 30000, 0, metadata,
            sizeof(metadata)) == ASCIICHAT_OK) {
      race->refresh_ok = false;
      break;
    }
  }
  return NULL;
}

static void *concurrent_session_creation(void *data) {
  host_refresh_race_t *race = static_cast<host_refresh_race_t *>(data);
  while (!atomic_load(&race->start))
    platform_sleep_ms(1);
  race->creation_ok = true;
  acip_session_create_t request = {.session_type = SESSION_TYPE_WEBRTC,
                                   .max_participants = 4};
  uint8_t keys[1][32] = {{0}};
  for (int i = 0; i < CONCURRENT_HOST_REFRESHES; ++i) {
    acip_session_created_t response;
    if (database_session_create_keys(db, &request, keys, 1, &config,
                                     &response) != ASCIICHAT_OK) {
      race->creation_ok = false;
      break;
    }
    memcpy(race->created[i], response.session_id, SESSION_ID_SIZE);
  }
  return NULL;
}

TEST_CASE_METHOD(DatabaseLifecycleFixture,
                 "database_lifecycle/"
                 "failed_host_refresh_preserves_concurrent_session_creations",
                 "[database_lifecycle] [unit]") {
  REQUIRE(((sqlite3_exec(db,
                         "CREATE TRIGGER reject_host_refresh BEFORE INSERT ON "
                         "session_transport_hosts "
                         "BEGIN SELECT RAISE(FAIL, 'test rejection'); END;",
                         NULL, NULL, NULL))) == (SQLITE_OK));
  host_refresh_race_t race = {0};
  platform_thread_t refresh, creation;
  REQUIRE((platform_thread_create(&refresh, "host_refresh",
                                  concurrent_failed_host_refresh, &race)) ==
          (ASCIICHAT_OK));
  int result = platform_thread_create(&creation, "session_create",
                                      concurrent_session_creation, &race);
  atomic_store(&race.start, true);
  REQUIRE((thread_join(&refresh, NULL)) == (ASCIICHAT_OK));
  if (result == ASCIICHAT_OK)
    REQUIRE((thread_join(&creation, NULL)) == (ASCIICHAT_OK));
  REQUIRE((result) == (ASCIICHAT_OK));
  REQUIRE(race.refresh_ok);
  REQUIRE(race.creation_ok);
  for (int i = 0; i < CONCURRENT_HOST_REFRESHES; ++i) {
    session_entry_t *stored = database_session_find_by_id(db, race.created[i]);
    REQUIRE((stored) != nullptr);
    session_entry_destroy(stored);
  }
}
