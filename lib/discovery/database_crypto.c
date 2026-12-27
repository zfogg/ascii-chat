#ifdef ASCIICHAT_SQLITE3MC_CODEC
/* SQLite3MC codec for authenticated discovery database pages. */
#include <sodium.h>
#include <sqlite3mc_amalgamation.h>
#include <stdint.h>
#include <string.h>

enum {
  PAGE_ONE_HEADER_SIZE = 24,
  PAGE_NONCE_SIZE = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES,
  PAGE_TAG_SIZE = crypto_aead_xchacha20poly1305_ietf_ABYTES,
  PAGE_RESERVED_SIZE = PAGE_NONCE_SIZE + PAGE_TAG_SIZE,
  PAGE_NUMBER_SIZE = 4,
};

static const unsigned char sqlite_header[] = "SQLite format 3";
static const unsigned char page_domain[] = "ascii-chat sqlite xchacha20 v1";

typedef struct {
  unsigned char salt[crypto_pwhash_SALTBYTES];
  unsigned char key[crypto_aead_xchacha20poly1305_ietf_KEYBYTES];
} page_cipher_t;

static void *page_cipher_allocate(sqlite3 *db) {
  (void)db;
  page_cipher_t *cipher = sqlite3_malloc(sizeof(*cipher));
  if (cipher)
    memset(cipher, 0, sizeof(*cipher));
  return cipher;
}

static void page_cipher_free(void *opaque) {
  sodium_memzero(opaque, sizeof(page_cipher_t));
  sqlite3_free(opaque);
}

static void page_cipher_clone(void *destination, void *source) {
  memcpy(destination, source, sizeof(page_cipher_t));
}

static int page_cipher_default(void *opaque) {
  (void)opaque;
  return 0;
}

static int page_cipher_reserved(void *opaque) {
  (void)opaque;
  return PAGE_RESERVED_SIZE;
}

static unsigned char *page_cipher_salt(void *opaque) {
  return ((page_cipher_t *)opaque)->salt;
}

static int page_cipher_key(void *opaque, char *password, int length, int rekey,
                           unsigned char *salt) {
  page_cipher_t *cipher = opaque;
  if (length <= 0 || sodium_init() < 0)
    return SQLITE_ERROR;

  /* The first 16 file bytes store the Argon2id salt. SQLite3MC passes the
   * current salt back during WAL rekeying, where the database header persists
   * until checkpoint. Offline rekey and creation get a fresh salt. */
  if (salt && rekey != 1)
    memcpy(cipher->salt, salt, sizeof(cipher->salt));
  else
    randombytes_buf(cipher->salt, sizeof(cipher->salt));

  /* These are file format constants, independent of libsodium defaults. */
  return crypto_pwhash(cipher->key, sizeof(cipher->key), password,
                       (unsigned long long)length, cipher->salt, 2,
                       64U * 1024U * 1024U, crypto_pwhash_ALG_ARGON2ID13) == 0
             ? SQLITE_OK
             : SQLITE_NOMEM;
}

static size_t page_aad(unsigned char *aad, uint32_t page,
                       const unsigned char *data, size_t header_size) {
  memcpy(aad, page_domain, sizeof(page_domain) - 1);
  size_t offset = sizeof(page_domain) - 1;
  for (size_t i = 0; i < PAGE_NUMBER_SIZE; ++i)
    aad[offset + i] = (unsigned char)(page >> (24U - 8U * i));
  offset += PAGE_NUMBER_SIZE;
  memcpy(aad + offset, data, header_size);
  return offset + header_size;
}

static int page_cipher_encrypt(void *opaque, int page, unsigned char *data,
                               int length, int reserved) {
  page_cipher_t *cipher = opaque;
  const size_t offset = page == 1 ? PAGE_ONE_HEADER_SIZE : 0;
  if (reserved != PAGE_RESERVED_SIZE || length <= reserved + (int)offset)
    return SQLITE_CORRUPT;

  if (page == 1)
    memcpy(data, cipher->salt, sizeof(cipher->salt));
  unsigned char
      aad[sizeof(page_domain) - 1 + PAGE_NUMBER_SIZE + PAGE_ONE_HEADER_SIZE];
  const size_t aad_length = page_aad(aad, (uint32_t)page, data, offset);
  unsigned char *nonce = data + length - reserved;
  randombytes_buf(nonce, PAGE_NONCE_SIZE);
  return crypto_aead_xchacha20poly1305_ietf_encrypt_detached(
             data + offset, nonce + PAGE_NONCE_SIZE, NULL, data + offset,
             (size_t)(length - reserved) - offset, aad, aad_length, NULL, nonce,
             cipher->key) == 0
             ? SQLITE_OK
             : SQLITE_IOERR;
}

