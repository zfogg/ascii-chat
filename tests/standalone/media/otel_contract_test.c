/** Exercise the real application adapter with an in-process Gotel host. */
#include "../../../lib/discovery/queries.h"
#include <ascii-chat/discovery/database.h>
#include <ascii-chat/network/rate_limit/rate_limit.h>
#include <ascii-chat/otel.h>
#include <gotel/testing.h>
#include <libplatform/filesystem.h>
#include <libplatform/system.h>

extern void ascii_otel_test_set_host(gotel_host_t *value);
extern unsigned ascii_otel_test_reader_count(void);
extern gotel_scope_t *ascii_otel_test_command_scope(void);
static const gotel_operation_t operations[] = {
#define ASCII_OTEL_OPERATION(id, name, realtime) {name, realtime},
#include <ascii-chat/otel_operations.def>
#undef ASCII_OTEL_OPERATION
};
static const double metric_bounds[] = {
    .0001, .001, .005, .01, .025, .05,  .1,   .25,   .5,    1,      2,
    5,     10,   50,   100, 500,  1000, 5000, 10000, 50000, 100000, 1000000};
static const gotel_metric_t metrics[] = {
#define ASCII_OTEL_METRIC(id, name, type, unit)                                \
  {name, unit, OTLP_METRIC_##type, metric_bounds,                              \
   sizeof(metric_bounds) / sizeof(metric_bounds[0])},
#include <ascii-chat/otel_metrics.def>
#undef ASCII_OTEL_METRIC
};

