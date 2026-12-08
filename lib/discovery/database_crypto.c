#include "database_crypto.h"

#include <ascii-chat/discovery/database.h>
#include <ascii-chat/util/password.h>

#ifdef ASCIICHAT_WITH_SQLITE3MC
#include <sqlite3mc_amalgamation.h>
#include <libplatform/filesystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define DATABASE_OPEN_FLAGS (SQLITE_OPEN_FULLMUTEX | SQLITE_OPEN_NOFOLLOW)

static int configure_cipher(sqlite3 *db) {
  const int cipher = sqlite3mc_cipher_index("chacha20");
  return cipher > 0 &&
                 sqlite3mc_config(db, "cipher", cipher) == cipher &&
                 sqlite3mc_config(db, "hmac_check", 1) == 1 &&
                 sqlite3mc_config_cipher(db, "chacha20", "legacy", 0) == 0 &&
                 sqlite3mc_config_cipher(db, "chacha20", "kdf_iter", 64007) == 64007
             ? SQLITE_OK
             : SQLITE_ERROR;
}

static int open_encrypted(const char *path, const char *password, size_t size,
                          int flags, sqlite3 **db) {
  int result = sqlite3_open_v2(path, db, flags | DATABASE_OPEN_FLAGS, NULL);
  if (result == SQLITE_OK)
    result = configure_cipher(*db);
  if (result == SQLITE_OK)
    result = sqlite3_key(*db, password, (int)size);
  if (result == SQLITE_OK)
    result = sqlite3_exec(*db, "SELECT count(*) FROM main.sqlite_schema", NULL, NULL, NULL);
  if (result != SQLITE_OK) {
    sqlite3_close(*db);
    *db = NULL;
  }
  return result;
}

static int check_database(sqlite3 *db) {
  sqlite3_stmt *statement = NULL;
  int result = sqlite3_prepare_v2(db, "PRAGMA main.integrity_check", -1, &statement, NULL);
  if (result == SQLITE_OK) {
    const char *value = sqlite3_step(statement) == SQLITE_ROW
                            ? (const char *)sqlite3_column_text(statement, 0)
                            : NULL;
    if (!value || strcmp(value, "ok") != 0 || sqlite3_step(statement) != SQLITE_DONE)
      result = SQLITE_CORRUPT;
  }
  sqlite3_finalize(statement);
  if (result != SQLITE_OK)
    return result;
  result = sqlite3_prepare_v2(db, "PRAGMA main.foreign_key_check", -1, &statement, NULL);
  if (result == SQLITE_OK && sqlite3_step(statement) != SQLITE_DONE)
    result = SQLITE_CONSTRAINT_FOREIGNKEY;
  sqlite3_finalize(statement);
  return result;
}

static int copy_database(sqlite3 *source, const char *destination, sqlite3 **copy) {
  int result = sqlite3_open_v2(destination, copy,
      DATABASE_OPEN_FLAGS | SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
  if (result != SQLITE_OK)
    return result;
  sqlite3_backup *backup = sqlite3_backup_init(*copy, "main", source, "main");
  if (!backup)
    return sqlite3_errcode(*copy);
  result = sqlite3_backup_step(backup, -1);
  const int finish = sqlite3_backup_finish(backup);
  return result == SQLITE_DONE ? finish : result;
}

static int lock_plaintext_source(sqlite3 *source) {
  /* Leave WAL only after an exclusive checkpoint. Retain the exclusive
   * lock between transactions while the backup API reads the source. */
  sqlite3_stmt *mode = NULL;
  int result = sqlite3_prepare_v2(source, "PRAGMA journal_mode=DELETE", -1, &mode, NULL);
  if (result == SQLITE_OK) {
    const char *value = sqlite3_step(mode) == SQLITE_ROW
                            ? (const char *)sqlite3_column_text(mode, 0)
                            : NULL;
    if (!value || strcmp(value, "delete") != 0)
      result = SQLITE_BUSY;
  }
  sqlite3_finalize(mode);
  if (result == SQLITE_OK)
    result = sqlite3_exec(source, "PRAGMA locking_mode=EXCLUSIVE; BEGIN EXCLUSIVE; COMMIT", NULL, NULL, NULL);
  return result == SQLITE_OK ? check_database(source) : result;
}

static bool create_migration_directory(const char *directory) {
#ifdef _WIN32
  wchar_t wide[PLATFORM_MAX_PATH_LENGTH];
  PSECURITY_DESCRIPTOR descriptor = NULL;
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, directory, -1,
                          wide, PLATFORM_MAX_PATH_LENGTH) ||
      !ConvertStringSecurityDescriptorToSecurityDescriptorW(
          L"D:P(A;OICI;FA;;;OW)(A;OICI;FA;;;SY)", SDDL_REVISION_1,
          &descriptor, NULL))
    return false;
  SECURITY_ATTRIBUTES attributes = {sizeof(attributes), descriptor, FALSE};
  const bool created = CreateDirectoryW(wide, &attributes) != 0;
  LocalFree(descriptor);
  return created;
