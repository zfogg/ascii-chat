#pragma once
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <io.h>
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define platform_fileno _fileno
#define platform_dup _dup
#define platform_close _close
#else
#include <unistd.h>
#define platform_fileno fileno
#define platform_dup dup
#define platform_close close
#endif
#define platform_tmpfile tmpfile
int capture_test_dup2(int from, int to);
#define ASCIICHAT_OK 0
#define platform_dup2(from, to)                                                \
  (capture_test_dup2(from, to) < 0 ? 1 : ASCIICHAT_OK)
void capture_test_log(const char *format, ...);
#define log_debug capture_test_log

typedef pthread_mutex_t static_mutex_t;
#define STATIC_MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
#define static_mutex_lock_named(mutex, name) pthread_mutex_lock(mutex)
#define static_mutex_unlock(mutex) pthread_mutex_unlock(mutex)
static inline bool asciichat_macro_block_continue(void) { return false; }

int capture_test_fseek(FILE *stream, long offset, int whence);
#define fseek capture_test_fseek
