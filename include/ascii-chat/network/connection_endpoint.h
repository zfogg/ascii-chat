/**
 * @weakgroup network
 * @{
 */

/**
 * @file
 * @ingroup network
 * @brief Shared endpoint normalization for TCP and WebSocket connections
 *
 * This helper removes repeated URL/scheme parsing across client and discovery
 * connection setup code. Callers get one normalized endpoint description and
 * can then choose the appropriate transport path.
 */
#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/common/limits.h>

#include <stdbool.h>
#include <stdint.h>

#include "../asciichat_errno.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  CONNECTION_ENDPOINT_TCP = 0,
  CONNECTION_ENDPOINT_WEBSOCKET = 1,
  CONNECTION_ENDPOINT_QUIC = 2,
} connection_endpoint_protocol_t;

typedef struct {
  connection_endpoint_protocol_t protocol;
  char input[URL_BUFFER_SIZE];
  char host[HOSTNAME_BUFFER_SIZE];
  uint16_t port;
  bool has_explicit_port;
  /**
   */
} connection_endpoint_t;

/**
 * @brief For connection endpoint, this is the live record that ties `protocol`,
 * `port`, `has_explicit_port` together. The owning code creates it, updates it
 * while work is active, and releases its handles and pointed-to storage before
 * freeing the record. Resolve an input string into a normalized TCP or
 * WebSocket endpoint.
 *
 * Supported inputs:
 * - ws://host[:port]
 * - wss://host[:port]
 * - tcp://host[:port]
 * - quic://host[:port]
 * - bare hostnames or host:port pairs
 *
 * Bare hostnames are treated as TCP endpoints and use default_port when the
 * input does not specify a port.
 */
ASCIICHAT_API asciichat_error_t
connection_endpoint_resolve(const char *input, uint16_t default_port,
                            connection_endpoint_t *endpoint_out);

/** Build an equivalent endpoint URL with an explicitly overridden port. */
ASCIICHAT_API asciichat_error_t connection_endpoint_override_port(const char *input,
                                                    uint16_t port, char *output,
                                                    size_t output_size);

const char *
connection_endpoint_protocol_name(connection_endpoint_protocol_t protocol);

#ifdef __cplusplus
}
#endif

/** @} */
