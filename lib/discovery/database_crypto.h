#pragma once
#include <ascii-chat/asciichat_errno.h>
#include <sqlite3.h>
#include <stddef.h>

typedef int (*discovery_database_open_fn)(const char *path, const char *password,
                                          size_t size, sqlite3 **db);
asciichat_error_t discovery_database_init(const char *path, const char *password,
                                         size_t size, sqlite3 **db,
                                         discovery_database_open_fn open_database);
