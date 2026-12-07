#pragma once

/**
 * @file
 * @ingroup util
 */

/**
 * @brief 🌐 Production-Grade URL Validation and Parsing
 * @addtogroup util
 * @{
 *
 * This header provides robust URL validation and parsing using PCRE2 regular
 * expressions. Based on the production-grade HTTP(S) URL regex by Diego Perini
 * (MIT License), extended for WebSocket.
 *
 * CORE FEATURES:
 * ==============
 * - Production-grade HTTP(S), WebSocket, and TCP URL validation via PCRE2
 * - Comprehensive URL parsing (extract scheme, host, port, path)
 * - Scheme support: http, https, ws, wss, tcp (case-insensitive)
 * - IPv4, IPv6, and hostname support (localhost, bare hosts, FQDNs)
 * - Private IP filtering (10.x, 172.16-31.x, 192.168.x, 127.x, 169.254.x)
 * - JIT-compiled regex for 10-100x performance boost
 * - Input validation and error reporting
 * - Consistent error codes (asciichat_error_t)
 * - Memory-safe operations
 *
 * USAGE EXAMPLES:
 * ===============
 * Fast validation only (bool return):
 * @code
 * if (url_is_valid("https://github.com/user/repo")) {
 *     // URL is valid and can be safely used
 * }
 * @endcode
 *
 * Full parsing (extract components):
 * @code
 * url_parts_t parts = {0};
 * if (url_parse("https://api.github.com:443/users", &parts) == ASCIICHAT_OK) {
 *     printf("scheme: %s, host: %s, port: %d, path: %s\\n",
 *            parts.scheme, parts.host, parts.port, parts.path);
 *     url_parts_destroy(&parts);
 * }
 * @endcode
 *
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date February 2026
 */

#include <ascii-chat/api.h>
#include "../asciichat_errno.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Convert a UTF-8 DNS hostname to its canonical ASCII form using ICU UTS #46.
 * Underscore hostnames remain accepted for local-service compatibility.
 * Nontransitional processing preserves distinct names such as faß.de and
 * fass.de. Valid IP literals are copied unchanged. Capacity includes NUL;
 * output is unchanged on error. DNS label/name limits apply after conversion.
 * URL paths are not processed. */
asciichat_error_t hostname_to_ascii(const char *hostname, char *output,
                                    size_t capacity);

/**
 * @brief Structure containing parsed URL components
 * @brief Structure containing parsed URL components
 * @note All string fields are allocated with SAFE_MALLOC() and must be freed by
 * caller
 */
typedef struct {
  char *scheme;   ///< Extracted scheme: "http" or "https" (allocated)
  char *userinfo; ///< Optional userinfo (user:pass) - may be NULL (allocated if
                  ///< present)
  char *host;     ///< Canonical ASCII hostname or IP address (allocated)
  char *ipv6;     ///< IPv6 address if host is bracketed IPv6 - may be NULL
                  ///< (allocated if present)
  int port;       ///< Extracted port number (0 if not specified)
  char *path; ///< Extracted path, query, and fragment (allocated if present,
              ///< may be NULL)
} url_parts_t;

/**
 * @brief URL validation using shared parsing and ICU hostname checks
 * @param url Input URL string to validate
 * @return True if URL is valid, false otherwise
 *
 * Validates with the same parser and IDNA checks used by url_parse(), then
 * frees the extracted components.
 *
 * URL ACCEPTANCE CRITERIA:
 * - Scheme: http, https, ws, wss, or tcp (case-insensitive)
 * - Host: Public IPv4, IPv6, localhost, FQDN, or bare hostname
 * - Rejects: Private IPs (10.x, 172.16-31.x, 192.168.x, 127.x, 169.254.x)
 * - Port: Optional, must be 1-65535 if present
 * - Path: Optional, may include query and fragment
 *
 * @par Example
 * @code
 * if (url_is_valid("https://github.com/octocat")) {
 *     // Safe to use URL
 * }
 * @endcode
 *
 * @ingroup util
 */
bool url_is_valid(const char *url);

/**
 * @brief Parse HTTP(S), WebSocket, and TCP URL into components
 * @param url Input URL string to parse
 * @param parts_out Output structure for parsed components (must not be NULL)
 * @return ASCIICHAT_OK on success, error code on failure
 *
 * Validates and parses an HTTP(S), WebSocket, or TCP URL into its component
 * parts using production-grade PCRE2 regex with JIT compilation.
 *
 * URL ACCEPTANCE CRITERIA:
 * - Scheme: http, https, ws, wss, or tcp (case-insensitive)
 * - Host: Public IPv4, IPv6, localhost, FQDN, or bare hostname
 * - Rejects: Private IPs (10.x, 172.16-31.x, 192.168.x, 127.x, 169.254.x)
 * - Port: Optional, 1-65535
 * - Path/Query/Fragment: Optional
 *
 * EXTRACTED COMPONENTS:
 * - scheme: "http", "https", "ws", "wss", or "tcp" (always present)
 * - host: Hostname, IPv4, or IPv6 (always present)
 * - port: Port number (0 if not specified)
 * - userinfo: user:pass@ prefix (NULL if not present)
 * - ipv6: IPv6 address (NULL unless host is bracketed IPv6)
 * - path: Path, query, and fragment (NULL if not present)
 *
 * MEMORY MANAGEMENT:
 * - All allocated strings must be freed using url_parts_destroy(parts_out)
 * - Do NOT use SAFE_FREE() on individual fields - use url_parts_destroy()
 *
 * @note Returns ERROR_INVALID_PARAM if URL format is invalid
 * @note Returns ERROR_MEMORY if allocation fails
 *
 * @par Example
 * @code
 * url_parts_t parts = {0};
 * if (url_parse("https://user:pass@example.com:8443/api/v1?key=val#section",
 * &parts) == ASCIICHAT_OK) { printf("Host: %s, Port: %d, Path: %s\\n",
 * parts.host, parts.port, parts.path); url_parts_destroy(&parts);
 * }
 * @endcode
 *
 * @ingroup util
 */