#ifndef CHECK
#define CHECK(value)                                                           \
  do {                                                                         \
    if (!(value))                                                              \
      FATAL(ERROR_ASSERTION_FAILED, "%s", #value);                             \
  } while (0)
#endif

static gotel_test_capture_t *capture;
static const char *metrics_endpoint;

/* Fixture storage in exporter records and retained protobuf bytes. */
enum {
  OTEL_CONTRACT_EXPORT_QUEUE_CAPACITY = 1024,
  OTEL_CONTRACT_CAPTURE_MAX_BYTES = 8 * 1024 * 1024,
};

static void report_export(void *context, const otlp_event_t *event) {
  (void)context;
  fprintf(stderr, "OTLP test event %d, status %d\n", (int)event->code,
          event->http_status);
}

static gotel_host_t *start(double rate) {
  gotel_options_t options = {0};
  options.exporter.service_name = "ascii-chat-contract";
  options.exporter.endpoint =
      metrics_endpoint ? metrics_endpoint : "http://127.0.0.1:1";
  options.protocol = metrics_endpoint ? "grpc" : NULL;
  options.exporter.queue_capacity = OTEL_CONTRACT_EXPORT_QUEUE_CAPACITY;
  options.signals =
      metrics_endpoint ? GOTEL_METRICS : GOTEL_TRACES | GOTEL_METRICS;
  options.operations = operations;
  options.operation_count = ASCII_OTEL_OPERATION_COUNT;
  options.metrics = metrics;
  options.metric_count = ASCII_OTEL_METRIC_COUNT;
  options.realtime_sample_rate = rate;
  options.realtime_max_per_second = 100;
  options.monotonic_ns = gotel_test_monotonic_ns;
  options.realtime_ns = gotel_test_realtime_ns;
  gotel_test_clock_set(UINT64_C(1000000000), UINT64_C(1700000000000000000));
  gotel_host_t *result = NULL;
  if (metrics_endpoint) {
    options.exporter.flush_timeout_ms = 5000;
    options.exporter_event = report_export;
    CHECK(gotel_create(&options, &result) == OTLP_OK);
  } else {
    CHECK(gotel_test_create(&options, &result) == OTLP_OK);
  }
  if (capture)
    CHECK(gotel_test_capture_attach(result, capture) == OTLP_OK);
  ascii_otel_test_set_host(result);
  return result;
}

static void finish(gotel_host_t *h) {
  CHECK(ascii_otel_test_reader_count() == 0);
  CHECK(gotel_drain(h) == OTLP_OK);
  ascii_otel_test_set_host(NULL);
  gotel_destroy(h);
}

static void bounded_sampling(void) {
  gotel_host_t *h = start(0);
  gotel_scope_t *command_scope = ascii_otel_test_command_scope();
  gotel_begin(h, command_scope, ASCII_OTEL_CLI, NULL);
  ascii_otel_scope_t operation = {0}, child = {0};
  ascii_otel_scope_begin(&operation, ASCII_OTEL_HTTP);
  CHECK(operation.scope.context.sampled);
  CHECK(memcmp(operation.scope.context.trace_id,
               command_scope->context.trace_id, 16) != 0);
  ascii_otel_scope_begin(&child, ASCII_OTEL_FFMPEG_VIDEO_DECODE);
  CHECK(child.scope.context.sampled);
  CHECK(memcmp(child.scope.context.trace_id, operation.scope.context.trace_id,
               16) == 0);
  CHECK(memcmp(child.scope.parent_span_id, operation.scope.context.span_id,
               8) == 0);
  ascii_otel_scope_end(&child);
  ascii_otel_scope_end(&operation);

  ascii_otel_scope_begin(&operation, ASCII_OTEL_SESSION_ATTEMPT);
  ascii_otel_scope_begin(&child, ASCII_OTEL_FFMPEG_VIDEO_DECODE);
  CHECK(!child.scope.context.sampled);
  CHECK(child.scope.span == NULL);
  ascii_otel_scope_end(&child);
  ascii_otel_scope_end(&operation);

  gotel_context_t transferred = {
      .valid = true, .sampled = true, .realtime = true};
  memset(transferred.trace_id, 11, sizeof(transferred.trace_id));
  memset(transferred.span_id, 22, sizeof(transferred.span_id));
  ascii_otel_scope_parent(&child, ASCII_OTEL_H265_ENCODE, &transferred);
  CHECK(child.scope.context.sampled);
  CHECK(memcmp(child.scope.context.trace_id, transferred.trace_id, 16) == 0);
  CHECK(memcmp(child.scope.parent_span_id, transferred.span_id, 8) == 0);
  ascii_otel_scope_end(&child);
  CHECK(memcmp(gotel_current_context().span_id, command_scope->context.span_id,
               8) == 0);
  gotel_end(command_scope);
  finish(h);
}

static void dropped_errors(void) {
  gotel_host_t *h = start(0);
  ascii_otel_scope_t operation = {0}, child = {0};
  ascii_otel_scope_begin(&operation, ASCII_OTEL_NETWORK_PACKET_DISPATCH);
  CHECK(!operation.scope.context.sampled);
  ascii_otel_scope_begin(&child, ASCII_OTEL_FFMPEG_VIDEO_DECODE);
  CHECK(!child.scope.context.sampled);
  ascii_otel_scope_end(&child);
  ascii_otel_error_code(ERROR_NETWORK_INCOMPLETE, "incomplete fixture");
  ascii_otel_error_code(ERROR_SIGNAL_INTERRUPT, "cancelled fixture");
  ascii_otel_error_code(ERROR_CRYPTO_AUTH, "authentication fixture");
  ascii_otel_frame_rejected("fixture", "invalid dimensions", 12, 0, 0,
                            ERROR_NETWORK_PROTOCOL);
  CHECK(!operation.scope.context.sampled);
  CHECK(operation.scope.span == NULL);
  ascii_otel_scope_end(&operation);
  otlp_exporter_stats_t stats = {0};
  CHECK(gotel_stats(h, &stats) == OTLP_OK);
  CHECK(stats.emitted == 2);
  finish(h);
}

static void sqlite_prepare_contract(void) {
  gotel_host_t *h = start(1);
  sqlite3 *db = NULL;
  CHECK(sqlite3_open(":memory:", &db) == SQLITE_OK);
  const gotel_query_t queries[] = {
      {"BoundValue", "SELECT ?"},
      {"Malformed", "SELECT 'fixture-secret"},
      {"LiteralValue", "SELECT 17, 'fixture-literal-secret'"}};
  ascii_otel_sqlite(db, queries, 3);
  sqlite3_stmt *statement = NULL;
  CHECK(ascii_otel_sqlite_prepare(db, queries[0].sql, &statement) == SQLITE_OK);
  otlp_exporter_stats_t stats = {0};
  CHECK((gotel_stats(h, &stats) == OTLP_OK && stats.emitted == 0));
  CHECK(sqlite3_bind_text(statement, 1, "fixture-bound-secret", -1,
                          SQLITE_STATIC) == SQLITE_OK);
  CHECK(sqlite3_step(statement) == SQLITE_ROW);
  CHECK(strcmp((const char *)sqlite3_column_text(statement, 0),
               "fixture-bound-secret") == 0);
  CHECK(sqlite3_finalize(statement) == SQLITE_OK);
  CHECK((gotel_stats(h, &stats) == OTLP_OK && stats.emitted == 1));
  CHECK(ascii_otel_sqlite_prepare(db, queries[2].sql, &statement) == SQLITE_OK);
  CHECK(sqlite3_step(statement) == SQLITE_ROW);
  CHECK(sqlite3_column_int(statement, 0) == 17);
  CHECK(strcmp((const char *)sqlite3_column_text(statement, 1),
               "fixture-literal-secret") == 0);
  CHECK(sqlite3_finalize(statement) == SQLITE_OK);
  statement = NULL;
  CHECK(ascii_otel_sqlite_prepare(db, queries[1].sql, &statement) ==
        SQLITE_ERROR);
  CHECK((statement == NULL && sqlite3_errcode(db) == SQLITE_ERROR));
  CHECK((gotel_stats(h, &stats) == OTLP_OK && stats.emitted == 3));
  CHECK(sqlite3_close(db) == SQLITE_OK);
  finish(h);
}

static void retained_budget(void) {
  gotel_host_t *h = start(0);
  ascii_otel_scope_t operation = {0};
  ascii_otel_scope_begin(&operation, ASCII_OTEL_NETWORK_PACKET_DISPATCH);
  for (unsigned i = 0; i < 105; ++i)
    ascii_otel_error_code(ERROR_NETWORK_PROTOCOL, "protocol fixture");
  otlp_exporter_stats_t stats = {0};
  CHECK((gotel_stats(h, &stats) == OTLP_OK && stats.emitted == 100));
  CHECK((!operation.scope.context.sampled && operation.scope.span == NULL));
  CHECK(gotel_test_clock_advance(NS_PER_SEC_INT) == OTLP_OK);
  ascii_otel_error_code(ERROR_NETWORK_PROTOCOL, "protocol fixture");
  CHECK((gotel_stats(h, &stats) == OTLP_OK && stats.emitted == 101));
  ascii_otel_scope_end(&operation);
  finish(h);
}

static void catalog_contract(bool encrypted) {
  char directory[PLATFORM_MAX_PATH_LENGTH];
  char db_path[PLATFORM_MAX_PATH_LENGTH];
  static const char public_test_password[] = "TraceFixture!29ChaCha";
  gotel_host_t *h = start(1);
  sqlite3 *db = NULL;
  // A legacy database may contain a key for a session deleted while foreign
  // keys were disabled. Import must ignore it instead of aborting migration.
  // Keep this setup connection unattached so fixture SQL is not traced.
  CHECK(sqlite3_open(":memory:", &db) == SQLITE_OK);
  CHECK(
      sqlite3_exec(
          db,
          "PRAGMA foreign_keys = ON; "
          "CREATE TABLE sessions (session_string TEXT PRIMARY KEY); "
          "CREATE TABLE session_key_policy (session_string TEXT PRIMARY KEY); "
          "CREATE TABLE session_identity_keys (session_string TEXT REFERENCES "
          "sessions(session_string), "
          "key_type TEXT, identity_pubkey BLOB, key_version INTEGER, added_at "
          "INTEGER, revoked INTEGER); "
          "CREATE TABLE session_keys (session_string TEXT REFERENCES "
          "sessions(session_string), "
          "identity_pubkey BLOB, key_version INTEGER, added_at INTEGER, "
          "revoked INTEGER); "
          "PRAGMA foreign_keys = OFF; "
          "INSERT INTO session_keys VALUES ('missing-session', zeroblob(32), "
          "1, 123, 0); "
          "PRAGMA foreign_keys = ON;",
          NULL, NULL, NULL) == SQLITE_OK);
  CHECK(sqlite3_exec(
            db, database_queries[DATABASE_QUERY_ImportLegacySessionKeys].sql,
            NULL, NULL, NULL) == SQLITE_OK);
  CHECK(sqlite3_close(db) == SQLITE_OK);
  db = NULL;
  if (encrypted) {
    CHECK(platform_mkdtemp(directory, sizeof(directory), "acds-otel") == 0);
    const int length =
        snprintf(db_path, sizeof(db_path), "%s/trace.db", directory);
    CHECK((length > 0 && (size_t)length < sizeof(db_path)));
    CHECK(database_init_encrypted(db_path, public_test_password,
                                  sizeof(public_test_password) - 1,
                                  &db) == ASCIICHAT_OK);
  } else {
    CHECK(database_init(":memory:", &db) == ASCIICHAT_OK);
  }
  CHECK(db != NULL);
  // This named legacy query cannot prepare against a current database.
  sqlite3_stmt *legacy_statement = NULL;
  CHECK(ascii_otel_sqlite_prepare(
            db, database_queries[DATABASE_QUERY_ImportLegacySessionKeys].sql,
            &legacy_statement) == SQLITE_ERROR);
  CHECK(legacy_statement == NULL);
  // Opening the real database checks schema/migration names and attachment
  // uniqueness. Every prepared application query must compile in that schema.
  for (size_t i = 0; i < sizeof(database_queries) / sizeof(database_queries[0]);
       ++i) {
    if (i == DATABASE_QUERY_ImportLegacySessionKeys)
      continue; // The legacy table intentionally does not exist in a new DB.
    sqlite3_stmt *statement = NULL;
    CHECK(ascii_otel_sqlite_prepare(db, database_queries[i].sql, &statement) ==
          SQLITE_OK);
    CHECK(statement != NULL);
    for (int parameter = 1;
         parameter <= sqlite3_bind_parameter_count(statement); ++parameter) {
      const char *name = sqlite3_bind_parameter_name(statement, parameter);
      CHECK((name != NULL && name[0] == ':'));
      int index = sqlite3_bind_parameter_index(statement, name);
      CHECK(index == parameter);
      CHECK(sqlite3_bind_null(statement, index) == SQLITE_OK);
    }
    CHECK(sqlite3_finalize(statement) == SQLITE_OK);
  }
  CHECK(database_queries[DATABASE_QUERY_LookupSessionString].access ==
        DATABASE_READ);
  CHECK(database_queries[DATABASE_QUERY_LookupSessionString].rows ==
        DATABASE_ZERO_OR_ONE);
  sqlite3_stmt *named = NULL;
  CHECK(ascii_otel_sqlite_prepare(
            db, database_queries[DATABASE_QUERY_LookupSessionString].sql,
            &named) == SQLITE_OK);
  int session_id_index = sqlite3_bind_parameter_index(named, ":session_id");
  CHECK(session_id_index > 0);
  CHECK(sqlite3_bind_null(named, session_id_index) == SQLITE_OK);
  CHECK(sqlite3_step(named) == SQLITE_DONE);
  CHECK(sqlite3_finalize(named) == SQLITE_OK);

  // Exercise the named bindings through the actual session lifecycle.
  acip_session_create_t request = {0};
  request.max_participants = 4;
  request.capabilities = 3;
  acds_config_t config = {0};
  acip_session_created_t created = {0};
  CHECK(database_session_create(db, &request, &config, &created) ==
        ASCIICHAT_OK);
  acip_session_join_t join = {0};
  join.session_string_len = created.session_string_len;
  memcpy(join.session_string, created.session_string,
         created.session_string_len);
  acip_session_joined_t joined = {0};
  CHECK(database_session_join(db, &join, &config, &joined) == ASCIICHAT_OK);
  CHECK(joined.success);
  // A bind that exceeds SQLite's length limit must fail before changing the
  // row.
  char oversized[8192];
  memset(oversized, 'x', sizeof(oversized) - 1);
  oversized[sizeof(oversized) - 1] = '\0';
  int previous_limit = sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 4096);
  sqlite3_stmt *oversized_stmt = NULL;
  CHECK(ascii_otel_sqlite_prepare(
            db, database_queries[DATABASE_QUERY_UpdateHost].sql,
            &oversized_stmt) == SQLITE_OK);
  CHECK(sqlite3_bind_text(
            oversized_stmt,
            sqlite3_bind_parameter_index(oversized_stmt, ":host_address"),
            oversized, -1, SQLITE_STATIC) == SQLITE_TOOBIG);
  CHECK(sqlite3_finalize(oversized_stmt) == SQLITE_OK);
  CHECK(database_session_update_host(db, joined.session_id,
                                     joined.participant_id, oversized, 1234,
                                     1) != ASCIICHAT_OK);
  sqlite3_limit(db, SQLITE_LIMIT_LENGTH, previous_limit);
  session_entry_t *session = database_session_find_by_id(db, joined.session_id);
  CHECK((session != NULL && !session->host_established));
  session_entry_destroy(session);
  CHECK(database_session_leave(db, joined.session_id, joined.participant_id) ==
        ASCIICHAT_OK);

  rate_limiter_t *limiter = rate_limiter_create_sqlite(NULL);
  CHECK(limiter != NULL);
  rate_limiter_set_sqlite_db(limiter, db);
  rate_limit_config_t limit = {.max_events = 1, .window_secs = 60};
  bool allowed = false;
  previous_limit = sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 4096);
  CHECK(rate_limiter_record(limiter, oversized, RATE_EVENT_SESSION_CREATE) !=
        ASCIICHAT_OK);
  CHECK(rate_limiter_check(limiter, oversized, RATE_EVENT_SESSION_CREATE,
                           &limit, &allowed) != ASCIICHAT_OK);
  sqlite3_limit(db, SQLITE_LIMIT_LENGTH, previous_limit);
  CHECK(rate_limiter_check(limiter, "192.0.2.44", RATE_EVENT_SESSION_CREATE,
                           &limit, &allowed) == ASCIICHAT_OK);
  CHECK(allowed);
  CHECK(rate_limiter_record(limiter, "192.0.2.44", RATE_EVENT_SESSION_CREATE) ==
        ASCIICHAT_OK);
  CHECK(rate_limiter_check(limiter, "192.0.2.44", RATE_EVENT_SESSION_CREATE,
                           &limit, &allowed) == ASCIICHAT_OK);
  CHECK(!allowed);
  CHECK(rate_limiter_check(limiter, "192.0.2.45", RATE_EVENT_SESSION_CREATE,
                           &limit, &allowed) == ASCIICHAT_OK);
  CHECK(allowed);
  CHECK(rate_limiter_prune(limiter, 3600) == ASCIICHAT_OK);
  rate_limiter_destroy(limiter);
  database_close(db);
  if (encrypted)
    CHECK(platform_rmdir_recursive(directory) == 0);
  finish(h);
}

