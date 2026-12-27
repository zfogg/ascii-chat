/**
 * @file
 * @ingroup client_crypto
 */

/**
 * @weakgroup client_crypto
 * @{
 */

#include "crypto.h"
#include "connection_internal.h"
#include "server.h"
#include <ascii-chat/crypto/discovery_keys.h>
#include <ascii-chat/crypto/handshake/client.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/network/acip/acds_client.h>
#include <ascii-chat/network/connection_endpoint.h>
#include <ascii-chat/tui/notice.h>
#include <ascii-chat/util/endian.h>
#include <options/options.h>

/* Security storage and initialization belong to the shared connection owner.
 * This module retains CLI discovery identity verification. */
asciichat_error_t client_crypto_init(client_connection_t *connection,
                                     const char *password) {
  asciichat_error_t result =
      network_connection_prepare_security(connection->network, false, password);
  if (result != ASCIICHAT_OK)
    return result;
  connection->crypto_ctx = network_connection_handshake(connection->network);
  connection->crypto_mode = network_connection_crypto_mode(connection->network);
  result = client_connection_checkpoint("crypto");
  if (result != ASCIICHAT_OK)
    return result;
  // If --require-client-verify is set, perform ACDS session lookup for server
  // identity
  if (GET_OPTION(require_client_verify) &&
      strlen(GET_OPTION(session_string)) > 0) {
    log_debug("--require-client-verify enabled: performing ACDS session lookup "
              "for '%s'",
              GET_OPTION(session_string));

    // Connect to the discovery service URL; an explicit URL port overrides the
    // default.
    acds_client_config_t acds_config;
    acds_client_config_init_defaults(&acds_config);
    char discovery_url[URL_BUFFER_SIZE];
    const char *discovery_service = GET_OPTION(discovery_server);
    if (GET_OPTION(discovery_port) != ACIP_DISCOVERY_DEFAULT_PORT) {
      asciichat_error_t override_result = connection_endpoint_override_port(
          discovery_service, (uint16_t)GET_OPTION(discovery_port),
          discovery_url, sizeof(discovery_url));
      if (override_result != ASCIICHAT_OK)
        return SET_ERRNO(ERROR_USAGE, "Invalid --discovery-service URL for "
                                      "--discovery-service-port override");
      discovery_service = discovery_url;
    }
    SAFE_STRNCPY(acds_config.server_address, discovery_service,
                 sizeof(acds_config.server_address));
    acds_config.server_port = ACIP_DISCOVERY_DEFAULT_PORT;
    acds_config.timeout_ms = 5 * MS_PER_SEC_INT;
    acds_config.identity_key = GET_OPTION(encrypt_key);

    // Authenticate discovery before trusting the identity returned by lookup.
    const char *key_spec = GET_OPTION(discovery_service_key);
    uint8_t acds_server_key[ED25519_PUBLIC_KEY_SIZE];
    bool acds_server_key_set = false;
    if (!GET_OPTION(discovery_insecure) || key_spec[0]) {
      connection_endpoint_t endpoint = {0};
      asciichat_error_t endpoint_result = connection_endpoint_resolve(
          acds_config.server_address, acds_config.server_port, &endpoint);
      if (endpoint_result != ASCIICHAT_OK)
        return SET_ERRNO(ERROR_USAGE, "Invalid --discovery-service URL");
      log_debug("Verifying ACDS server key for %s...", endpoint.host);
      asciichat_error_t verify_result = discovery_keys_verify(
          endpoint.host, key_spec[0] ? key_spec : NULL, acds_server_key);
      if (verify_result != ASCIICHAT_OK) {
        NOTICE(DANGER, "ACDS VERIFICATION FAILED",
               "ACDS key verification failed for %s", endpoint.host);
        return SET_ERRNO(ERROR_CRYPTO_AUTH,
                         "Cannot verify discovery host identity");
      }
      acds_server_key_set = true;
      log_debug("ACDS server key verified successfully");
    }

    acds_client_t acds_client;
    asciichat_error_t acds_result =
        acds_server_key_set
            ? acds_client_connect_verified(&acds_client, &acds_config,
                                           acds_server_key,
                                           key_spec[0] ? key_spec : NULL)
            : acds_client_connect(&acds_client, &acds_config);
    if (acds_result != ASCIICHAT_OK) {
      log_error("Failed to connect to ACDS server at %s",
                acds_config.server_address);
      return SET_ERRNO(ERROR_CRYPTO_AUTH,
                       "Cannot verify discovery host identity");
    }

    // Perform SESSION_LOOKUP to get server's identity
    acds_session_lookup_result_t lookup_result;
    acds_result = acds_session_lookup(&acds_client, GET_OPTION(session_string),
                                      &lookup_result);
    acds_client_disconnect(&acds_client);

    if (acds_result != ASCIICHAT_OK || !lookup_result.found) {
      log_error("ACDS session lookup failed for '%s': %s",
                GET_OPTION(session_string),
                lookup_result.found ? "session not found" : "lookup error");
      return SET_ERRNO(ERROR_CRYPTO_AUTH,
                       "Cannot verify discovery host identity");
    }

    // Convert server's Ed25519 public key (32 bytes) to hex string
    char server_key_hex[HEX_STRING_SIZE_32]; // 32 bytes * 2 + null terminator
    for (size_t i = 0; i < 32; i++) {
      SAFE_SNPRINTF(&server_key_hex[i * 2], 3, "%02x",
                    lookup_result.host_pubkey[i]);
    }
    server_key_hex[64] = '\0';

    // Set expected server key for verification during handshake
    connection->crypto_ctx->verify_server_key = true;
    SAFE_STRNCPY(connection->crypto_ctx->expected_server_key, server_key_hex,
                 sizeof(connection->crypto_ctx->expected_server_key) - 1);
    log_debug(
        "ACDS session lookup succeeded - server identity will be verified");
    log_debug("Expected server key (from ACDS): %s", server_key_hex);
  }

  return ASCIICHAT_OK;
}

/** @} */
