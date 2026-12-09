/* SQLite3MC codec for authenticated discovery database pages. */
#include <sodium.h>
#include <sqlite3mc_amalgamation.h>
#include <stdint.h>
#include <string.h>

enum {
  PAGE_ONE_HEADER_SIZE = 24,
  PAGE_NONCE_SIZE = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES,
  PAGE_TAG_SIZE = crypto_aead_xchacha20poly1305_ietf_ABYTES,
  PAGE_RESERVED_SIZE = PAGE_NONCE_SIZE + PAGE_TAG_SIZE,
  PAGE_NUMBER_SIZE = 4,
};

static const unsigned char sqlite_header[] = "SQLite format 3";
static const unsigned char page_domain[] = "ascii-chat sqlite xchacha20 v1";

typedef struct {
  unsigned char salt[crypto_pwhash_SALTBYTES];
  unsigned char key[crypto_aead_xchacha20poly1305_ietf_KEYBYTES];
} page_cipher_t;

static void *page_cipher_allocate(sqlite3 *db) {
  (void)db;
  page_cipher_t *cipher = sqlite3_malloc(sizeof(*cipher));
  if (cipher)
    memset(cipher, 0, sizeof(*cipher));
  return cipher;
}

static void page_cipher_free(void *opaque) {
  sodium_memzero(opaque, sizeof(page_cipher_t));
  sqlite3_free(opaque);
}

static void page_cipher_clone(void *destination, void *source) {
  memcpy(destination, source, sizeof(page_cipher_t));
}

static int page_cipher_default(void *opaque) {
  (void)opaque;
  return 0;
}

static int page_cipher_reserved(void *opaque) {
  (void)opaque;
  return PAGE_RESERVED_SIZE;
}

static unsigned char *page_cipher_salt(void *opaque) {
  return ((page_cipher_t *)opaque)->salt;
}

static int page_cipher_key(void *opaque, char *password, int length, int rekey,
                           unsigned char *salt) {
  page_cipher_t *cipher = opaque;
  if (length <= 0 || sodium_init() < 0)
    return SQLITE_ERROR;

  /* The first 16 file bytes store the Argon2id salt. SQLite3MC passes the
   * current salt back during WAL rekeying, where the database header persists
   * until checkpoint. Offline rekey and creation get a fresh salt. */
  if (salt && rekey != 1)
    memcpy(cipher->salt, salt, sizeof(cipher->salt));
  else
    randombytes_buf(cipher->salt, sizeof(cipher->salt));

  /* These are file format constants, independent of libsodium defaults. */
  return crypto_pwhash(cipher->key, sizeof(cipher->key), password,
                       (unsigned long long)length, cipher->salt, 2,
                       64U * 1024U * 1024U, crypto_pwhash_ALG_ARGON2ID13) == 0
             ? SQLITE_OK
             : SQLITE_NOMEM;
}

static size_t page_aad(unsigned char *aad, uint32_t page,
                       const unsigned char *data, size_t header_size) {
  memcpy(aad, page_domain, sizeof(page_domain) - 1);
  size_t offset = sizeof(page_domain) - 1;
  for (size_t i = 0; i < PAGE_NUMBER_SIZE; ++i)
    aad[offset + i] = (unsigned char)(page >> (24U - 8U * i));
  offset += PAGE_NUMBER_SIZE;
  memcpy(aad + offset, data, header_size);
  return offset + header_size;
}

static int page_cipher_encrypt(void *opaque, int page, unsigned char *data,
                               int length, int reserved) {
  page_cipher_t *cipher = opaque;
  const size_t offset = page == 1 ? PAGE_ONE_HEADER_SIZE : 0;
  if (reserved != PAGE_RESERVED_SIZE || length <= reserved + (int)offset)
    return SQLITE_CORRUPT;

  if (page == 1)
    memcpy(data, cipher->salt, sizeof(cipher->salt));
  unsigned char
      aad[sizeof(page_domain) - 1 + PAGE_NUMBER_SIZE + PAGE_ONE_HEADER_SIZE];
  const size_t aad_length = page_aad(aad, (uint32_t)page, data, offset);
  unsigned char *nonce = data + length - reserved;
  randombytes_buf(nonce, PAGE_NONCE_SIZE);
  return crypto_aead_xchacha20poly1305_ietf_encrypt_detached(
             data + offset, nonce + PAGE_NONCE_SIZE, NULL, data + offset,
             (size_t)(length - reserved) - offset, aad, aad_length, NULL, nonce,
             cipher->key) == 0
             ? SQLITE_OK
             : SQLITE_IOERR;
}

static int page_cipher_decrypt(void *opaque, int page, unsigned char *data,
                               int length, int reserved, int hmac_check) {
  page_cipher_t *cipher = opaque;
  const int invalid_page = page == 1 ? SQLITE_NOTADB : SQLITE_CORRUPT;
  const size_t offset = page == 1 ? PAGE_ONE_HEADER_SIZE : 0;
  (void)hmac_check; /* Authentication is mandatory for this cipher. */
  if (reserved != PAGE_RESERVED_SIZE || length <= reserved + (int)offset)
    return invalid_page;

  unsigned char
      aad[sizeof(page_domain) - 1 + PAGE_NUMBER_SIZE + PAGE_ONE_HEADER_SIZE];
  const size_t aad_length = page_aad(aad, (uint32_t)page, data, offset);
  const unsigned char *nonce = data + length - reserved;
  if (crypto_aead_xchacha20poly1305_ietf_decrypt_detached(
          data + offset, NULL, data + offset,
          (size_t)(length - reserved) - offset, nonce + PAGE_NONCE_SIZE, aad,
          aad_length, nonce, cipher->key) != 0)
    return invalid_page;
  if (page == 1)
    memcpy(data, sqlite_header, sizeof(sqlite_header));
  return SQLITE_OK;
}

/* Registered under SQLite's initialization mutex with the built-in ciphers,
 * before any Gotel or application connection can snapshot the cipher list. */
const CipherDescriptor asciichat_xchacha20_cipher = {
    "xchacha20",          page_cipher_allocate, page_cipher_free,
    page_cipher_clone,    page_cipher_default,  page_cipher_default,
    page_cipher_reserved, page_cipher_salt,     page_cipher_key,
    page_cipher_encrypt,  page_cipher_decrypt,
};
