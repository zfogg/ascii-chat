#pragma once

#include <ascii-chat/asciichat_errno.h>
#include <stdbool.h>

typedef struct ssl_ctx_st SSL_CTX;

/** Load PEM server credentials from files or inline text. */
asciichat_error_t tls_load_server_credentials(SSL_CTX *context,
                                              const char *certificate,
                                              const char *key,
                                              const char *password);

/** Load trust anchors from a PEM file or inline text. NULL uses system trust.
 */
asciichat_error_t tls_load_ca_certificates(SSL_CTX *context,
                                           const char *source);

/** Validate configured TLS inputs using the transport's credential loaders. */
asciichat_error_t tls_validate_credentials(const char *certificate,
                                           const char *key,
                                           const char *password,
                                           const char *ca_source);
