#include <ascii-chat/discovery/database.h>
#include <ascii-chat/network/rate_limit/rate_limit.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <libplatform/filesystem.h>
#include <sqlite3mc_amalgamation.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>

namespace fs = std::filesystem;
namespace {
constexpr std::string_view password = "FixtureOnly!7ChaCha";
constexpr std::string_view wrong_password = "WrongFixture!7ChaCha";
using Database = std::unique_ptr<sqlite3, decltype(&database_close)>;

struct Scratch {
  fs::path path;

  Scratch() {
    char name[PLATFORM_MAX_PATH_LENGTH];
    REQUIRE(platform_mkdtemp(name, sizeof(name), "acds-encryption") == 0);
    path = fs::u8path(name);
  }

  ~Scratch() {
    std::error_code error;
    fs::remove_all(path, error);
  }

  fs::path fixture(const char *name) const {
    const auto source = fs::path(ASCIICHAT_DISCOVERY_FIXTURES) / name;
    const auto target = path / name;
    REQUIRE(fs::copy_file(source, target));
    return target;
  }
};

std::string utf8_path(const fs::path &path) {
  const auto bytes = path.u8string();
  return std::string(bytes.begin(), bytes.end());
}

Database open_encrypted(const fs::path &path, std::string_view key = password) {
  sqlite3 *db = nullptr;
  REQUIRE(database_init_encrypted(utf8_path(path).c_str(), key.data(),
                                  key.size(), &db) == ASCIICHAT_OK);
  return Database(db, database_close);
}

void check_rejected(const fs::path &path, std::string_view key) {
  sqlite3 *db = nullptr;
  CHECK(database_init_encrypted(utf8_path(path).c_str(), key.data(), key.size(),
                                &db) != ASCIICHAT_OK);
  REQUIRE(db == nullptr);
  CLEAR_ERRNO_ALL();
}

std::string file_data(const fs::path &path) {
  std::ifstream input(path, std::ios::binary);
  REQUIRE(input.is_open());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

void write_file_data(const fs::path &path, std::string_view bytes) {
  const auto name = utf8_path(path);
  std::unique_ptr<FILE, decltype(&fclose)> file(
      platform_fopen("discovery fixture mutation", name.c_str(), "wb"), fclose);
  REQUIRE(file);
  REQUIRE(fwrite(bytes.data(), 1, bytes.size(), file.get()) == bytes.size());
  REQUIRE(fflush(file.get()) == 0);
}

void exec(sqlite3 *db, const char *sql) {
  REQUIRE(sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK);
}

std::string scalar(sqlite3 *db, const char *sql) {
  sqlite3_stmt *stmt = nullptr;
  REQUIRE(sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK);
  std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> guard(
      stmt, sqlite3_finalize);
  REQUIRE(sqlite3_step(stmt) == SQLITE_ROW);
  return reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
}

void verify_contents(sqlite3 *db) {
  CHECK(scalar(db, "SELECT count(*) FROM sessions") == "2");
  CHECK(scalar(db, "SELECT password_hash FROM sessions WHERE "
                   "session_string='fixture-storage-canary'") ==
        "fixture-password-hash");
  CHECK(scalar(db, "SELECT hex(participant_id) FROM participants") ==
        "03030303030303030303030303030303");
  CHECK(scalar(db, "SELECT ip_address FROM rate_events") == "192.0.2.15");
  CHECK(scalar(db, "SELECT revoked FROM session_keys") == "1");
  CHECK(
      scalar(db,
             "SELECT revoked FROM session_identity_keys WHERE key_version=7") ==
      "1");
  CHECK(scalar(db, "SELECT restricted FROM session_key_policy WHERE "
                   "session_string='fixture-policy-marker'") == "1");
  CHECK(scalar(db, "SELECT hex(metadata) FROM session_transports") ==
        "7472616E73706F72742D63616E617279");
  CHECK(scalar(db, "SELECT count(*) FROM session_transport_hosts") == "1");
  CHECK(scalar(db,
               "SELECT count(*) FROM sqlite_schema WHERE name LIKE 'idx_%'") ==
        "4");
  CHECK(scalar(db, "PRAGMA foreign_keys") == "1");
}

} // namespace

TEST_CASE("The SQLite rate limiter keeps events across encrypted and plaintext "
          "reopens",
          "[unit][discovery][sqlite]") {
  const bool encrypted = GENERATE(false, true);
  Scratch scratch;
  const auto path = scratch.path / "rate-limit.db";

  auto reopen = [&]() {
    if (encrypted)
      return open_encrypted(path);
    sqlite3 *db = nullptr;
    REQUIRE(database_init(utf8_path(path).c_str(), &db) == ASCIICHAT_OK);
    return Database(db, database_close);
  };
  const rate_limit_config_t limit = {1, 3600};
  constexpr auto address = "192.0.2.19";
  constexpr auto event = RATE_EVENT_SESSION_CREATE;
  using Limiter =
      std::unique_ptr<rate_limiter_t, decltype(&rate_limiter_destroy)>;
  {
    auto db = reopen();
    Limiter limiter(rate_limiter_create_sqlite(nullptr), rate_limiter_destroy);
    REQUIRE(limiter);
    rate_limiter_set_sqlite_db(limiter.get(), db.get());
    bool allowed = false;
    REQUIRE(rate_limiter_check(limiter.get(), address, event, &limit,
                               &allowed) == ASCIICHAT_OK);
    CHECK(allowed);
    REQUIRE(rate_limiter_record(limiter.get(), address, event) == ASCIICHAT_OK);
  }
  auto db = reopen();
  Limiter limiter(rate_limiter_create_sqlite(nullptr), rate_limiter_destroy);
  REQUIRE(limiter);
  rate_limiter_set_sqlite_db(limiter.get(), db.get());
  bool allowed = true;
  REQUIRE(rate_limiter_check(limiter.get(), address, event, &limit, &allowed) ==
          ASCIICHAT_OK);
  CHECK_FALSE(allowed);
  CHECK(file_data(path).starts_with(
            std::string_view("SQLite format 3\0", 16)) == !encrypted);
}

TEST_CASE("Encrypted discovery fixture requires the exact password and "
          "preserves schema",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  auto path = scratch.fixture("xchacha20-encrypted.db");
  auto before = file_data(path);
  check_rejected(path, {});
  check_rejected(path, wrong_password);
  CHECK((file_data(path) == before));
  CHECK_FALSE(fs::exists(path.string() + "-wal"));
  {
    auto db = open_encrypted(path);
    verify_contents(db.get());
    CHECK(scalar(db.get(), "PRAGMA journal_mode") == "wal");
    sqlite3_stmt *stmt = nullptr;
    REQUIRE(sqlite3_prepare_v2(
                db.get(),
                "SELECT password_hash FROM sessions WHERE session_string=:name",
                -1, &stmt, nullptr) == SQLITE_OK);
    CHECK(sqlite3_bind_text(stmt, sqlite3_bind_parameter_index(stmt, ":name"),
                            "fixture-storage-canary", -1,
                            SQLITE_STATIC) == SQLITE_OK);
    REQUIRE(sqlite3_step(stmt) == SQLITE_ROW);
    CHECK(std::string(reinterpret_cast<const char *>(
              sqlite3_column_text(stmt, 0))) == "fixture-password-hash");
    REQUIRE(sqlite3_finalize(stmt) == SQLITE_OK);
    exec(db.get(), "UPDATE sessions SET host_established=0 WHERE "
                   "session_string='fixture-storage-canary'");
    CHECK(scalar(db.get(), "SELECT count(*) FROM session_transports") == "0");
    CHECK(scalar(db.get(), "SELECT count(*) FROM session_transport_hosts") ==
          "0");
    CHECK(sqlite3_exec(
              db.get(),
              "INSERT INTO participants VALUES (X'ff','missing',X'ff',0)",
              nullptr, nullptr, nullptr) == SQLITE_CONSTRAINT);
  }
  auto reopened = open_encrypted(path);
  CHECK(scalar(reopened.get(), "SELECT count(*) FROM session_transports") ==
        "0");
}

TEST_CASE("Offline discovery migration upgrades ChaCha20 without a plaintext "
          "recovery copy",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  const auto path = scratch.fixture("legacy-encrypted.db");
  const auto name = utf8_path(path);
  const auto before = file_data(path);
  const auto directory = fs::path(path.string() + ".migration");

  check_rejected(path, password);
  CHECK(database_migrate(name.c_str(), wrong_password.data(),
                         wrong_password.size()) != ASCIICHAT_OK);
  CHECK(file_data(path) == before);
  CHECK_FALSE(fs::exists(directory));
  CLEAR_ERRNO_ALL();

  REQUIRE(database_migrate(name.c_str(), password.data(), password.size()) ==
          ASCIICHAT_OK);
  REQUIRE(fs::exists(directory / "chacha20.db"));
  CHECK_FALSE(fs::exists(directory / "plaintext.db"));
  const auto backup_data = file_data(directory / "chacha20.db");
  CHECK_FALSE(
      backup_data.starts_with(std::string_view("SQLite format 3\0", 16)));
  CHECK(backup_data.find("fixture-storage-canary") == std::string::npos);
  CHECK(file_data(path).find("fixture-storage-canary") == std::string::npos);
  verify_contents(open_encrypted(path).get());

  sqlite3 *raw = nullptr;
  const auto recovery = utf8_path(directory / "chacha20.db");
  REQUIRE(sqlite3_open_v2(recovery.c_str(), &raw, SQLITE_OPEN_READONLY,
                          nullptr) == SQLITE_OK);
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> backup(raw, sqlite3_close);
  const int cipher = sqlite3mc_cipher_index("chacha20");
  REQUIRE(sqlite3mc_config(raw, "cipher", cipher) == cipher);
  REQUIRE(sqlite3_key(raw, password.data(),
                      static_cast<int>(password.size())) == SQLITE_OK);
  CHECK(scalar(raw, "PRAGMA integrity_check") == "ok");
  CHECK(scalar(raw, "SELECT count(*) FROM sessions") == "2");
  CHECK(scalar(raw, "SELECT hex(metadata) FROM session_transports") ==
        "7472616E73706F72742D63616E617279");
}

TEST_CASE("Offline discovery migration copies all records and leaves a "
          "plaintext recovery copy",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  auto path = scratch.fixture("legacy-plaintext.db");
  check_rejected(path, password);
  auto name = utf8_path(path);
  {
    sqlite3 *plain = nullptr;
    REQUIRE(database_init(name.c_str(), &plain) == ASCIICHAT_OK);
    Database db(plain, database_close);
    verify_contents(db.get());
    exec(db.get(), "BEGIN IMMEDIATE; INSERT INTO rate_events "
                   "VALUES(11,'192.0.2.11','blocked',123)");
    CHECK(database_migrate(name.c_str(), password.data(), password.size()) !=
          ASCIICHAT_OK);
    CLEAR_ERRNO_ALL();
    exec(db.get(), "ROLLBACK");
  }
  const auto before = file_data(path);
  const auto migration = fs::u8path(name + ".migration");
  REQUIRE(fs::create_directory(migration));
  CHECK(database_migrate(name.c_str(), password.data(), password.size()) !=
        ASCIICHAT_OK);
  CLEAR_ERRNO_ALL();
  CHECK(file_data(path).substr(0, 16) == before.substr(0, 16));
  REQUIRE(fs::remove(migration));
  REQUIRE(database_migrate(name.c_str(), password.data(), password.size()) ==
          ASCIICHAT_OK);
  CHECK(file_data(path).find("fixture-storage-canary") == std::string::npos);
  CHECK(file_data(migration / "plaintext.db").find("fixture-storage-canary") !=
        std::string::npos);
  {
    auto db = open_encrypted(path);
    verify_contents(db.get());
  }
  CHECK(database_migrate(name.c_str(), wrong_password.data(),
                         wrong_password.size()) != ASCIICHAT_OK);
  CLEAR_ERRNO_ALL();
  verify_contents(open_encrypted(path).get());
}

TEST_CASE("Offline migration refuses ambiguous SQLite sidecars",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  auto path = scratch.fixture("legacy-plaintext.db");
  auto name = utf8_path(path);
  auto plaintext = file_data(path);
  auto stale_wal = fs::u8path(name + "-wal");
  std::ofstream(stale_wal, std::ios::binary) << "unexpected SQLite WAL";
  CHECK(database_migrate(name.c_str(), password.data(), password.size()) !=
        ASCIICHAT_OK);
  CLEAR_ERRNO_ALL();
  CHECK(fs::exists(stale_wal));
  CHECK((file_data(path) == plaintext));
}

#ifndef _WIN32
TEST_CASE("Discovery database paths accept symlinked parents and reject "
          "symlinked files",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  const auto target = scratch.path / "target";
  REQUIRE(fs::create_directory(target));
  const auto alias = scratch.path / "alias";
  fs::create_directory_symlink(target, alias);
  {
    auto db = open_encrypted(alias / "new.db");
    CHECK(scalar(db.get(), "PRAGMA journal_mode") == "wal");
  }
  const auto encrypted_link = target / "encrypted-link.db";
  fs::create_symlink(target / "new.db", encrypted_link);
  check_rejected(encrypted_link, password);
  const auto original = scratch.fixture("legacy-plaintext.db");
  const auto plain = target / "migrate.db";
  REQUIRE(fs::copy_file(original, plain));
  const auto symlink = target / "symlink.db";
  fs::create_symlink(plain, symlink);
  check_rejected(symlink, password);
  CHECK(database_migrate(utf8_path(symlink).c_str(), password.data(),
                         password.size()) != ASCIICHAT_OK);
  CLEAR_ERRNO_ALL();
  CHECK(file_data(plain) == file_data(original));
  const auto aliased = alias / "migrate.db";
  REQUIRE(database_migrate(utf8_path(aliased).c_str(), password.data(),
                           password.size()) == ASCIICHAT_OK);
  auto db = open_encrypted(aliased);
  verify_contents(db.get());
}
#endif

TEST_CASE("Offline migration checkpoints a committed plaintext WAL",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  const auto path = scratch.fixture("legacy-plaintext.db");
  const auto name = utf8_path(path);
  sqlite3 *raw = nullptr;
  REQUIRE(sqlite3_open_v2(name.c_str(), &raw, SQLITE_OPEN_READWRITE, nullptr) ==
          SQLITE_OK);
  Database plain(raw, database_close);
  REQUIRE(sqlite3_db_config(plain.get(), SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1,
                            nullptr) == SQLITE_OK);
  exec(plain.get(), "PRAGMA journal_mode=WAL; INSERT INTO rate_events "
                    "VALUES(11,'192.0.2.11','wal-commit',123)");
  plain.reset();
  REQUIRE(fs::exists(fs::u8path(name + "-wal")));
  REQUIRE(database_migrate(name.c_str(), password.data(), password.size()) ==
          ASCIICHAT_OK);
  CHECK(scalar(open_encrypted(path).get(),
               "SELECT event_type FROM rate_events WHERE id=11") ==
        "wal-commit");
}

TEST_CASE(
    "New encrypted databases keep concurrent WAL and transaction semantics",
    "[unit][discovery][sqlite]") {
  Scratch scratch;
  const auto path = scratch.path / "new.db";
  check_rejected(path, {});
  CHECK_FALSE(fs::exists(path));
  auto writer = open_encrypted(path);
  exec(writer.get(), "CREATE TABLE payload(data TEXT)");
  exec(writer.get(), "BEGIN IMMEDIATE; INSERT INTO payload "
                     "VALUES('rollback-canary'); ROLLBACK");
  auto reader = open_encrypted(path);
  exec(writer.get(),
       "BEGIN IMMEDIATE; INSERT INTO payload VALUES('encrypted-wal-canary')");
  auto read = std::async(std::launch::async, [&] {
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(reader.get(), "SELECT count(*) FROM payload", -1,
                           &stmt, nullptr) != SQLITE_OK)
      return -1;
    const int count =
        sqlite3_step(stmt) == SQLITE_ROW ? sqlite3_column_int(stmt, 0) : -1;
    sqlite3_finalize(stmt);
    return count;
  });
  CHECK(read.get() == 0);
  exec(writer.get(), "COMMIT");
  CHECK(scalar(reader.get(), "SELECT data FROM payload") ==
        "encrypted-wal-canary");
  CHECK(file_data(path.string() + "-wal").find("encrypted-wal-canary") ==
        std::string::npos);
  CHECK(sqlite3_wal_checkpoint_v2(writer.get(), "main",
                                  SQLITE_CHECKPOINT_TRUNCATE, nullptr,
                                  nullptr) == SQLITE_OK);
  reader.reset();
  writer.reset();
  CHECK(file_data(path).find("encrypted-wal-canary") == std::string::npos);
  CHECK(scalar(open_encrypted(path).get(), "SELECT data FROM payload") ==
        "encrypted-wal-canary");

