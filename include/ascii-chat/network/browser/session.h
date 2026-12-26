/**
 * @weakgroup wasm_bindings
 * @{
 */

/**
 * @file
 * @ingroup wasm_bindings
 */

/** Browser-facing ACIP session built on the shared transport and security code.
 */
#pragma once

#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct browser_session browser_session_t;
struct browser_transport;

#ifdef __cplusplus
extern "C" {
#endif

ASCIICHAT_API browser_session_t *
browser_session_create(bool server, int encryption, const char *password,
                       const uint8_t *identity, const uint8_t *expected_key);
ASCIICHAT_API asciichat_error_t browser_session_start(browser_session_t *peer);
ASCIICHAT_API void browser_session_set_connected(browser_session_t *peer,
                                                 bool connected);
ASCIICHAT_API void browser_session_destroy(browser_session_t *peer);
ASCIICHAT_API bool browser_session_ready(browser_session_t *peer);
/** Borrow the peer's transport for caller-driven record operations. */
ASCIICHAT_API struct browser_transport *
browser_session_transport(browser_session_t *peer);
ASCIICHAT_API size_t
browser_session_queued_bytes(const browser_session_t *peer);
ASCIICHAT_API bool browser_session_writable(const browser_session_t *peer,
                                            size_t additional_bytes);
const char *browser_session_error(browser_session_t *peer);
ASCIICHAT_API asciichat_error_t browser_session_send(browser_session_t *peer,
                                                     const void *data,
                                                     size_t length);
ASCIICHAT_API asciichat_error_t browser_session_receive(browser_session_t *peer,
                                                        const void *data,
                                                        size_t length);
ASCIICHAT_API const void *browser_session_output_data(browser_session_t *peer);
ASCIICHAT_API size_t browser_session_output_size(browser_session_t *peer);
ASCIICHAT_API void browser_session_output_pop(browser_session_t *peer);
ASCIICHAT_API const void *
browser_session_received_data(browser_session_t *peer);
ASCIICHAT_API size_t browser_session_received_size(browser_session_t *peer);
ASCIICHAT_API asciichat_error_t browser_session_tick(browser_session_t *peer);
ASCIICHAT_API asciichat_error_t
browser_session_quic_begin(browser_session_t *peer);
asciichat_error_t browser_session_security_init(browser_session_t *peer);
asciichat_error_t browser_session_security_packet(
    browser_session_t *peer, bool seal, uint32_t channel, uint32_t delivery,
    const uint8_t *packet, size_t length, uint8_t *output, size_t capacity,
    size_t *out_length, uint64_t *sequence);
asciichat_error_t browser_session_security_tick(browser_session_t *peer);
asciichat_error_t browser_session_security_output(browser_session_t *peer,
                                                  uint8_t *output,
                                                  size_t capacity,
                                                  size_t *length,
                                                  uint32_t *channel);
double browser_session_security_epoch(browser_session_t *peer);

#ifdef __cplusplus
}
#endif

/** @} */
