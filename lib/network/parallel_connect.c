
/* Storage capacities in elements; text buffers include the terminating NUL. */
#define NETWORK_PARALLEL_CONNECT_PORT_BUFFER_SIZE 16

#include <ascii-chat/util/url.h>
/**
 * @file
 * @ingroup network
 * @brief Parallel IPv4/IPv6 connection implementation
 */

/**
 * @weakgroup network
 * @{
 */

#include <ascii-chat/log/log.h>
#include <ascii-chat/network/parallel_connect.h>
#include <ascii-chat/otel.h>
#include <ascii-chat/util/time.h>
#include <libplatform/compiler.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#endif

/**
 * @brief Per-thread connection attempt state for parallel IPv4/IPv6 racing
 * @brief Per-thread connection attempt state for parallel IPv4/IPv6 racing
 */
typedef struct {
  socket_t socket;              ///< Socket for this attempt
  struct sockaddr_storage addr; ///< Socket address to connect to
  socklen_t addr_len;           ///< Length of address structure
  int family;                   ///< Address family (AF_INET or AF_INET6)
  const char *family_name;      ///< Human-readable family name ("IPv4"/"IPv6")
  uint32_t timeout_ms;          ///< Connection timeout in milliseconds
  volatile bool connected;      ///< True if this attempt succeeded
  volatile bool done;           ///< True if this attempt finished
  volatile socket_t *winner_socket; ///< Shared pointer to winning socket
  volatile bool *winner_found;      ///< Shared flag indicating a winner exists
  mutex_t *lock;                    ///< Shared mutex for coordination
  cond_t *signal;                   ///< Shared condition variable for signaling
  parallel_connect_should_exit_fn
      should_exit_callback; ///< Optional exit callback for graceful shutdown
  void *callback_data;      ///< User data for callback
} connection_attempt_t;

static void *attempt_connection_thread(void *arg) {
  connection_attempt_t *attempt = (connection_attempt_t *)arg;
  if (!attempt)
    return NULL;

  log_debug("PCONN: [%s] Starting connection attempt", attempt->family_name);

  attempt->socket = socket(attempt->family, SOCK_STREAM, 0);
  if (attempt->socket == INVALID_SOCKET_VALUE) {
    log_debug("PCONN: [%s] Failed to create socket", attempt->family_name);
    goto done;
  }

  // Check if winner already found
  mutex_lock(attempt->lock);
  if (*attempt->winner_found) {
    log_debug("PCONN: [%s] Winner already found, aborting",
              attempt->family_name);
    mutex_unlock(attempt->lock);
    socket_close(attempt->socket);
    attempt->socket = INVALID_SOCKET_VALUE;
    goto done;
  }
  mutex_unlock(attempt->lock);

  // Set socket to non-blocking
  if (socket_set_nonblocking(attempt->socket, true) != ASCIICHAT_OK) {
    log_debug("PCONN: [%s] Failed to set non-blocking mode",
              attempt->family_name);
    socket_close(attempt->socket);
    attempt->socket = INVALID_SOCKET_VALUE;
    goto done;
  }

  // Attempt non-blocking connect
  log_debug("PCONN: [%s] Attempting connect with %dms timeout",
            attempt->family_name, attempt->timeout_ms);
  int connect_result = connect(
      attempt->socket, (struct sockaddr *)&attempt->addr, attempt->addr_len);

  int connect_error = socket_get_last_error();
  bool is_in_progress = socket_is_in_progress_error(connect_error) ||
                        socket_is_would_block_error(connect_error);

  if (connect_result == 0) {
    // Immediate success (rare)
    log_debug("PCONN: [%s] Connected immediately", attempt->family_name);
    attempt->connected = true;
  } else if (is_in_progress) {
    // Wait with select() using short timeouts so we can check for winner, exit
    // callback, and exit early
    uint32_t elapsed_ms = 0;
    uint32_t check_interval_ms =
        100; // Check every 100ms if winner found or exit requested

    while (elapsed_ms < attempt->timeout_ms) {
      // Check if caller requested shutdown/exit (e.g., SIGTERM signal handler
      // set flag)
      if (attempt->should_exit_callback &&
          attempt->should_exit_callback(attempt->callback_data)) {
        log_debug(
            "PCONN: [%s] Exit requested via callback, aborting connection",
            attempt->family_name);
        break;
      }

      // Check if winner was already found (allow loser to exit early)
      mutex_lock(attempt->lock);
      bool should_exit = *attempt->winner_found;
      mutex_unlock(attempt->lock);

      if (should_exit) {
        log_debug("PCONN: [%s] Winner already found, exiting early",
                  attempt->family_name);
        break;
      }

      fd_set writefds;
      FD_ZERO(&writefds);
      FD_SET(attempt->socket, &writefds);

      struct timeval tv;
      tv.tv_sec = check_interval_ms / 1000;
      tv.tv_usec = (check_interval_ms % 1000) * 1000;

      int select_result =
          select((int)attempt->socket + 1, NULL, &writefds, NULL, &tv);

      if (select_result > 0) {
        // Check if connection actually succeeded
        int so_error = 0;
        socklen_t len = sizeof(so_error);
        getsockopt(attempt->socket, SOL_SOCKET, SO_ERROR, (char *)&so_error,
                   &len);

        if (so_error == 0) {
          log_debug("PCONN: [%s] Connection succeeded", attempt->family_name);
          attempt->connected = true;
        } else {
          log_debug("PCONN: [%s] Connection failed: %d", attempt->family_name,
                    so_error);
        }
        break;
      } else if (select_result < 0) {
        log_debug("PCONN: [%s] Select error", attempt->family_name);
        break;
      }

      elapsed_ms += check_interval_ms;
    }

    if (elapsed_ms >= attempt->timeout_ms && !attempt->connected) {
      log_debug("PCONN: [%s] Connection timeout after %dms",
                attempt->family_name, attempt->timeout_ms);
    }
  } else {
    log_debug("PCONN: [%s] Connect failed immediately: %d",
              attempt->family_name, connect_error);
  }

  // Signal winner if this succeeded
  if (attempt->connected) {
    mutex_lock(attempt->lock);
    if (!*attempt->winner_found) {
      log_info("PCONN: [%s] Won the race! Setting as winner",
               attempt->family_name);
      *attempt->winner_socket = attempt->socket;
      *attempt->winner_found = true;
      attempt->socket = INVALID_SOCKET_VALUE; // Don't close it - caller owns it
      cond_signal(attempt->signal);
    } else {
      log_debug("PCONN: [%s] Connected but another won already, closing",
                attempt->family_name);
      socket_close(attempt->socket);
      attempt->socket = INVALID_SOCKET_VALUE;
    }
    mutex_unlock(attempt->lock);
  } else {
    // Signal that we're done trying
    mutex_lock(attempt->lock);
    cond_signal(attempt->signal);
    mutex_unlock(attempt->lock);
  }

done:
  attempt->done = true;
  return NULL;
}