#else
  return mkdir(directory, 0700) == 0;
#endif
}

static bool install_migrated_database(const char *staged, const char *path) {
#ifdef _WIN32
  wchar_t from[PLATFORM_MAX_PATH_LENGTH], to[PLATFORM_MAX_PATH_LENGTH];
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, staged, -1,
                             from, PLATFORM_MAX_PATH_LENGTH) &&
         MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1,
                             to, PLATFORM_MAX_PATH_LENGTH) &&
         MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
  return rename(staged, path) == 0;
#endif
}

#ifndef _WIN32
/* SQLite's NOFOLLOW flag also rejects symlinks in parent directories. Resolve
 * just the parent so standard paths such as macOS /tmp work and SQLite still
 * rejects a symlink at the database itself. */
static bool resolve_database_parent(const char *path, char resolved[PLATFORM_MAX_PATH_LENGTH]) {
  const char *slash = strrchr(path, '/');
  const char *name = slash ? slash + 1 : path;
  if (!*name || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
    return false;
  char parent[PLATFORM_MAX_PATH_LENGTH];
  size_t size = slash && slash != path ? (size_t)(slash - path) : 1;
  if (size >= sizeof(parent))
    return false;
  memcpy(parent, slash ? path : ".", size);
  parent[size] = '\0';
  char *directory = realpath(parent, NULL);
  if (!directory)
    return false;
  const int length = snprintf(resolved, PLATFORM_MAX_PATH_LENGTH, "%s%s%s",
                              directory, strcmp(directory, "/") == 0 ? "" : "/", name);
  free(directory);
  return length >= 0 && (size_t)length < PLATFORM_MAX_PATH_LENGTH;
}

static bool sync_directory(const char *path) {
  const int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd < 0)
    return false;
  const bool synced = fsync(fd) == 0;
  close(fd);
  return synced;
}

static bool sync_parent_directory(const char *path) {
  const char *slash = strrchr(path, '/');
  if (!slash)
    return sync_directory(".");
  if (slash == path)
    return sync_directory("/");
  char parent[PLATFORM_MAX_PATH_LENGTH];
  const size_t size = (size_t)(slash - path);
  memcpy(parent, path, size);
  parent[size] = '\0';
  return sync_directory(parent);
}
#endif

static bool migration_has_sidecars(const char *path) {
  const char *suffixes[] = {"-wal", "-shm", "-journal"};
  for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); ++i) {
    char sidecar[PLATFORM_MAX_PATH_LENGTH];
    const int length = snprintf(sidecar, sizeof(sidecar), "%s%s", path, suffixes[i]);
    if (length < 0 || (size_t)length >= sizeof(sidecar) ||
        platform_access(sidecar, PLATFORM_ACCESS_EXISTS) == 0)
      return true;
  }
  return false;
}

static bool has_plaintext_header(const char *path, bool *uses_wal) {
  unsigned char header[20];
  FILE *file = platform_fopen("discovery database header", path, "rb");
  if (!file)
    return false;
  const size_t read = fread(header, 1, sizeof(header), file);
  fclose(file);
  if (read != sizeof(header) || memcmp(header, "SQLite format 3", 16) != 0)
    return false;
  *uses_wal = header[18] == 2 && header[19] == 2;
  return true;
}
#endif

int discovery_database_open_encrypted(const char *path, const char *password,
                                     size_t size, sqlite3 **db) {
  *db = NULL;
#ifdef ASCIICHAT_WITH_SQLITE3MC
#ifndef _WIN32
  char resolved[PLATFORM_MAX_PATH_LENGTH];
  if (!resolve_database_parent(path, resolved))
    return SQLITE_CANTOPEN;
  path = resolved;
#endif
  platform_stat_t info;
  const bool exists = platform_stat(path, &info) == 0;
  if (exists && info.size == 0)
    return SQLITE_CORRUPT;
  return open_encrypted(path, password, size,
      SQLITE_OPEN_READWRITE | (exists ? 0 : SQLITE_OPEN_CREATE), db);
#else
  (void)path;
  (void)password;
  (void)size;
  return SQLITE_ERROR;
#endif
}

