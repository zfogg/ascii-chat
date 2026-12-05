/**
 * @defgroup network Network Module
 * @ingroup module_network
 * @brief 🌐 Core network I/O operations with timeout support
 *
 * @file network/network.h
 * @brief 🌐 Core network I/O operations with timeout support
 * @ingroup network
 * @addtogroup network
 * @{
 *
 * This module provides fundamental network I/O operations including socket
 * management, timeout handling, and basic send/receive operations. All
 * operations support configurable timeouts to prevent indefinite blocking,
 * critical for real-time video streaming applications.
 *
 * CORE RESPONSIBILITIES:
 * ======================
 * 1. Socket I/O operations with timeout support
 * 2. Connection management (connect, accept) with timeouts
 * 3. Socket configuration (keepalive, non-blocking, timeouts)
 * 4. Chunked transmission for large data transfers
 * 5. Error reporting and diagnostics
 *
 * ARCHITECTURAL OVERVIEW:
 * =======================
 *
 * TIMEOUT SYSTEM:
 * - All I/O operations support configurable timeouts
 * - Timeouts are tuned for real-time video streaming requirements
 * - Chunked transmission prevents large data from blocking indefinitely
 * - Platform-specific timeout implementation (select/poll/epoll)
 *
 * SOCKET CONFIGURATION:
 * - Keepalive settings to detect dead connections
 * - Non-blocking mode support for asynchronous I/O
 * - Socket-level timeout configuration
 * - Platform abstraction for cross-platform compatibility
 *
 * ERROR HANDLING:
 * - Comprehensive error reporting with human-readable messages
 * - Platform-specific error code translation
 * - Network error string utilities
 *
 * INTEGRATION WITH OTHER MODULES:
 * ===============================
 * - platform/socket.h: Uses platform socket abstraction
 * - Used by packet.h for packet transmission
 * - Used by av.h for media packet sending
 * - Used by handshake.c for crypto handshake operations
 *
 * PERFORMANCE CHARACTERISTICS:
 * ============================
 * - Chunked transmission enables progressive sending of large frames
 * - Timeout handling prevents indefinite blocking
 * - Keepalive settings detect dead connections efficiently
 * - Platform-specific optimizations where available
 *
 * @note Timeout values are tuned for real-time video streaming. Adjust
 *       CONNECT_TIMEOUT, SEND_TIMEOUT, and RECV_TIMEOUT if needed for
 *       different network conditions.
 *
 * @note Chunked transmission is used automatically for large data to
 *       prevent timeouts and enable progress tracking.
 *
 * @warning Timeout values that are too short may cause false positives
 *          on slow networks. Values that are too long may delay error
 *          detection unnecessarily.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date September 2025
 * @version 2.0 (Post-Modularization)
 */

#pragma once

