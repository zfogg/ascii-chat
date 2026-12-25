#include "../../catch2_c_assertions.h"
#include "client/connection_internal.h"
#include "client/crypto.h"
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/util/endian.h>
#include <sodium.h>
#include <string.h>

#include <ascii-chat/crypto/discovery_keys.h>
#include <ascii-chat/network/acip/acds_client.h>
static bool startup_connect_fails, startup_lookup_fails,
    startup_session_missing, startup_key_fails, startup_checkpoint_fails;
static unsigned startup_connects, startup_disconnects, startup_lookups,
    startup_verifications;
static acds_client_config_t startup_observed;
static bool startup_key_pinned;
static uint8_t startup_pinned_key[ED25519_PUBLIC_KEY_SIZE];
static const char *startup_key_reference;
static asciichat_error_t
crypto_discovery_connect(acds_client_t *client,
                         const acds_client_config_t *config) {
  (void)client;
  ++startup_connects;
  startup_observed = *config;
  return startup_connect_fails ? ERROR_NETWORK : ASCIICHAT_OK;
}
static asciichat_error_t
crypto_discovery_connect_verified(acds_client_t *client,
                                  const acds_client_config_t *config,
                                  const uint8_t *key, const char *reference) {
  startup_key_pinned = true;
  memcpy(startup_pinned_key, key, sizeof(startup_pinned_key));
  startup_key_reference = reference;
  return crypto_discovery_connect(client, config);
}
static void crypto_discovery_disconnect(acds_client_t *client) {
  (void)client;
  ++startup_disconnects;
}
static asciichat_error_t
crypto_discovery_lookup(acds_client_t *client, const char *name,
                        acds_session_lookup_result_t *result) {
  (void)client;
  REQUIRE(strcmp((name), ("river-cloud-tree")) == 0);
  ++startup_lookups;
  memset(result, 0, sizeof(*result));
  result->found = !startup_session_missing;
  for (unsigned i = 0; i < 32; ++i)
    result->host_pubkey[i] = (uint8_t)i;
  return startup_lookup_fails ? ERROR_NETWORK : ASCIICHAT_OK;
}
static asciichat_error_t
crypto_discovery_verify(const char *host, const char *path, uint8_t key[32]) {
  REQUIRE(strcmp((host), ("127.0.0.2")) == 0);
  REQUIRE(path == NULL || strcmp(path, "fixture-discovery-key") == 0);
  ++startup_verifications;
  memset(key, 0x42, 32);
  return startup_key_fails ? ERROR_CRYPTO_AUTH : ASCIICHAT_OK;
}
#define acds_client_connect crypto_discovery_connect
#define acds_client_connect_verified crypto_discovery_connect_verified
#define acds_client_disconnect crypto_discovery_disconnect
#define acds_session_lookup crypto_discovery_lookup
#define discovery_keys_verify crypto_discovery_verify
#include "../../../src/client/crypto.c"
#undef acds_client_connect
#undef acds_client_connect_verified
#undef acds_client_disconnect
#undef acds_session_lookup
#undef discovery_keys_verify
static network_connection_t *startup_owner;
static socket_t startup_listener = INVALID_SOCKET_VALUE;

static client_connection_t connection;
static crypto_handshake_context_t local, peer;

// The client adapter borrows its transport from the connection owner.
asciichat_error_t client_connection_checkpoint(const char *stage) {
  REQUIRE(strcmp((stage), ("crypto")) == 0);
  return startup_checkpoint_fails ? ERROR_THREAD : ASCIICHAT_OK;
}

static const acip_transport_methods_t methods = {0};
static acip_transport_t transport = {.methods = &methods};

