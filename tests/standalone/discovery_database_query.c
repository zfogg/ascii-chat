/* Query an online, synthetic discovery database without schema writes.
 * The only supported password is the public fixture credential. */
#include <sqlite3mc_amalgamation.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
  static const char test_only_password[] = "FixtureOnly!7ChaCha";
  if (argc < 3 || argc > 4)
    return 1;
  const int generate = argc == 3 && strcmp(argv[1], "--encrypt-fixture") == 0;
  sqlite3 *db = NULL;
  sqlite3_stmt *statement = NULL;
  int result = sqlite3_open_v2(generate ? argv[2] : argv[1], &db,
                               generate ? SQLITE_OPEN_READWRITE : SQLITE_OPEN_READONLY, NULL);
  if (result == SQLITE_OK) {
    const int cipher = sqlite3mc_cipher_index("xchacha20");
    if (cipher <= 0 || sqlite3mc_config(db, "cipher", cipher) != cipher)
      result = SQLITE_ERROR;
  }
  if (generate) {
    if (result == SQLITE_OK)
      result = sqlite3_rekey(db, test_only_password, sizeof(test_only_password) - 1);
    sqlite3_close(db);
    return result;
  }
  if (result == SQLITE_OK)
    result = sqlite3_key(db, test_only_password, sizeof(test_only_password) - 1);
  if (result == SQLITE_OK)
    result = sqlite3_prepare_v2(db, argv[2], -1, &statement, NULL);
  if (result == SQLITE_OK && argc == 4)
    result = sqlite3_bind_text(statement, 1, argv[3], -1, SQLITE_STATIC);
  if (result == SQLITE_OK) {
    while ((result = sqlite3_step(statement)) == SQLITE_ROW) {
      const int count = sqlite3_column_count(statement);
      for (int i = 0; i < count; ++i) {
        const unsigned char *value = sqlite3_column_text(statement, i);
        printf("%s%s", i ? "\t" : "", value ? (const char *)value : "");
      }
      putchar('\n');
    }
  }
  sqlite3_finalize(statement);
  sqlite3_close(db);
  return result == SQLITE_DONE ? 0 : result;
}