static int page_cipher_decrypt(void *opaque, int page, unsigned char *data,
                               int length, int reserved, int hmac_check) {
  page_cipher_t *cipher = opaque;
  const int invalid_page = page == 1 ? SQLITE_NOTADB : SQLITE_CORRUPT;
  const size_t offset = page == 1 ? PAGE_ONE_HEADER_SIZE : 0;
  (void)hmac_check; /* Authentication is mandatory for this cipher. */
  if (reserved != PAGE_RESERVED_SIZE || length <= reserved + (int)offset)
    return invalid_page;

  unsigned char
      aad[sizeof(page_domain) - 1 + PAGE_NUMBER_SIZE + PAGE_ONE_HEADER_SIZE];
  const size_t aad_length = page_aad(aad, (uint32_t)page, data, offset);
  const unsigned char *nonce = data + length - reserved;
  if (crypto_aead_xchacha20poly1305_ietf_decrypt_detached(
          data + offset, NULL, data + offset,
          (size_t)(length - reserved) - offset, nonce + PAGE_NONCE_SIZE, aad,
          aad_length, nonce, cipher->key) != 0)
    return invalid_page;
  if (page == 1)
    memcpy(data, sqlite_header, sizeof(sqlite_header));
  return SQLITE_OK;
}

/* Registered under SQLite's initialization mutex with the built-in ciphers,
 * before any Gotel or application connection can snapshot the cipher list. */
const CipherDescriptor asciichat_xchacha20_cipher = {
    "xchacha20",          page_cipher_allocate, page_cipher_free,
    page_cipher_clone,    page_cipher_default,  page_cipher_default,
    page_cipher_reserved, page_cipher_salt,     page_cipher_key,
    page_cipher_encrypt,  page_cipher_decrypt,
};

#else
#include "database_crypto.h"

#include <ascii-chat/discovery/database.h>
#include <ascii-chat/util/password.h>

#include <libplatform/filesystem.h>
#include <sqlite3mc_amalgamation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DATABASE_OPEN_FLAGS                                                    \
  ((unsigned int)SQLITE_OPEN_FULLMUTEX | (unsigned int)SQLITE_OPEN_NOFOLLOW)

static int configure_cipher(sqlite3 *db, bool legacy) {
  const char *name = legacy ? "chacha20" : "xchacha20";
  const int cipher = sqlite3mc_cipher_index(name);
  if (cipher <= 0 || sqlite3mc_config(db, "cipher", cipher) != cipher ||
      sqlite3mc_config(db, "hmac_check", 1) != 1)
    return SQLITE_ERROR;
  if (legacy && (sqlite3mc_config_cipher(db, name, "legacy", 0) != 0 ||
                 sqlite3mc_config_cipher(db, name, "kdf_iter", 64007) != 64007))
    return SQLITE_ERROR;
  return SQLITE_OK;
}

static int open_encrypted(const char *path, const char *password, size_t size,
                          int flags, bool legacy, sqlite3 **db) {
  int result = sqlite3_open_v2(
      path, db, (int)((unsigned int)flags | DATABASE_OPEN_FLAGS), NULL);
  if (result == SQLITE_OK)
    result = configure_cipher(*db, legacy);
  if (result == SQLITE_OK)
    result = sqlite3_key(*db, password, (int)size);
  if (result == SQLITE_OK)
    result = sqlite3_exec(*db, "SELECT count(*) FROM main.sqlite_schema", NULL,
                          NULL, NULL);
  if (result != SQLITE_OK) {
    sqlite3_close(*db);
    *db = NULL;
  }
  return result;
}

static int check_database(sqlite3 *db) {
  sqlite3_stmt *statement = NULL;
  int result = sqlite3_prepare_v2(db, "PRAGMA main.integrity_check", -1,
                                  &statement, NULL);
  if (result == SQLITE_OK) {
    const char *value = sqlite3_step(statement) == SQLITE_ROW
                            ? (const char *)sqlite3_column_text(statement, 0)
                            : NULL;
    if (!value || strcmp(value, "ok") != 0 ||
        sqlite3_step(statement) != SQLITE_DONE)
      result = SQLITE_CORRUPT;
  }
  sqlite3_finalize(statement);
  if (result != SQLITE_OK)
    return result;
  result = sqlite3_prepare_v2(db, "PRAGMA main.foreign_key_check", -1,
                              &statement, NULL);
  if (result == SQLITE_OK && sqlite3_step(statement) != SQLITE_DONE)
    result = SQLITE_CONSTRAINT_FOREIGNKEY;
  sqlite3_finalize(statement);
  return result;
}

