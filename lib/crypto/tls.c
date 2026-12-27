/** @file tls.c
 * @brief Shared native TLS credential loading and validation.
 */

#include "tls.h"

#include <ascii-chat/common.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <string.h>
#include <sys/stat.h>

static const char *pem_start(const char *source) {
  return source + strspn(source, " \t\r\n");
}

static bool tls_value_is_pem(const char *source) {
  return source && strncmp(pem_start(source), "-----BEGIN ",
                           sizeof("-----BEGIN ") - 1) == 0;
}

/** Close the file with BIO_free when the source is a path. */
static BIO *open_pem(const char *source) {
  if (tls_value_is_pem(source))
    return BIO_new_mem_buf(pem_start(source), -1);

  struct stat info;
  if (stat(source, &info) != 0 || !S_ISREG(info.st_mode))
    return NULL;
  return BIO_new_file(source, "rb");
}

static int tls_password_callback(char *buffer, int capacity, int writing,
                                 void *data) {
  (void)writing;
  const char *password = data;
  if (!password || capacity <= 0)
    return 0;
  const size_t length = strlen(password);
  if (length >= (size_t)capacity)
    return 0;
  memcpy(buffer, password, length + 1);
  return (int)length;
}

static asciichat_error_t load_certificates(SSL_CTX *context, const char *source,
                                           bool trust_anchors) {
  const char *option = trust_anchors ? "--tls-ca-cert" : "--tls-cert";
  ERR_clear_error();
  BIO *bio = open_pem(source);
  if (!bio)
    return SET_ERRNO(ERROR_CONFIG,
                     "%s requires a readable PEM file or inline PEM", option);
  STACK_OF(X509_INFO) *entries =
      PEM_X509_INFO_read_bio(bio, NULL, tls_password_callback, NULL);
  BIO_free(bio);
  if (!entries)
    return SET_ERRNO(ERROR_CRYPTO, "%s is not a valid PEM certificate bundle",
                     option);

  bool valid = true;
  bool has_certificate = false;
  X509_STORE *store = SSL_CTX_get_cert_store(context);
  for (int i = 0; i < sk_X509_INFO_num(entries) && valid; ++i) {
    const X509_INFO *entry = sk_X509_INFO_value(entries, i);
    if (entry->x_pkey) {
      valid = false;
      break;
    }
    if (entry->x509) {
      if (trust_anchors)
        valid = X509_STORE_add_cert(store, entry->x509) == 1;
      else if (has_certificate)
        valid = SSL_CTX_add1_chain_cert(context, entry->x509) == 1;
      else
        valid = SSL_CTX_use_certificate(context, entry->x509) == 1;
      has_certificate = true;
    }
    if (valid && entry->crl && trust_anchors)
      valid = X509_STORE_add_crl(store, entry->crl) == 1;
  }
  sk_X509_INFO_pop_free(entries, X509_INFO_free);
  if (!valid || !has_certificate)
    return SET_ERRNO(ERROR_CRYPTO, "%s is not a valid PEM certificate bundle",
                     option);
  return ASCIICHAT_OK;
}

asciichat_error_t tls_load_server_credentials(SSL_CTX *context,
                                              const char *certificate,
                                              const char *key,
                                              const char *password) {
  if (certificate) {
    asciichat_error_t result = load_certificates(context, certificate, false);
    if (result != ASCIICHAT_OK)
      return result;
  }
  if (key) {
    ERR_clear_error();
    BIO *bio = open_pem(key);
    if (!bio)
      return SET_ERRNO(ERROR_CONFIG,
                       "--tls-key requires a readable PEM file or inline PEM");
    EVP_PKEY *private_key = PEM_read_bio_PrivateKey(
        bio, NULL, tls_password_callback, (void *)password);
    BIO_free(bio);
    if (!private_key)
      return SET_ERRNO(ERROR_CRYPTO,
                       "Cannot decode --tls-key with the supplied password");
    const bool installed = SSL_CTX_use_PrivateKey(context, private_key) == 1;
    EVP_PKEY_free(private_key);
    if (!installed)
      return SET_ERRNO(ERROR_CRYPTO,
                       "Cannot use --tls-key with the TLS certificate");
  }
  if (certificate && key && SSL_CTX_check_private_key(context) != 1)
    return SET_ERRNO(ERROR_CRYPTO, "--tls-key does not match --tls-cert");
  return ASCIICHAT_OK;
}

asciichat_error_t tls_load_ca_certificates(SSL_CTX *context,
                                           const char *source) {
  if (source)
    return load_certificates(context, source, true);
  return SSL_CTX_set_default_verify_paths(context) == 1
             ? ASCIICHAT_OK
             : SET_ERRNO(ERROR_CRYPTO, "Cannot load system TLS trust roots");
}

asciichat_error_t tls_validate_credentials(const char *certificate,
                                           const char *key,
                                           const char *password,
                                           const char *ca_source) {
  if (!certificate && !key && !ca_source)
    return ASCIICHAT_OK;
  if (!!certificate != !!key)
    return SET_ERRNO(ERROR_CONFIG,
                     "--tls-cert and --tls-key must both be provided");
  SSL_CTX *context = SSL_CTX_new(TLS_method());
  if (!context)
    return SET_ERRNO(ERROR_CRYPTO, "Cannot initialize TLS validation");
  asciichat_error_t result =
      tls_load_server_credentials(context, certificate, key, password);
  if (result == ASCIICHAT_OK && ca_source)
    result = tls_load_ca_certificates(context, ca_source);
  SSL_CTX_free(context);
  return result;
}
