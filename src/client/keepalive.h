/**
 * @weakgroup client_keepalive
 * @{
 */

/**
 * @file
 * @ingroup client_keepalive
 * @brief ascii-chat Client Connection Keepalive Management Interface
 *
 * Defines the interface for connection keepalive thread management
 * and ping/pong coordination in the ascii-chat client.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date 2025
 */

#pragma once
#include "connection.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start keepalive/ping thread
 * @return 0 on success, negative on error
 *
 * @ingroup client_keepalive
 */
int keepalive_start_thread(client_connection_t *connection);

/**
 * @brief Stop keepalive/ping thread
 *
 * @ingroup client_keepalive
 */
void keepalive_stop_thread(client_connection_t *connection);

/**
 * @brief Check if keepalive thread has exited
 * @return true if thread exited, false otherwise
 *
 * @ingroup client_keepalive
 */
bool keepalive_thread_exited(client_connection_t *connection);

#ifdef __cplusplus
}
#endif

/** @} */