#include "../tests/test_env.h"
#include <ascii-chat/asciichat_errno.h>
#include <libplatform/socket.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @name Network Timeout Constants
 * @{
 * @ingroup network
 *
 * Timeout values tuned for real-time video streaming. All timeouts
 * are specified in seconds.
 */

/**
 * @brief Connection timeout in seconds (3 seconds)
 *
 * Maximum time to wait for connection establishment. Reduced from
 * default for faster connection attempts and quicker failure detection.
 *
 * @ingroup network
 */
#define CONNECT_TIMEOUT 3

/**
 * @brief Send timeout in seconds (5 seconds)
 *
 * Maximum time to wait for data transmission. Video frames need timely
 * delivery to maintain real-time performance.
 *
 * @ingroup network
 */
#ifdef NDEBUG
#define SEND_TIMEOUT 5
#else
#define SEND_TIMEOUT 1
#endif

/**
 * @brief Receive timeout in seconds (1 second)
 *
 * Reduced to 1 second to allow snapshot mode to check elapsed time frequently
 * and exit cleanly when snapshot_delay expires. With the longer 30-second
 * timeout, clients in snapshot mode would block waiting for data and miss their
 * snapshot window. The 1-second timeout balances responsiveness with network
 * latency tolerance.
 *
 * @ingroup network
 */
#ifdef NDEBUG
#define RECV_TIMEOUT 1
#else
#define RECV_TIMEOUT 1
#endif

/**
 * @brief Accept timeout in seconds (1 second)
 *
 * Maximum time to wait for incoming connections. Balanced between
 * responsiveness and CPU usage. Status screen updates independently
 * in its own thread at target FPS.
 *
 * @ingroup network
 */
#ifdef NDEBUG
#define ACCEPT_TIMEOUT 3
#else
#define ACCEPT_TIMEOUT 1
#endif

/** @} */

/**
 * @name Test Environment Detection
 * @{
 * @ingroup network
 */

/**
 * @brief Check if we're in a test environment
 *
 * Compatibility macro that calls is_test_environment() from tests/test_env.h.
 * Used to adjust timeouts for faster test execution.
 *
 * @return 1 if test environment, 0 otherwise
 * @ingroup network
 */
#define network_is_test_environment() ((int)is_test_environment())

/** @} */

/**
 * @name Socket Keepalive Settings
 * @{
 * @ingroup network
 *
 * Keepalive settings to detect dead connections. TCP keepalive probes
 * are sent when connection is idle to detect broken connections.
 */

/**
 * @brief Keepalive idle time in seconds (60 seconds)
 *
 * Time to wait before sending first keepalive probe after connection
 * becomes idle.
 *
 * @ingroup network
 */
#define KEEPALIVE_IDLE 60

/**
 * @brief Keepalive interval in seconds (10 seconds)
 *
 * Interval between subsequent keepalive probes.
 *
 * @ingroup network
 */
#define KEEPALIVE_INTERVAL 10

/**
 * @brief Keepalive probe count (8 probes)
 *
 * Number of keepalive probes to send before considering connection dead.
 *
 * @ingroup network
 */
#define KEEPALIVE_COUNT 8

/** @} */

/**
 * @name Socket I/O Operations
 * @{
 * @ingroup network
 */

/**
 * @brief Send data with timeout using chunked transmission
 * @param sockfd Socket file descriptor
 * @param data Data to send
 * @param len Length of data in bytes
 * @param timeout_ns Timeout in nanoseconds
 * @return Number of bytes sent on success, -1 on error
 *
 * Sends data to socket with timeout support. Uses chunked transmission
 * for large data to prevent blocking and enable progress tracking.
 *
 * @note Chunked transmission automatically handles large frames by
 *       sending in smaller chunks, preventing timeout issues.
 *
 * @note Partial sends are handled automatically - function retries
 *       until all data is sent or timeout occurs.
 *
 * @ingroup network
 */
ssize_t send_with_timeout(socket_t sockfd, const void *data, size_t len,
                          uint64_t timeout_ns);

/**
 * @brief Receive data with timeout
 * @param sockfd Socket file descriptor
 * @param buf Buffer to receive data
 * @param len Length of buffer in bytes
 * @param timeout_ns Timeout in nanoseconds
 * @return Number of bytes received on success, -1 on error
 *
 * Receives data from socket with timeout support. Waits up to
 * timeout_ns for data to arrive.
 *
 * @note Partial receives are possible - function returns number
 *       of bytes actually received.
 *
 * @note Returns -1 on timeout or error. Use network_error_string()
 *       to get human-readable error description.
 *
 * @ingroup network
 */
ssize_t recv_with_timeout(socket_t sockfd, void *buf, size_t len,
                          uint64_t timeout_ns);

/**
 * @brief Accept connection with timeout
 * @param listenfd Listening socket file descriptor
 * @param addr Output: Client address structure (can be NULL)
 * @param addrlen Input/output: Length of address structure
 * @param timeout_ns Timeout in nanoseconds
 * @return Client socket file descriptor on success, -1 on error
 *
 * Accepts incoming connection with timeout support. Waits up to
 * timeout_ns for incoming connection.
 *
 * @note If addr is NULL, client address information is not returned.
 *
 * @note addrlen must point to initialized value containing size of
 *       addr buffer. On return, contains actual size of address.
 *
 * @ingroup network
 */
int accept_with_timeout(socket_t listenfd, struct sockaddr *addr,
                        socklen_t *addrlen, uint64_t timeout_ns);

/**
 * @brief Connect to server with timeout
 * @param sockfd Socket file descriptor
 * @param addr Server address structure
 * @param addrlen Address structure length
 * @param timeout_seconds Timeout in seconds
 * @return true on success, false on failure
 *
 * Establishes connection to server with timeout support. Waits up to
 * timeout_seconds for connection to complete.
 *
 * @note Uses platform-specific connection timeout mechanism (select/poll).
 *
 * @note Returns false on timeout or connection failure. Use
 * network_error_string() to get human-readable error description.
 *
 * @ingroup network
 */
bool connect_with_timeout(socket_t sockfd, const struct sockaddr *addr,
                          socklen_t addrlen, int timeout_seconds);

/** @} */

/**
 * @name Socket Configuration Functions
 * @{
 * @ingroup network
 */

/**
 * @brief Set socket timeout for send/receive operations
 * @param sockfd Socket file descriptor
 * @param timeout_ns Timeout in nanoseconds (0 to disable timeout)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Configures socket-level timeout for send and receive operations.
 * This sets SO_SNDTIMEO and SO_RCVTIMEO socket options.
 *
 * @note Socket-level timeouts work in addition to application-level
 *       timeouts in send_with_timeout() and recv_with_timeout().
 *
 * @ingroup network
 */
asciichat_error_t set_socket_timeout(socket_t sockfd, uint64_t timeout_ns);

/**
 * @brief Enable TCP keepalive on socket
 * @param sockfd Socket file descriptor
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Enables TCP keepalive probes on socket using KEEPALIVE_IDLE,
 * KEEPALIVE_INTERVAL, and KEEPALIVE_COUNT settings.
 *
 * @note Keepalive helps detect dead connections (broken network path)
 *       without application-level heartbeats.
 *
 * @ingroup network
 */
asciichat_error_t set_socket_keepalive(socket_t sockfd);

/**
 * @brief Set socket to non-blocking mode
 * @param sockfd Socket file descriptor
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Sets socket to non-blocking mode. I/O operations return immediately
 * with error if data is not available.
 *
 * @note Non-blocking sockets require different error handling -
 *       EAGAIN/EWOULDBLOCK indicates operation would block.
 *
 * @note Useful for asynchronous I/O patterns with select/poll/epoll.
 *
 * @ingroup network
 */
asciichat_error_t set_socket_nonblocking(socket_t sockfd);

/**
 * @brief Configure socket buffers and TCP_NODELAY for optimal performance
 * @param sockfd Socket file descriptor
 * @return ASCIICHAT_OK on success, or ERROR_NETWORK if all options fail
 *
 * Configures socket with large send/receive buffers (1MB each) and enables
 * TCP_NODELAY for low-latency real-time video streaming.
 *
 * CONFIGURATION:
 * - Send buffer: 1MB (SO_SNDBUF)
 * - Receive buffer: 1MB (SO_RCVBUF)
 * - TCP_NODELAY: enabled (disables Nagle's algorithm)
 *
 * BEHAVIOR:
 * Attempts to set all three socket options independently. Individual failures
 * are logged as warnings but do not prevent attempting other options. This
 * ensures TCP_NODELAY is always set even if buffer size configuration fails
 * (common on systems with strict limits). Only returns error if ALL options
 * fail.
 *
 * @note Large buffers prevent packet loss during frame bursts
 * @note TCP_NODELAY ensures frames are sent immediately without buffering
 * @note Call this immediately after socket creation/connection
 *
 * @ingroup network
 */
asciichat_error_t socket_configure_buffers(socket_t sockfd);

/** @} */

/**
 * @name Error Reporting Functions
 * @{
 * @ingroup network
 */

/**
 * @brief Get human-readable error string for network errors
 * @return Error string describing last network error
 *
 * Returns a human-readable description of the last network error.
 * Useful for error logging and user-facing error messages.
 *
 * @note Error string is thread-local - each thread has its own
 *       error state.
 *
 * @ingroup network
 */
const char *network_error_string();

/** @} */ /* Error Reporting Functions */

/** @} */ /* network */

#ifdef __cplusplus
}
#endif
