/**
 * @weakgroup session
 * @{
 */

/**
 * @file
 * @ingroup session
 */

#pragma once
#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/network/establish.h>
#include <libplatform/atomic.h>
#include <libplatform/thread.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  SESSION_CONNECTION_STARTING,
  SESSION_CONNECTION_RUNNING,
  SESSION_CONNECTION_STOPPING,
  SESSION_CONNECTION_STOPPED,
} session_connection_state_t;

/* The enclosing owner supplies its resources. Interrupt must not free them;
 * join must retain every dependency on failure; release runs only after
 * success. Only request_stop may run outside the controlling thread. Callers
 * must retain the owner until request_stop callers and all workers have
 * quiesced. */
typedef struct {
  void (*interrupt)(void *context);
  asciichat_error_t (*join)(void *context);
  void (*release)(void *context);
  /**
   */
} session_connection_ops_t;

/**
 * @brief Groups the callbacks and caller data for session connection ops. The
 * owner invokes these function pointers at lifecycle boundaries, so the
 * referenced context must remain alive until registration is removed.
 */
typedef struct {
  atomic_t state;
  thread_id_t owner_thread;
  session_connection_ops_t ops;
  void *context;
  /**
   * @brief The useful part of session connection is in `state`, `owner_thread`,
   * `ops`, `context`: together they describe what is pending, who owns it, and
   * how much data is valid. Keep the object with its parent operation and use
   * the parent cleanup path.
   */
} session_connection_t;

ASCIICHAT_API void session_connection_init(session_connection_t *connection,
                                           session_connection_ops_t ops,
                                           void *context);
ASCIICHAT_API asciichat_error_t
session_connection_start(session_connection_t *connection);
ASCIICHAT_API void
session_connection_request_stop(session_connection_t *connection);
ASCIICHAT_API asciichat_error_t
session_connection_stop(session_connection_t *connection);
/* Normal-thread interruption; retains the transport and its callback context.
 */
ASCIICHAT_API void
session_connection_interrupt_transport(acip_transport_t *transport);

/* Establish one media connection, retrying only a server password challenge.
 * prepare retains mode-specific identity policy and publishes borrowed aliases.
 * The caller owns the resulting network object, including on startup failure;
 * no workers may use it until this call succeeds. Password storage is borrowed.
 * detach clears borrowed aliases before a password retry releases its owner. */
ASCIICHAT_API asciichat_error_t session_connection_establish(
    const char *name, const char *address, uint16_t port,
    const network_connect_config_t *config, network_connection_t **owner,
    char *password, size_t capacity, network_connection_prepare_fn prepare,
    void (*detach)(void *), void *context);

#ifdef __cplusplus
}
#endif

/** @} */