  sqlite3 *raw = nullptr;
  REQUIRE(sqlite3_open_v2(utf8_path(path).c_str(), &raw, SQLITE_OPEN_READONLY,
                          nullptr) == SQLITE_OK);
  Database plain(raw, database_close);
  CHECK(sqlite3_exec(raw, "SELECT name FROM sqlite_schema", nullptr, nullptr,
                     nullptr) == SQLITE_NOTADB);
}

TEST_CASE("Encrypted WAL can be recovered after a close without checkpointing",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  const auto path = scratch.path / "recover.db";
  auto db = open_encrypted(path);
  CHECK(sqlite3_db_config(db.get(), SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1,
                          nullptr) == SQLITE_OK);
  exec(db.get(), "CREATE TABLE recovery(data TEXT); INSERT INTO recovery "
                 "VALUES('recovery-canary')");
  db.reset();
  const auto wal = fs::u8path(utf8_path(path) + "-wal");
  REQUIRE(fs::exists(wal));
  CHECK(file_data(wal).find("recovery-canary") == std::string::npos);
  check_rejected(path, wrong_password);
  CHECK(scalar(open_encrypted(path).get(), "SELECT data FROM recovery") ==
        "recovery-canary");
}

TEST_CASE("Database passwords distinguish Unicode encodings and raw-key syntax",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  const auto path = scratch.path / "unicode.db";
  open_encrypted(path, "Écho!7Password").reset();
  check_rejected(path, "E\xcc\x81"
                       "cho!7Password");
  CHECK(open_encrypted(path, "Écho!7Password") != nullptr);

  const auto raw_path = scratch.path / "raw.db";
  constexpr auto raw_like = "raw:bin:Aa1!2345678901234567890123456789";
  constexpr auto same_raw_key = "raw:Aa1!2345678901234567890123456789";
  open_encrypted(raw_path, raw_like).reset();
  check_rejected(raw_path, same_raw_key);
  CHECK(open_encrypted(raw_path, raw_like) != nullptr);
}