static int copy_database(sqlite3 *source, const char *destination,
                         const char *password, size_t size, sqlite3 **copy) {
  const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
  int result =
      password
          ? open_encrypted(destination, password, size, flags, true, copy)
          : sqlite3_open_v2(destination, copy,
                            (int)(DATABASE_OPEN_FLAGS | (unsigned int)flags),
                            NULL);
  if (result != SQLITE_OK)
    return result;
  sqlite3_backup *backup = sqlite3_backup_init(*copy, "main", source, "main");
  if (!backup)
    return sqlite3_errcode(*copy);
  result = sqlite3_backup_step(backup, -1);
  const int finish = sqlite3_backup_finish(backup);
  return result == SQLITE_DONE ? finish : result;
}

static int lock_migration_source(sqlite3 *source) {
  /* Leave WAL only after an exclusive checkpoint. Retain the exclusive
   * lock between transactions while the backup API reads the source. */
  sqlite3_stmt *mode = NULL;
  int result =
      sqlite3_prepare_v2(source, "PRAGMA journal_mode=DELETE", -1, &mode, NULL);
  if (result == SQLITE_OK) {
    const char *value = sqlite3_step(mode) == SQLITE_ROW
                            ? (const char *)sqlite3_column_text(mode, 0)
                            : NULL;
    if (!value || strcmp(value, "delete") != 0)
      result = SQLITE_BUSY;
  }
  sqlite3_finalize(mode);
  if (result == SQLITE_OK)
    result = sqlite3_exec(
        source, "PRAGMA locking_mode=EXCLUSIVE; BEGIN EXCLUSIVE; COMMIT", NULL,
        NULL, NULL);
  return result == SQLITE_OK ? check_database(source) : result;
}

static bool migration_has_sidecars(const char *path) {
  const char *suffixes[] = {"-wal", "-shm", "-journal"};
  for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); ++i) {
    char sidecar[PLATFORM_MAX_PATH_LENGTH];
    const int length =
        snprintf(sidecar, sizeof(sidecar), "%s%s", path, suffixes[i]);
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

static int discovery_database_open_encrypted(const char *path,
                                             const char *password, size_t size,
                                             sqlite3 **db) {
  *db = NULL;
  char resolved[PLATFORM_MAX_PATH_LENGTH];
  if (platform_resolve_file_parent(path, resolved, sizeof(resolved)) != 0)
    return SQLITE_CANTOPEN;
  path = resolved;
  platform_stat_t info;
  const bool exists = platform_stat(path, &info) == 0;
  if (exists && info.size == 0)
    return SQLITE_CORRUPT;
  return open_encrypted(
      path, password, size,
      SQLITE_OPEN_READWRITE | (exists ? 0 : SQLITE_OPEN_CREATE), false, db);
}

asciichat_error_t database_init_encrypted(const char *db_path,
                                          const char *password,
                                          size_t password_size, sqlite3 **db) {
  if (db)
    *db = NULL;
  if (!password || !password_size)
    return SET_ERRNO(
        ERROR_CONFIG,
        "A password is required for a persistent discovery database");
  const password_policy_result_t policy =
      password_validate(password, password_size);
  if (policy != PASSWORD_POLICY_OK)
    return SET_ERRNO(ERROR_CONFIG, "%s", password_policy_message(policy));
  if (!db_path || !*db_path || strcmp(db_path, ":memory:") == 0)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "An encrypted discovery database needs a file path");
  return discovery_database_init(db_path, password, password_size, db,
                                 discovery_database_open_encrypted);
}

