#pragma once
#include <sqlite3.h>
#include <stddef.h>

/* Unlock without a trace callback or secret-bearing diagnostics. */
int discovery_database_open_encrypted(const char *path, const char *password,
                                     size_t size, sqlite3 **db);