asciichat_error_t url_parse(const char *url, url_parts_t *parts_out);

/**
 * @brief Free parsed URL components
 * @param parts Pointer to url_parts_t structure to free
 *
 * Safely frees all allocated string fields in a url_parts_t structure.
 * Safe to call multiple times on same structure.
 *
 * @par Example
 * @code
 * url_parts_t parts = {0};
 * url_parse("https://example.com", &parts);
 * // Use parts...
 * url_parts_destroy(&parts);
 * // All internal strings are freed, parts is zeroed
 * @endcode
 *
 * @ingroup util
 */
void url_parts_destroy(url_parts_t *parts);

/**
 * @brief Check if URL scheme is WebSocket (ws or wss)
 * @param scheme Scheme string to check (case-insensitive)
 * @return True if scheme is "ws" or "wss", false otherwise
 *
 * Utility function to determine if a parsed URL is a WebSocket URL.
 *
 * @par Example
 * @code
 * url_parts_t parts = {0};
 * if (url_parse("wss://example.com:443", &parts) == ASCIICHAT_OK) {
 *     if (url_is_websocket_scheme(parts.scheme)) {
 *         // Handle WebSocket connection
 *     }
 *     url_parts_destroy(&parts);
 * }
 * @endcode
 *
 * @ingroup util
 */
bool url_is_websocket_scheme(const char *scheme);

/**
 * @brief Check if a URL string is a valid WebSocket URL
 * @param url URL string to validate
 * @return True if URL is valid and has WebSocket scheme (ws or wss), false
 * otherwise
 *
 * Parses a URL and checks if it has a WebSocket scheme. This is the primary
 * function for WebSocket URL validation - use this instead of manually calling
 * url_parse() and url_is_websocket_scheme().
 *
 * @par Example
 * @code
 * if (url_is_websocket("wss://example.com:443")) {
 *     // Safe to use as WebSocket URL
 *     connection_attempt_websocket(&ctx, "wss://example.com:443");
 * } else if (url_is_valid(address)) {
 *     // Use regular HTTP(S) transport
 * }
 * @endcode
 *
 * @ingroup util
 */
ASCIICHAT_API bool url_is_websocket(const char *url);

/**
 * @brief Quick check if a string is a WebSocket URL
 * @param url String to check
 * @return True if string starts with ws:// or wss://, false otherwise
 *
 * Fast check without full URL parsing. Useful for determining transport type.
 *
 * @par Example
 * @code
 * if (url_looks_like_websocket("wss://example.com:443")) {
 *     // Use WebSocket transport
 * } else if (url_is_valid(address)) {
 *     // Use regular HTTP(S) transport
 * }
 * @endcode
 *
 * @ingroup util
 */
ASCIICHAT_API bool url_looks_like_websocket(const char *url);

/**
 * @brief Check if URL scheme is TCP
 * @param scheme Scheme string to check (case-insensitive)
 * @return True if scheme is "tcp", false otherwise
 *
 * Utility function to determine if a parsed URL is a TCP URL.
 *
 * @par Example
 * @code
 * url_parts_t parts = {0};
 * if (url_parse("tcp://example.com:5000", &parts) == ASCIICHAT_OK) {
 *     if (url_is_tcp_scheme(parts.scheme)) {
 *         // Handle TCP connection
 *     }
 *     url_parts_destroy(&parts);
 * }
 * @endcode
 *
 * @ingroup util
 */
bool url_is_tcp_scheme(const char *scheme);

/**
 * @brief Check if a URL string is a valid TCP URL
 * @param url URL string to validate
 * @return True if URL is valid and has TCP scheme, false otherwise
 *
 * Parses a URL and checks if it has a TCP scheme. This is the primary
 * function for TCP URL validation - use this instead of manually calling
 * url_parse() and url_is_tcp_scheme().
 *
 * @par Example
 * @code
 * if (url_is_tcp("tcp://example.com:5000")) {
 *     // Safe to use as TCP URL
 *     connection_attempt_tcp(&ctx, "tcp://example.com:5000");
 * } else if (url_is_valid(address)) {
 *     // Use regular HTTP(S) transport
 * }
 * @endcode
 *
 * @ingroup util
 */
bool url_is_tcp(const char *url);

/**
 * @brief Quick check if a string is a TCP URL
 * @param url String to check
 * @return True if string starts with tcp://, false otherwise
 *
 * Fast check without full URL parsing. Useful for determining transport type.
 *
 * @par Example
 * @code
 * if (url_looks_like_tcp("tcp://example.com:5000")) {
 *     // Use TCP transport
 * } else if (url_is_valid(address)) {
 *     // Use regular HTTP(S) transport
 * }
 * @endcode
 *
 * @ingroup util
 */
bool url_looks_like_tcp(const char *url);

/** Redact URL userinfo and query/fragment values in diagnostic text, in place.
 * Set truncated when the text may end partway through a URL authority. */
void url_redact_diagnostic(char *text, bool truncated);

/** @} */

#ifdef __cplusplus
}
#endif
