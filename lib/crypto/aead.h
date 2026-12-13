#pragma once

#include <ascii-chat/crypto/crypto.h>

/* The record layer supplies the complete authenticated header. */
crypto_result_t crypto_encrypt_aad(crypto_context_t *ctx,
                                   const uint8_t *plaintext,
                                   size_t plaintext_len, uint8_t *ciphertext,
                                   size_t capacity, size_t *written,
                                   const uint8_t *aad, size_t aad_len);
crypto_result_t crypto_decrypt_aad(crypto_context_t *ctx,
                                   const uint8_t *ciphertext,
                                   size_t ciphertext_len, uint8_t *plaintext,
                                   size_t capacity, size_t *written,
                                   const uint8_t *aad, size_t aad_len);
