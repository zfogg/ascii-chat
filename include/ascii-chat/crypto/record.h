/**
 * @weakgroup crypto
 * @{
 */

/**
 * @file
 * @ingroup crypto
 */

#pragma once
#include <ascii-chat/api.h>
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/buffer.h>
#include <ascii-chat/crypto/crypto.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The v3 record header is sent in the clear and authenticated as AAD. */
#define CRYPTO_RECORD_HEADER_SIZE 32
#define CRYPTO_RECORD_MAX_PACKET_SIZE (CRYPTO_MAX_PLAINTEXT_SIZE - 24)
#define CRYPTO_RECORD_CHANNELS 3
#define CRYPTO_RECORD_CONTROL_CHANNEL 0
#define CRYPTO_RECORD_RELIABLE 0
#define CRYPTO_RECORD_DATAGRAM 1
#define CRYPTO_RECORD_ANY_CHANNEL UINT_MAX

/** Authenticated records over independent ordered channels and unordered
 * delivery.
 * @brief When code needs to work with crypto record, it keeps `crypto`,
 * `key_epoch`, `last_receive_epoch`, `previous_crypto` here instead of
 * scattering it across globals. Initialization establishes the handles and
 * sizes; teardown must release any allocation, lock, thread, or callback
 * context recorded in those fields. The caller serializes operations and keeps
 * the borrowed crypto context alive. One previous receive epoch survives until
 * each channel crosses its marker. */
typedef struct crypto_record {
  crypto_context_t *crypto;
  uint64_t key_epoch, last_receive_epoch;
  crypto_context_t previous_crypto;
  uint64_t previous_epoch;
  bool previous_valid, pending_prepared,
      previous_allowed[CRYPTO_RECORD_CHANNELS];
  uint64_t send_sequence[CRYPTO_RECORD_CHANNELS][2];
  uint64_t receive_high[CRYPTO_RECORD_CHANNELS][2];
  uint64_t datagram_seen[CRYPTO_RECORD_CHANNELS];
  unsigned last_receive_channel, last_receive_delivery;
  bool server;
} crypto_record_t;

typedef asciichat_error_t (*crypto_record_validate_fn)(void *, unsigned,
                                                       unsigned, const void *,
                                                       size_t);
ASCIICHAT_API asciichat_error_t crypto_record_init(crypto_record_t *, crypto_context_t *,
                                     bool server);
/** Seal a v3 record payload. The caller sends the canonical ACIP encrypted
 * packet header before this payload. Both headers are authenticated. */
ASCIICHAT_API asciichat_error_t crypto_record_seal_into(crypto_record_t *, unsigned channel,
                                          unsigned delivery, const void *,
                                          size_t, uint8_t *, size_t, size_t *);
ASCIICHAT_API asciichat_error_t
crypto_record_seal_into_domain(crypto_record_t *, unsigned channel,
                               unsigned delivery, const void *, size_t,
                               uint8_t *, size_t, size_t *, buffer_domain_t *);
ASCIICHAT_API asciichat_error_t
crypto_record_open_sequence(crypto_record_t *, unsigned channel,
                            unsigned delivery, const void *, size_t, uint8_t **,
                            size_t *, uint64_t *, crypto_record_validate_fn,
                            void *);
ASCIICHAT_API asciichat_error_t crypto_record_prepare_epoch(crypto_record_t *);
ASCIICHAT_API asciichat_error_t crypto_record_commit_epoch(crypto_record_t *);
ASCIICHAT_API asciichat_error_t crypto_record_retire_epoch_flow(crypto_record_t *,
                                                  unsigned channel,
                                                  uint64_t epoch);
ASCIICHAT_API void crypto_record_cleanup(crypto_record_t *);

#ifdef __cplusplus
}
#endif

/** @} */