asciichat_error_t parallel_connect(const parallel_connect_config_t *config,
                                   socket_t *out_socket) {
  ASCII_OTEL_SCOPE(PARALLEL_CONNECT);
  if (!config || !out_socket) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "config or out_socket is NULL");
  }

  *out_socket = INVALID_SOCKET_VALUE;

  char ascii_hostname[HOSTNAME_BUFFER_SIZE];
  asciichat_error_t normalized = hostname_to_ascii(
      config->hostname, ascii_hostname, sizeof(ascii_hostname));
  if (normalized != ASCIICHAT_OK)
    return normalized;

  // Resolve hostname
  log_debug("PCONN: Resolving %s:%d", config->hostname, config->port);

  struct addrinfo hints;
  struct addrinfo *result = NULL;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;

  char port_str[NETWORK_PARALLEL_CONNECT_PORT_BUFFER_SIZE];
  safe_snprintf(port_str, sizeof(port_str), "%d", config->port);

  int gai_result;
  {
    ASCII_OTEL_SCOPE_AS(dns_scope, DNS_RESOLVE);
    if (dns_scope.retained)
      gotel_attr_string(&dns_scope.scope, "dns.question.name",
                        config->hostname);
    gai_result = getaddrinfo(ascii_hostname, port_str, &hints, &result);
    if (gai_result && dns_scope.retained)
      gotel_error(&dns_scope.scope, "dns.error", "DNS lookup failed");
  }
  if (gai_result != 0) {
    return SET_ERRNO(ERROR_NETWORK, "Failed to resolve %s: %s",
                     config->hostname, gai_strerror(gai_result));
  }

  // Find first IPv4 and IPv6 addresses
  struct addrinfo *ipv4_addr = NULL;
  struct addrinfo *ipv6_addr = NULL;

  for (struct addrinfo *rp = result; rp != NULL; rp = rp->ai_next) {
    if (rp->ai_family == AF_INET && !ipv4_addr) {
      ipv4_addr = rp;
      log_debug("PCONN: Found IPv4 address");
    } else if (rp->ai_family == AF_INET6 && !ipv6_addr) {
      ipv6_addr = rp;
      log_debug("PCONN: Found IPv6 address");
    }
    if (ipv4_addr && ipv6_addr)
      break;
  }

  // Need at least one address
  if (!ipv4_addr && !ipv6_addr) {
    freeaddrinfo(result);
    return SET_ERRNO(ERROR_NETWORK, "No IPv4 or IPv6 addresses found for %s",
                     config->hostname);
  }

  // Shared state
  mutex_t lock;
  cond_t signal;
  mutex_init(&lock, "parallel_connect");
  cond_init(&signal, "parallel_connect");

  volatile socket_t winner_socket = INVALID_SOCKET_VALUE;
  volatile bool winner_found = false;

  // An unavailable address family never starts a worker. Its cleanup must not
  // close descriptor zero, which can subsequently be reused by the event loop.
  connection_attempt_t ipv4_attempt = {.socket = INVALID_SOCKET_VALUE};
  connection_attempt_t ipv6_attempt = {.socket = INVALID_SOCKET_VALUE};
  platform_thread_t ipv4_thread;
  platform_thread_t ipv6_thread;

  thread_init(&ipv4_thread);
  thread_init(&ipv6_thread);

  // Start IPv4 attempt if available
  if (ipv4_addr) {
    ipv4_attempt.family = AF_INET;
    ipv4_attempt.family_name = "IPv4";
    ipv4_attempt.timeout_ms = config->timeout_ms;
    ipv4_attempt.winner_socket = &winner_socket;
    ipv4_attempt.winner_found = &winner_found;
    ipv4_attempt.lock = &lock;
    ipv4_attempt.signal = &signal;
    ipv4_attempt.should_exit_callback = config->should_exit_callback;
    ipv4_attempt.callback_data = config->callback_data;
    memcpy(&ipv4_attempt.addr, ipv4_addr->ai_addr, ipv4_addr->ai_addrlen);
    ipv4_attempt.addr_len = (socklen_t)ipv4_addr->ai_addrlen;

    platform_thread_create(&ipv4_thread, "connect_ipv4",
                           attempt_connection_thread, &ipv4_attempt);
  }

  // Start IPv6 attempt if available
  if (ipv6_addr) {
    ipv6_attempt.family = AF_INET6;
    ipv6_attempt.family_name = "IPv6";
    ipv6_attempt.timeout_ms = config->timeout_ms;
    ipv6_attempt.winner_socket = &winner_socket;
    ipv6_attempt.winner_found = &winner_found;
    ipv6_attempt.lock = &lock;
    ipv6_attempt.signal = &signal;
    ipv6_attempt.should_exit_callback = config->should_exit_callback;
    ipv6_attempt.callback_data = config->callback_data;
    memcpy(&ipv6_attempt.addr, ipv6_addr->ai_addr, ipv6_addr->ai_addrlen);
    ipv6_attempt.addr_len = (socklen_t)ipv6_addr->ai_addrlen;

    platform_thread_create(&ipv6_thread, "connect_ipv6",
                           attempt_connection_thread, &ipv6_attempt);
  }

  // Wait for winner or both to finish
  uint32_t max_wait_ms = config->timeout_ms + 1000;
  uint32_t elapsed_ms = 0;

  mutex_lock(&lock);
  while (!winner_found && elapsed_ms < max_wait_ms) {
    cond_timedwait(&signal, &lock, 100 * NS_PER_MS_INT);
    elapsed_ms += 100;

    // Check if both are done
    if (ipv4_addr && ipv6_addr) {
      if (ipv4_attempt.done && ipv6_attempt.done) {
        break;
      }
    } else if ((ipv4_addr && ipv4_attempt.done) ||
               (ipv6_addr && ipv6_attempt.done)) {
      break;
    }
  }
  mutex_unlock(&lock);

  // Join threads (must wait for both to complete before returning)
  // The threads access shared state on our stack, so we cannot return until
  // they're done
  if (thread_is_initialized(&ipv4_thread)) {
    thread_join(&ipv4_thread, NULL);
  }
  if (thread_is_initialized(&ipv6_thread)) {
    thread_join(&ipv6_thread, NULL);
  }

  // Close any remaining sockets
  if (ipv4_attempt.socket != INVALID_SOCKET_VALUE) {
    socket_close(ipv4_attempt.socket);
  }
  if (ipv6_attempt.socket != INVALID_SOCKET_VALUE) {
    socket_close(ipv6_attempt.socket);
  }

  // Cleanup
  mutex_destroy(&lock);
  cond_destroy(&signal);
  freeaddrinfo(result);

  // Check result
  if (winner_socket == INVALID_SOCKET_VALUE) {
    return SET_ERRNO(ERROR_NETWORK,
                     "Failed to connect to %s:%d (both IPv4 and IPv6 failed)",
                     config->hostname, config->port);
  }

  *out_socket = (socket_t)winner_socket;
  log_info("PCONN: Successfully connected to %s:%d", config->hostname,
           config->port);
  return ASCIICHAT_OK;
}

/** @} */