asciichat_error_t database_migrate(const char *path, const char *password,
                                   size_t size) {
  const password_policy_result_t policy = password_validate(password, size);
  if (policy != PASSWORD_POLICY_OK)
    return SET_ERRNO(ERROR_CONFIG, "%s", password_policy_message(policy));
  if (!path || !*path)
    return SET_ERRNO(ERROR_CONFIG,
                     "Migration requires an existing discovery database");
  char resolved[PLATFORM_MAX_PATH_LENGTH];
  if (platform_resolve_file_parent(path, resolved, sizeof(resolved)) != 0 ||
      !platform_is_regular_file_nofollow(resolved))
    return SET_ERRNO(ERROR_CONFIG,
                     "Migration requires a regular discovery database file");
  path = resolved;
  bool uses_wal = false;
  const bool plaintext = has_plaintext_header(path, &uses_wal);
  if (plaintext && !uses_wal && migration_has_sidecars(path))
    return SET_ERRNO(ERROR_CONFIG,
                     "Unexpected SQLite sidecars for a rollback-mode database. "
                     "Verify and recover it offline before migration");

  char directory[PLATFORM_MAX_PATH_LENGTH];
  char backup_path[PLATFORM_MAX_PATH_LENGTH],
      staged_path[PLATFORM_MAX_PATH_LENGTH];
  const int directory_size =
      snprintf(directory, sizeof(directory), "%s.migration", path);
  if (directory_size < 0 || (size_t)directory_size >= sizeof(directory))
    return SET_ERRNO(ERROR_CONFIG,
                     "Discovery database path is too long for migration");
  const int backup_size =
      snprintf(backup_path, sizeof(backup_path), "%s/%s", directory,
               plaintext ? "plaintext.db" : "chacha20.db");
  const int staged_size =
      snprintf(staged_path, sizeof(staged_path), "%s/encrypted.db", directory);
  if (backup_size < 0 || (size_t)backup_size >= sizeof(backup_path) ||
      staged_size < 0 || (size_t)staged_size >= sizeof(staged_path))
    return SET_ERRNO(ERROR_CONFIG,
                     "Discovery database path is too long for migration");

  if (platform_access(directory, PLATFORM_ACCESS_EXISTS) == 0)
    return SET_ERRNO(ERROR_CONFIG,
                     "A discovery database .migration directory already "
                     "exists. Verify its contents before retrying");

  sqlite3 *source = NULL, *backup = NULL, *staged = NULL;
  int result = plaintext
                   ? sqlite3_open_v2(path, &source,
                                     (int)(DATABASE_OPEN_FLAGS |
                                           (unsigned int)SQLITE_OPEN_READWRITE),
                                     NULL)
                   : open_encrypted(path, password, size, SQLITE_OPEN_READWRITE,
                                    true, &source);
  if (!plaintext && result != SQLITE_OK)
    return SET_ERRNO(ERROR_CONFIG,
                     "Migration requires a plaintext or legacy ChaCha20 "
                     "discovery database readable with the supplied password");
  if (result == SQLITE_OK)
    result = lock_migration_source(source);
  if (result == SQLITE_OK && migration_has_sidecars(path))
    result = SQLITE_BUSY;
  if (result == SQLITE_OK && platform_mkdir_private(directory) != 0)
    result = SQLITE_CANTOPEN;
  if (result == SQLITE_OK)
    result = copy_database(source, backup_path, plaintext ? NULL : password,
                           size, &backup);
  if (result == SQLITE_OK)
    result = check_database(backup);
  if (result == SQLITE_OK)
    result = copy_database(backup, staged_path, plaintext ? NULL : password,
                           size, &staged);
  if (result == SQLITE_OK)
    result = configure_cipher(staged, false);
  if (result == SQLITE_OK)
    result = sqlite3_rekey(staged, password, (int)size);

  sqlite3_close(backup);
  sqlite3_close(staged);
  staged = NULL;
  if (result == SQLITE_OK)
    result = open_encrypted(staged_path, password, size, SQLITE_OPEN_READONLY,
                            false, &staged);
  if (result == SQLITE_OK)
    result = check_database(staged);
  sqlite3_close(staged);

  // Flush the recovery copy's directory entries before replacing the original.
  if (result == SQLITE_OK && (platform_sync_directory(directory) != 0 ||
                              platform_sync_parent_directory(path) != 0))
    result = SQLITE_IOERR_FSYNC;
  // Keep SQLite's exclusive lock through replacement where supported.
  if (!PLATFORM_CAN_REPLACE_OPEN_FILE) {
    sqlite3_close(source);
    source = NULL;
  }
  if (result == SQLITE_OK && platform_replace_file(staged_path, path) != 0)
    result = SQLITE_IOERR;
  sqlite3_close(source);
  if (result != SQLITE_OK)
    return SET_ERRNO(
        ERROR_CONFIG,
        "Discovery database migration failed (SQLite status %d). Stop all "
        "writers and inspect the .migration directory before retrying",
        result);
  if (platform_sync_parent_directory(path) != 0 ||
      platform_sync_directory(directory) != 0)
    return SET_ERRNO(
        ERROR_CONFIG,
        "Encrypted discovery database installed, but directory sync failed. "
        "Verify the database and retained backup before starting the service");
  return ASCIICHAT_OK;
}

#endif /* ASCIICHAT_SQLITE3MC_CODEC */
