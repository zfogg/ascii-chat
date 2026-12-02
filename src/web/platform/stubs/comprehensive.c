/**
 * @file src/web/platform/stubs/comprehensive.c
 * @brief Platform fallbacks used by the browser mirror build.
 */

#include <libplatform/socket.h>
#include <libplatform/lifecycle.h>
#include <libplatform/question.h>

/* ===== Socket stubs ===== */

bool socket_is_valid(socket_t sock) {
  return sock >= 0;
}

int socket_close(socket_t sock) {
  (void)sock;
  return 0;
}

int socket_shutdown(socket_t sock, int how) {
  (void)sock;
  (void)how;
  return 0;
}

ssize_t socket_send(socket_t sock, const void *buf, size_t len, int flags) {
  (void)sock;
  (void)buf;
  (void)len;
  (void)flags;
  return -1;
}

ssize_t socket_recv(socket_t sock, void *buf, size_t len, int flags) {
  (void)sock;
  (void)buf;
  (void)len;
  (void)flags;
  return -1;
}

int socket_poll(struct pollfd *fds, nfds_t nfds, int64_t timeout_ns) {
  (void)fds;
  (void)nfds;
  (void)timeout_ns;
  return 0;
}

bool socket_is_would_block_error(int error_code) {
  (void)error_code;
  return false;
}

bool socket_is_invalid_socket_error(int error_code) {
  (void)error_code;
  return false;
}

const char *socket_get_error_string(void) {
  return "Socket error";
}

int socket_get_last_error(void) {
  return 0;
}

/* ===== Lifecycle stubs ===== */

void lifecycle_destroy_commit(lifecycle_t *lc) {
  (void)lc;
}

bool lifecycle_destroy_once(lifecycle_t *lc) {
  (void)lc;
  return true;
}

bool lifecycle_reset(lifecycle_t *lc) {
  (void)lc;
  return true;
}

/* ===== Platform stubs ===== */

bool platform_is_interactive(void) {
  return false;
}
