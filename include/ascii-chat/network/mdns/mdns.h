/**
 * @weakgroup network_discovery
 * @{
 */

#pragma once

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define NETWORK_MDNS_NAME_BUFFER_SIZE 256
#define NETWORK_MDNS_TYPE_BUFFER_SIZE 256
#define NETWORK_MDNS_IPV4_BUFFER_SIZE 16
#define NETWORK_MDNS_IPV6_BUFFER_SIZE 46
#define NETWORK_MDNS_TXT_BUFFER_SIZE 512

#include <ascii-chat/common/limits.h>

/**
 * @file
 * @ingroup network_discovery network
 * @brief mDNS (Multicast DNS) service discovery for ascii-chat
 *
 * Provides cross-platform service advertisement and discovery for LAN.
 *
 * ## Usage
 *
 * ### Server-side (advertise service)
 * ```c
 * asciichat_mdns_service_t service = {
 *     .name = "my-session",
 *     .port = 9999,
 *     .type = "_ascii-chat._tcp",
 *     .host = "mycomputer.local"
 * };
 *
 * asciichat_mdns_t *mdns = asciichat_mdns_init();
 * asciichat_mdns_advertise(mdns, &service);
 *
 * // Keep the mdns object alive while advertising
 * // Call asciichat_mdns_update() periodically from main loop
 * while (server_running) {
 *     asciichat_mdns_update(mdns);
 *     // ... handle other events ...
 * }
 *
 * asciichat_mdns_destroy(mdns);
 * ```
 *
 * ### Client-side (discover services)
 * ```c
 * asciichat_mdns_t *mdns = asciichat_mdns_init();
 * asciichat_mdns_query(mdns, "_ascii-chat._tcp.local");
 *
 * // Results arrive via callback
 * asciichat_mdns_update(mdns);
 *
 * asciichat_mdns_destroy(mdns);
 * ```
 *
 * @author Claude <claude@anthropic.com>
 * @date January 2026
 */

#include "../../common.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief opaque mDNS context handle */
typedef struct asciichat_mdns_t asciichat_mdns_t;

/**
 * @brief Service information for advertisement
 */
typedef struct {
  /** Service instance name (e.g., "swift-river-canyon") */
  const char *name;
  /** Port number (e.g., 9999) */
  uint16_t port;
  /** Service type (e.g., "_ascii-chat._tcp") */
  const char *type;
  /** Host name with .local suffix (e.g., "myhost.local"). Bonjour uses the
   * system-registered local host. */
  const char *host;
  /** Optional TXT record properties (null-terminated array of "key=value"
   * strings) */
  const char **txt_records;
  /** Number of TXT records */
  size_t txt_count;
} asciichat_mdns_service_t;

/**
 * @brief Service information for advertisement
 * @brief Discovered service information
 */
typedef struct {
  /** Service instance name */
  char name[NETWORK_MDNS_NAME_BUFFER_SIZE];
  /** Service type */
  char type[NETWORK_MDNS_TYPE_BUFFER_SIZE];
  /** Host name */
  char host[HOSTNAME_BUFFER_SIZE];
  /** Port number */
  uint16_t port;
  /** IPv4 address (dotted decimal, if available) */
  char ipv4[NETWORK_MDNS_IPV4_BUFFER_SIZE];
  /** IPv6 address (if available) */
  char ipv6[NETWORK_MDNS_IPV6_BUFFER_SIZE];
  /** TXT record data */
  char txt[NETWORK_MDNS_TXT_BUFFER_SIZE];
  /** TTL remaining (seconds) */
  uint32_t ttl;
} asciichat_mdns_discovery_t;

/**
 * @brief This is the handoff point for asciichat mdns discovery. Callers fill
 * `port`, `ttl` before passing it on; consumers read the values during the
 * operation and return ownership only where the member contract explicitly says
 * they do.
 * @brief Callback for discovered services
 *
 * @param service Discovered service information
 * @param user_data User pointer passed to query
 */
typedef void (*asciichat_mdns_discovery_callback_fn)(
    const asciichat_mdns_discovery_t *service, void *user_data);

/**
 * @brief Initialize mDNS context
 *
 * @return Opaque mDNS context, or NULL on error
 */
asciichat_mdns_t *asciichat_mdns_init(void);

/**
 * @brief Shutdown mDNS context and cleanup
 *
 * @param mdns Context to cleanup
 */
void asciichat_mdns_destroy(asciichat_mdns_t *mdns);

/**
 * @brief Advertise a service on the local network
 *
 * @param mdns mDNS context
 * @param service Service to advertise
 * @return ASCIICHAT_OK on success, error code otherwise
 *
 * @note Copies service records; caller storage may be released after return.
 * One service is owned per context. Re-advertising replaces it after joining
 * its worker.
 */
ASCIICHAT_API asciichat_error_t
asciichat_mdns_advertise(asciichat_mdns_t *mdns,
                         const asciichat_mdns_service_t *service);

/**
 * @brief Stop advertising a service
 *
 * @param mdns mDNS context
 * @param service_name Service instance name to unadvertise
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t asciichat_mdns_unadvertise(asciichat_mdns_t *mdns,
                                             const char *service_name);

/**
 * @brief Query for services on the local network
 *
 * @param mdns mDNS context
 * @param service_type Service type to query (e.g., "_ascii-chat._tcp.local")
 * @param callback Function to call for each discovered service
 * @param user_data User pointer passed to callback
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t
asciichat_mdns_query(asciichat_mdns_t *mdns, const char *service_type,
                     asciichat_mdns_discovery_callback_fn callback,
                     void *user_data);

/**
 * @brief Process pending mDNS events (must be called regularly)
 *
 * This should be called from the main event loop to:
 * - Send advertisement packets
 * - Receive and parse query responses
 * - Invoke discovery callbacks
 *
 * @param mdns mDNS context
 * @param timeout_ms Maximum time to block (0 = non-blocking)
 * @return ASCIICHAT_OK on success, error code otherwise
 */
asciichat_error_t asciichat_mdns_update(asciichat_mdns_t *mdns, int timeout_ms);

/**
 * @brief Get the socket file descriptor for integration with select/poll
 *
 * @param mdns mDNS context
 * @return Socket descriptor, or -1 on error
 *
 * @note Useful for integrating mDNS into existing event loops
 */
int asciichat_mdns_get_socket(asciichat_mdns_t *mdns);

#ifdef __cplusplus
}
#endif

/** @} */