asciichat_error_t database_migrate_plaintext(const char *path, const char *password,
                                             size_t size) {
  const password_policy_result_t policy = password_validate(password, size);
  if (policy != PASSWORD_POLICY_OK)
    return SET_ERRNO(ERROR_CONFIG, "%s", password_policy_message(policy));
#ifdef ASCIICHAT_WITH_SQLITE3MC
  if (!path || !*path)
    return SET_ERRNO(ERROR_CONFIG, "Migration requires an existing plaintext discovery database");
#ifndef _WIN32
  char resolved[PLATFORM_MAX_PATH_LENGTH];
  struct stat source_info;
  if (!resolve_database_parent(path, resolved) || lstat(resolved, &source_info) != 0 ||
      !S_ISREG(source_info.st_mode))
    return SET_ERRNO(ERROR_CONFIG, "Migration requires a regular plaintext discovery database");
  path = resolved;
#endif
  bool uses_wal = false;
  if (!has_plaintext_header(path, &uses_wal))
    return SET_ERRNO(ERROR_CONFIG, "Migration requires an existing plaintext discovery database");
  if (!uses_wal && migration_has_sidecars(path))
    return SET_ERRNO(ERROR_CONFIG,
        "Unexpected SQLite sidecars for a rollback-mode database. Verify and recover it offline before migration");

  char directory[PLATFORM_MAX_PATH_LENGTH];
  char backup_path[PLATFORM_MAX_PATH_LENGTH], staged_path[PLATFORM_MAX_PATH_LENGTH];
  const int directory_size = snprintf(directory, sizeof(directory), "%s.migration", path);
  if (directory_size < 0 || (size_t)directory_size >= sizeof(directory))
    return SET_ERRNO(ERROR_CONFIG, "Discovery database path is too long for migration");
  const int backup_size = snprintf(backup_path, sizeof(backup_path), "%s/plaintext.db", directory);
  const int staged_size = snprintf(staged_path, sizeof(staged_path), "%s/encrypted.db", directory);
  if (backup_size < 0 || (size_t)backup_size >= sizeof(backup_path) ||
      staged_size < 0 || (size_t)staged_size >= sizeof(staged_path))
    return SET_ERRNO(ERROR_CONFIG, "Discovery database path is too long for migration");

  if (platform_access(directory, PLATFORM_ACCESS_EXISTS) == 0)
    return SET_ERRNO(ERROR_CONFIG, "A discovery database .migration directory already exists. Verify its contents before retrying");

  sqlite3 *source = NULL, *backup = NULL, *staged = NULL;
  int result = sqlite3_open_v2(path, &source, DATABASE_OPEN_FLAGS | SQLITE_OPEN_READWRITE, NULL);
  if (result == SQLITE_OK)
    result = lock_plaintext_source(source);
  if (result == SQLITE_OK && migration_has_sidecars(path))
    result = SQLITE_BUSY;
  if (result == SQLITE_OK && !create_migration_directory(directory))
    result = SQLITE_CANTOPEN;
  if (result == SQLITE_OK)
    result = copy_database(source, backup_path, &backup);
  if (result == SQLITE_OK)
    result = check_database(backup);
  if (result == SQLITE_OK)
    result = copy_database(backup, staged_path, &staged);
  if (result == SQLITE_OK)
    result = configure_cipher(staged);
  if (result == SQLITE_OK)
    result = sqlite3_rekey(staged, password, (int)size);

  sqlite3_close(backup);
  sqlite3_close(staged);
  staged = NULL;
  if (result == SQLITE_OK)
    result = open_encrypted(staged_path, password, size, SQLITE_OPEN_READONLY, &staged);
  if (result == SQLITE_OK)
    result = check_database(staged);
  sqlite3_close(staged);

#ifdef _WIN32
  /* Windows SQLite handles omit FILE_SHARE_DELETE. */
  sqlite3_close(source);
  source = NULL;
#else
  // Publish the backup's directory entries before replacing the source.
  if (result == SQLITE_OK &&
      (!sync_directory(directory) || !sync_parent_directory(path)))
    result = SQLITE_IOERR_FSYNC;
#endif
  if (result == SQLITE_OK && !install_migrated_database(staged_path, path))
    result = SQLITE_IOERR;
  sqlite3_close(source);
  if (result != SQLITE_OK)
    return SET_ERRNO(ERROR_CONFIG,
        "Discovery database migration failed (SQLite status %d). Stop all writers and inspect the .migration directory before retrying",
        result);
#ifndef _WIN32
  if (!sync_parent_directory(path) || !sync_directory(directory))
    return SET_ERRNO(ERROR_CONFIG,
        "Encrypted discovery database installed, but directory sync failed. Verify the database and retained backup before starting the service");
#endif
  return ASCIICHAT_OK;
#else
  (void)path;
  return SET_ERRNO(ERROR_CONFIG, "Encrypted discovery databases are unavailable in this build");
#endif
}