void crypto_client_crypto_test_setup(void) {
  startup_key_pinned = false;
  startup_key_reference = NULL;
  memset(startup_pinned_key, 0, sizeof(startup_pinned_key));
  log_init(NULL, LOG_DEV, false, false);
  log_set_terminal_output(false);
  REQUIRE((options_state_init()) == (ASCIICHAT_OK));
  REQUIRE((crypto_init(&local.crypto_ctx)) == (CRYPTO_OK));
  REQUIRE((crypto_init(&peer.crypto_ctx)) == (CRYPTO_OK));
  REQUIRE((crypto_set_peer_public_key(
              &local.crypto_ctx, peer.crypto_ctx.public_key)) == (CRYPTO_OK));
  REQUIRE((crypto_set_peer_public_key(
              &peer.crypto_ctx, local.crypto_ctx.public_key)) == (CRYPTO_OK));
  local.state = peer.state = CRYPTO_HANDSHAKE_READY;
  local.crypto_ctx.handshake_complete = peer.crypto_ctx.handshake_complete =
      true;
  local.crypto_ctx.rekey_last_time = peer.crypto_ctx.rekey_last_time = 0;
  connection.crypto_ctx = &local;
  connection.crypto_mode = ACIP_CRYPTO_ENCRYPT;
  atomic_ptr_store(&connection.transport, &transport);
}
void crypto_client_crypto_test_teardown(void) {
  network_connection_destroy(&startup_owner);
  if (startup_listener != INVALID_SOCKET_VALUE)
    socket_close(startup_listener);
  crypto_handshake_destroy(&local);
  crypto_handshake_destroy(&peer);
  options_state_destroy();
  CLEAR_ERRNO_ALL();
  log_destroy();
}
static void startup_security(bool verify_key) {
  options_t *v = SAFE_MALLOC(sizeof(*v), options_t *);
  *v = *options_get();
  v->require_client_verify = true;
  SAFE_STRNCPY(v->session_string, "river-cloud-tree",
               sizeof(v->session_string));
  SAFE_STRNCPY(v->discovery_server, "127.0.0.2", sizeof(v->discovery_server));
  v->discovery_port = 27002;
  v->discovery_insecure = !verify_key;
  if (verify_key)
    SAFE_STRNCPY(v->discovery_service_key, "fixture-discovery-key",
                 sizeof(v->discovery_service_key));
  REQUIRE((options_state_set(v)) == (ASCIICHAT_OK));
  SAFE_FREE(v);
  REQUIRE((socket_init()) == (ASCIICHAT_OK));
  startup_listener =
      socket_create("crypto-startup-listener", AF_INET, SOCK_STREAM, 0);
  REQUIRE((startup_listener) != (INVALID_SOCKET_VALUE));
  struct sockaddr_in address = {.sin_family = AF_INET,
                                .sin_addr.s_addr =
                                    HOST_TO_NET_U32(INADDR_LOOPBACK)};
  REQUIRE((socket_bind(startup_listener, (struct sockaddr *)&address,
                       sizeof(address))) == (0));
  REQUIRE((socket_listen(startup_listener, 1)) == (0));
  socklen_t length = sizeof(address);
  REQUIRE((socket_getsockname(startup_listener, (struct sockaddr *)&address,
                              &length)) == (0));
  network_connect_config_t settings = {.timeout_ms = 1000};
  REQUIRE((network_connection_open("crypto-startup-peer", "127.0.0.1",
                                   NET_TO_HOST_U16(address.sin_port), &settings,
                                   &startup_owner, NULL)) == (ASCIICHAT_OK));
  connection.network = startup_owner;
}
void client_crypto_test_discovery_identity_is_verified_and_bound_to_the_expected_server_key(
    void) {
  startup_security(true);
  REQUIRE((client_crypto_init(&connection, NULL)) == (ASCIICHAT_OK));
  REQUIRE((startup_verifications) == (1));
  REQUIRE((startup_connects) == (1));
  REQUIRE((startup_lookups) == (1));
  REQUIRE((startup_disconnects) == (1));
  REQUIRE(strcmp((startup_observed.server_address), ("127.0.0.2:27002")) == 0);
  REQUIRE((startup_observed.server_port) == (ACIP_DISCOVERY_DEFAULT_PORT));
  REQUIRE((startup_observed.timeout_ms) == (5000));
  REQUIRE(startup_key_pinned);
  REQUIRE(startup_pinned_key[0] == 0x42);
  REQUIRE(strcmp(startup_key_reference, "fixture-discovery-key") == 0);
  REQUIRE((connection.crypto_ctx) ==
          (network_connection_handshake(startup_owner)));
  REQUIRE(connection.crypto_ctx->verify_server_key);
  REQUIRE(strcmp((connection.crypto_ctx->expected_server_key),
                 ("000102030405060708090a0b0c0d0e0f101112131415161718191a1"
                  "b1c1d1e1f")) == 0);
}
void client_crypto_test_automatic_discovery_key_is_pinned_for_lookup(void) {
  startup_security(false);
  options_t *v = SAFE_MALLOC(sizeof(*v), options_t *);
  *v = *options_get();
  v->discovery_insecure = false;
  REQUIRE(options_state_set(v) == ASCIICHAT_OK);
  SAFE_FREE(v);
  REQUIRE(client_crypto_init(&connection, NULL) == ASCIICHAT_OK);
  REQUIRE(startup_verifications == 1);
  REQUIRE(startup_key_pinned);
  REQUIRE(startup_pinned_key[0] == 0x42);
  REQUIRE(startup_key_reference == NULL);
}
void client_crypto_test_failed_discovery_key_verification_does_not_attempt_an_untrusted_lookup(
    void) {
  startup_security(true);
  startup_key_fails = true;
  REQUIRE((client_crypto_init(&connection, NULL)) == (ERROR_CRYPTO_AUTH));
  REQUIRE((startup_verifications) == (1));
  REQUIRE((startup_connects) == (0));
  REQUIRE((startup_lookups) == (0));
  REQUIRE(!(connection.crypto_ctx->verify_server_key));
}
void client_crypto_test_discovery_connection_failure_is_fatal_to_required_identity_verification(
    void) {
  startup_security(false);
  startup_connect_fails = true;
  REQUIRE((client_crypto_init(&connection, NULL)) == (ERROR_CRYPTO_AUTH));
  REQUIRE((startup_connects) == (1));
  REQUIRE((startup_lookups) == (0));
  REQUIRE((startup_disconnects) == (0));
}
void client_crypto_test_failed_discovery_lookup_does_not_publish_an_expected_key(
    void) {
  startup_security(false);
  startup_lookup_fails = true;
  REQUIRE((client_crypto_init(&connection, NULL)) == (ERROR_CRYPTO_AUTH));
  REQUIRE((startup_disconnects) == (1));
  REQUIRE(!(connection.crypto_ctx->verify_server_key));
}
void client_crypto_test_missing_discovery_session_does_not_publish_an_expected_key(
    void) {
  startup_security(false);
  startup_session_missing = true;
  REQUIRE((client_crypto_init(&connection, NULL)) == (ERROR_CRYPTO_AUTH));
  REQUIRE((startup_disconnects) == (1));
  REQUIRE(!(connection.crypto_ctx->verify_server_key));
}
void client_crypto_test_security_preparation_and_checkpoint_failures_do_not_start_identity_lookup(
    void) {
  connection.network = NULL;
  REQUIRE((client_crypto_init(&connection, NULL)) != (ASCIICHAT_OK));
  REQUIRE((startup_connects) == (0));
  startup_security(false);
  startup_checkpoint_fails = true;
  CLEAR_ERRNO_ALL();
  REQUIRE((client_crypto_init(&connection, NULL)) == (ERROR_THREAD));
  REQUIRE((startup_connects) == (0));
  REQUIRE((connection.crypto_ctx) ==
          (network_connection_handshake(startup_owner)));
}