TEST_CASE("Truncated and tampered discovery databases fail closed",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  auto path = scratch.fixture("xchacha20-encrypted.db");
  SECTION("entire file truncated") { fs::resize_file(path, 0); }
  SECTION("first page truncated") { fs::resize_file(path, 200); }
  SECTION("first-page SQLite header metadata modified") {
    auto bytes = file_data(path);
    bytes[21] ^= 1;
    write_file_data(path, bytes);
  }
  SECTION("first-page nonce or tag modified") {
    constexpr size_t page_size = 4096;
    auto bytes = file_data(path);
    const auto offset = GENERATE(page_size - 40, page_size - 1);
    REQUIRE(bytes.size() >= page_size);
    bytes[offset] ^= 1;
    write_file_data(path, bytes);
  }
  SECTION("first page modified") {
    std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
    file.seekg(140);
    char byte = '\0';
    file.get(byte);
    file.seekp(140);
    file.put(static_cast<char>(byte ^ 0x20));
  }
  const auto before = file_data(path);
  check_rejected(path, password);
  CHECK((file_data(path) == before));
}

TEST_CASE("Encrypted discovery pages cannot be moved to another page number",
          "[unit][discovery][sqlite]") {
  Scratch scratch;
  const auto path = scratch.fixture("xchacha20-encrypted.db");
  size_t sessions_page, rate_page, page_size;
  {
    auto db = open_encrypted(path);
    page_size = std::stoul(scalar(db.get(), "PRAGMA page_size"));
    sessions_page = std::stoul(scalar(
        db.get(), "SELECT rootpage FROM sqlite_schema WHERE name='sessions'"));
    rate_page = std::stoul(
        scalar(db.get(),
               "SELECT rootpage FROM sqlite_schema WHERE name='rate_events'"));
  }
  auto bytes = file_data(path);
  REQUIRE(sessions_page > 1);
  REQUIRE(rate_page > 1);
  REQUIRE(sessions_page != rate_page);
  REQUIRE(std::max(sessions_page, rate_page) <= bytes.size() / page_size);
  char *sessions = bytes.data() + (sessions_page - 1) * page_size;
  char *rate = bytes.data() + (rate_page - 1) * page_size;
  std::swap_ranges(sessions, sessions + page_size, rate);
  write_file_data(path, bytes);

  sqlite3 *raw = nullptr;
  const auto name = utf8_path(path);
  REQUIRE(sqlite3_open_v2(name.c_str(), &raw, SQLITE_OPEN_READONLY, nullptr) ==
          SQLITE_OK);
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
  const int cipher = sqlite3mc_cipher_index("xchacha20");
  REQUIRE(sqlite3mc_config(raw, "cipher", cipher) == cipher);
  // Even a caller that disables SQLite3MC's optional HMAC check cannot bypass
  // AEAD.
  REQUIRE(sqlite3mc_config(raw, "hmac_check", 0) == 0);
  REQUIRE(sqlite3_key(raw, password.data(),
                      static_cast<int>(password.size())) == SQLITE_OK);
  CHECK(
      (sqlite3_exec(raw, "SELECT * FROM sessions", nullptr, nullptr, nullptr) &
       0xff) == SQLITE_CORRUPT);
}
