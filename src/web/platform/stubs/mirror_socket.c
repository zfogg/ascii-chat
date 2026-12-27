/**
 * @file
 * @ingroup wasm_platform
 */

/**
 * @weakgroup wasm_platform
 * @{
 */

#include <libplatform/question.h>
#include <libplatform/socket.h>

bool socket_is_valid(socket_t sock) { return sock >= 0; }

int socket_close(socket_t) { return 0; }

int socket_shutdown(socket_t, int) { return 0; }

ssize_t socket_send(socket_t, const void *, size_t, int) { return -1; }

ssize_t socket_recv(socket_t, void *, size_t, int) { return -1; }

int socket_poll(struct pollfd *, nfds_t, int64_t) { return 0; }

bool socket_is_would_block_error(int) { return false; }

bool socket_is_invalid_socket_error(int) { return false; }

const char *socket_get_error_string(void) { return "Socket error"; }

int socket_get_last_error(void) { return 0; }

bool platform_is_interactive(void) { return false; }

/** @} */
