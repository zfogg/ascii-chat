/**
 * @file
 * @ingroup network
 * @brief Shared endpoint normalization for TCP and WebSocket connections
 */

/**
 * @weakgroup network
 * @{
 */

#include <ascii-chat/common.h>
#include <ascii-chat/network/connection_endpoint.h>
#include <ascii-chat/util/url.h>

#include <string.h>

const char *
connection_endpoint_protocol_name(connection_endpoint_protocol_t protocol) {
  switch (protocol) {
  case CONNECTION_ENDPOINT_TCP:
    return "TCP";
  case CONNECTION_ENDPOINT_WEBSOCKET:
    return "WebSocket";
  case CONNECTION_ENDPOINT_QUIC:
    return "QUIC";
  default:
    return "Unknown";
  }
}

static asciichat_error_t
connection_endpoint_from_parts(connection_endpoint_t *endpoint_out,
                               const url_parts_t *parts,
                               connection_endpoint_protocol_t protocol,
                               uint16_t default_port, const char *input) {
  if (!endpoint_out || !parts || !parts->host) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid endpoint parse state");
  }

  if (strlen(input) >= sizeof(endpoint_out->input) ||
      strlen(parts->host) >= sizeof(endpoint_out->host)) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Connection endpoint exceeds URL or host storage capacity");
  }

  memset(endpoint_out, 0, sizeof(*endpoint_out));
  endpoint_out->protocol = protocol;
  SAFE_STRNCPY(endpoint_out->input, input, sizeof(endpoint_out->input));
  SAFE_STRNCPY(endpoint_out->host, parts->host, sizeof(endpoint_out->host));
  endpoint_out->port = parts->port > 0 ? (uint16_t)parts->port : default_port;
  endpoint_out->has_explicit_port = parts->port > 0;
  return ASCIICHAT_OK;
}

asciichat_error_t
connection_endpoint_resolve(const char *input, uint16_t default_port,
                            connection_endpoint_t *endpoint_out) {
  if (!input || !*input || !endpoint_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "input or endpoint_out is NULL");
  }

  url_parts_t parts = {0};
  asciichat_error_t result;

  if (strncasecmp(input, "quic://", sizeof("quic://") - 1) == 0) {
    char rewritten[URL_BUFFER_SIZE];
    if (strlen(input) - 1 >= sizeof(rewritten))
      return SET_ERRNO(ERROR_INVALID_PARAM, "QUIC endpoint is too long");
    SAFE_SNPRINTF(rewritten, sizeof(rewritten), "tcp://%s", input + 7);
    result = url_parse(rewritten, &parts);
    if (result != ASCIICHAT_OK)
      return result;
    if (parts.userinfo || (parts.path && *parts.path)) {
      url_parts_destroy(&parts);
      return SET_ERRNO(
          ERROR_INVALID_PARAM,
          "QUIC endpoint must not include user information or a path");
    }
    result = connection_endpoint_from_parts(
        endpoint_out, &parts, CONNECTION_ENDPOINT_QUIC, default_port, input);
    if (result == ASCIICHAT_OK && parts.ipv6)
      SAFE_STRNCPY(endpoint_out->host, parts.ipv6, sizeof(endpoint_out->host));
    url_parts_destroy(&parts);
    return result;
  }

  if (url_is_websocket(input)) {
    result = url_parse(input, &parts);
    if (result != ASCIICHAT_OK) {
      return result;
    }
    result = connection_endpoint_from_parts(endpoint_out, &parts,
                                            CONNECTION_ENDPOINT_WEBSOCKET,
                                            default_port, input);
    url_parts_destroy(&parts);
    return result;
  }

  if (url_is_tcp(input)) {
    result = url_parse(input, &parts);
    if (result != ASCIICHAT_OK) {
      return result;
    }
    result = connection_endpoint_from_parts(
        endpoint_out, &parts, CONNECTION_ENDPOINT_TCP, default_port, input);
    url_parts_destroy(&parts);
    return result;
  }

  /* Unsupported explicit scheme. Bare hostnames are allowed and have no "://".
   */
  if (strstr(input, "://") != NULL) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Unsupported connection scheme: %s",
                     input);
  }

  result = url_parse(input, &parts);
  if (result != ASCIICHAT_OK) {
    return result;
  }

  result = connection_endpoint_from_parts(
      endpoint_out, &parts, CONNECTION_ENDPOINT_TCP, default_port, input);
  url_parts_destroy(&parts);
  return result;
}

asciichat_error_t connection_endpoint_override_port(const char *input,
                                                    uint16_t port, char *output,
                                                    size_t output_size) {
  if (!input || !*input || !output || output_size == 0 || port == 0)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid endpoint port override");
  url_parts_t parts = {0};
  asciichat_error_t result = url_parse(input, &parts);
  if (result != ASCIICHAT_OK)
    return result;
  const char *host = parts.ipv6 ? parts.ipv6 : parts.host;
  const char *path = parts.path ? parts.path : "";
  bool has_scheme = strstr(input, "://") != NULL;
  const char *scheme = has_scheme ? parts.scheme : "";
  int written = safe_snprintf(
      output, output_size, "%s%s%s%s%s:%u%s", scheme, has_scheme ? "://" : "",
      parts.ipv6 ? "[" : "", host, parts.ipv6 ? "]" : "", (unsigned)port, path);
  url_parts_destroy(&parts);
  if (written < 0 || (size_t)written >= output_size)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Connection endpoint exceeds the port override buffer");
  return ASCIICHAT_OK;
}

/** @} */