int main(int argc, char **argv) {
  if (argc >= 3 && strcmp(argv[1], "--metrics") == 0) {
    CHECK((argc == 3 || (argc == 4 && strcmp(argv[3], "--encrypted") == 0)));
    log_init(NULL, LOG_ERROR, false, false);
    CHECK(platform_init() == ASCIICHAT_OK);
    metrics_endpoint = argv[2];
    catalog_contract(argc == 4);
    platform_destroy();
    return 0;
  }
  CHECK((argc >= 1 && argc <= 3));
  const bool encrypted = argc == 3 && strcmp(argv[2], "--encrypted") == 0;
  CHECK((argc != 3 || encrypted));
  log_init(NULL, LOG_ERROR, false, false);
  if (argc >= 2) {
    capture = gotel_test_capture_create(OTEL_CONTRACT_CAPTURE_MAX_BYTES);
    CHECK(capture != NULL);
  }
  bounded_sampling();
  dropped_errors();
  retained_budget();
  sqlite_prepare_contract();
  catalog_contract(encrypted);
  if (capture) {
    const uint8_t *data = NULL;
    size_t bytes = 0;
    CHECK((gotel_test_capture_read(capture, &data, &bytes) == OTLP_OK &&
           bytes > 0));
    FILE *output = NULL;
#ifdef _WIN32
    CHECK(fopen_s(&output, argv[1], "wb") == 0);
#else
    output = fopen(argv[1], "wb");
#endif
    CHECK(output != NULL);
    CHECK(fwrite(data, 1, bytes, output) == bytes);
    CHECK(fclose(output) == 0);
    gotel_test_capture_destroy(capture);
  }
  return 0;
}
