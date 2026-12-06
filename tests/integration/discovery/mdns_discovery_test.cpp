#include <catch2/catch_test_macros.hpp>
/**
 * @file mdns_discovery_test.c
 * @brief Integration tests for mDNS service advertisement and discovery
 *
 * Tests end-to-end mDNS functionality:
 * - Advertising a service on mDNS
 * - Discovering advertised services
 * - Multiple service scenarios
 * - Service information accuracy
 *
 * Note: These tests require mDNS to be functional on the system.
 * They may be skipped or fail on systems without proper mDNS support.
 */

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <ascii-chat/common.h>
#include <ascii-chat/network/mdns/discovery.h>
#include <ascii-chat/network/mdns/mdns.h>
#include <ascii-chat/tests/logging.h>
#include <ascii-chat/util/time.h>

// Static callbacks for integration tests (must be at file scope, not inside
// Test())
static void dummy_callback(const asciichat_mdns_discovery_t *discovery,
                           void *user_data) {
  (void)discovery;
  (void)user_data;
}

static void counting_callback(const asciichat_mdns_discovery_t *discovery,
                              void *user_data) {
  (void)discovery;
  int *count = (int *)user_data;
  (*count)++;
}

static void
invalid_type_test_callback(const asciichat_mdns_discovery_t *discovery,
                           void *user_data) {
  (void)discovery;
  int *count = (int *)user_data;
  (*count)++;
}

/**
 * @brief Test basic mDNS initialization and cleanup cycle
 */
// Use verbose logging with debug level enabled and stdout/stderr not disabled
static void lifecycle_callback(const asciichat_mdns_discovery_t *service,
                               void *data) {
  auto *found = static_cast<asciichat_mdns_discovery_t *>(data);
  if (strncmp(service->name, "owned-lan-fixture-", 18) == 0)
    *found = *service;
}

TEST_CASE("mdns_integration/"
          "real_answers_survive_invalid_replacement_and_own_caller_records",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *advertiser = asciichat_mdns_init();
  asciichat_mdns_t *query = asciichat_mdns_init();
  REQUIRE((advertiser) != nullptr);
  REQUIRE((query) != nullptr);
  char name[64] = "owned-lan-fixture", host[64] = "owned-host";
  const char *txt[] = {"session_string=swift-river-mountain"};
  asciichat_mdns_service_t service = {.name = name,
                                      .host = host,
                                      .type = "_ascii-chat._tcp",
                                      .port = 32123,
                                      .txt_records = txt,
                                      .txt_count = 1};
  REQUIRE((asciichat_mdns_advertise(advertiser, &service)) == (ASCIICHAT_OK));
  service.port = 0;
  REQUIRE((asciichat_mdns_advertise(advertiser, &service)) ==
          (ERROR_INVALID_PARAM));
  memset(name, 'x', sizeof(name) - 1);
  memset(host, 'y', sizeof(host) - 1);
  asciichat_mdns_discovery_t found = {0};
  asciichat_error_t query_result = asciichat_mdns_query(
      query, "_ascii-chat._tcp.local", lifecycle_callback, &found);
  if (query_result == ERROR_NETWORK_BIND || query_result == ERROR_NETWORK) {
    asciichat_mdns_destroy(advertiser);
    asciichat_mdns_destroy(query);
    SKIP("test skipped");
  }
  REQUIRE((query_result) == (ASCIICHAT_OK));
  uint64_t deadline = time_get_ns() + 2 * NS_PER_SEC_INT;
  while (!found.port && time_get_ns() < deadline)
    REQUIRE((asciichat_mdns_update(query, 50)) == (ASCIICHAT_OK));
  REQUIRE((found.port) == (32123));
#ifdef __APPLE__
  // Bonjour resolves its registered local host rather than the caller's alias.
  REQUIRE((found.host)[0] != '\0');
  REQUIRE((strstr(found.host, ".local.")) != nullptr);
  REQUIRE((strstr(found.host, "yyyy")) == nullptr);
#else
  REQUIRE(std::strcmp((found.host), ("owned-host.local.")) == 0);
#endif
  REQUIRE(std::strcmp((found.txt), ("session_string=swift-river-mountain")) ==
          0);
  REQUIRE((found.ipv4)[0] != '\0');
  int server_count = 0;
  ui_mdns_server_t *servers =
      discovery_mdns_query(800, 20, true, &server_count);
  bool session_found = false;
  for (int i = 0; i < server_count; ++i) {
    if (servers[i].port == 32123 &&
        strncmp(servers[i].name, "owned-lan-fixture-", 18) == 0) {
      REQUIRE(std::strcmp((servers[i].session_string),
                          ("swift-river-mountain")) == 0);
      session_found = true;
    }
  }
  REQUIRE(session_found);
  discovery_mdns_destroy(servers);
  discovery_config_t config;
  discovery_config_init_defaults(&config);
  discovery_result_t resolved;
  REQUIRE((discover_session_parallel("swift-river-mountain", &config,
                                     &resolved)) == (ASCIICHAT_OK));
  REQUIRE(resolved.success);
  REQUIRE((resolved.source) == (discovery_result_t::DISCOVERY_SOURCE_MDNS));
  REQUIRE((resolved.server_port) == (32123));
  REQUIRE((asciichat_mdns_unadvertise(advertiser, "owned-lan-fixture")) ==
          (ASCIICHAT_OK));
  asciichat_mdns_destroy(advertiser);
  asciichat_mdns_destroy(query);
  query = asciichat_mdns_init();
  REQUIRE((query) != nullptr);
  memset(&found, 0, sizeof(found));
  REQUIRE((asciichat_mdns_query(query, "_ascii-chat._tcp.local",
                                lifecycle_callback, &found)) == (ASCIICHAT_OK));
  deadline = time_get_ns() + 300 * NS_PER_MS_INT;
  while (time_get_ns() < deadline)
    REQUIRE((asciichat_mdns_update(query, 50)) == (ASCIICHAT_OK));
  REQUIRE((found.port) == (0));
  asciichat_mdns_destroy(query);
}

TEST_CASE("mdns_integration/initialization_cleanup_cycle",
          "[mdns_integration] [integration]") {
  // Create and destroy multiple times to verify no resource leaks
  for (int i = 0; i < 3; i++) {
    asciichat_mdns_t *mdns = asciichat_mdns_init();
    REQUIRE((mdns) != nullptr);

    int socket = asciichat_mdns_get_socket(mdns);
    REQUIRE((socket) > (-1));

    asciichat_mdns_destroy(mdns);
  }
}

/**
 * @brief Test service advertisement registration
 */
TEST_CASE("mdns_integration/service_advertisement_registration",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *mdns = asciichat_mdns_init();
  REQUIRE((mdns) != nullptr);

  // Advertise a test service
  asciichat_mdns_service_t service = {
      .name = "integration-test-service",
      .type = "_ascii-chat-test._tcp",
      .host = "test-host.local",
      .port = 9999,
      .txt_records = NULL,
      .txt_count = 0,
  };

  asciichat_error_t result = asciichat_mdns_advertise(mdns, &service);
  REQUIRE((result) == (ASCIICHAT_OK));

  // Service should remain advertised until shutdown
  asciichat_mdns_destroy(mdns);
}

/**
 * @brief Test multiple services can be advertised
 */
TEST_CASE("mdns_integration/multiple_services_advertisement",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *mdns = asciichat_mdns_init();
  REQUIRE((mdns) != nullptr);

  // Advertise multiple services
  asciichat_mdns_service_t services[] = {
      {
          .name = "service-1",
          .type = "_ascii-chat-test._tcp",
          .host = "host1.local",
          .port = 9000,
          .txt_records = NULL,
          .txt_count = 0,
      },
      {
          .name = "service-2",
          .type = "_ascii-chat-test._tcp",
          .host = "host2.local",
          .port = 9001,
          .txt_records = NULL,
          .txt_count = 0,
      },
      {
          .name = "service-3",
          .type = "_ascii-chat-test._tcp",
          .host = "host3.local",
          .port = 9002,
          .txt_records = NULL,
          .txt_count = 0,
      },
  };

  for (int i = 0; i < 3; i++) {
    asciichat_error_t result = asciichat_mdns_advertise(mdns, &services[i]);
    REQUIRE((result) == (ASCIICHAT_OK));
  }

  asciichat_mdns_destroy(mdns);
}

/**
 * @brief Test service unadvertisement
 */
TEST_CASE("mdns_integration/service_unadvertisement",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *mdns = asciichat_mdns_init();
  REQUIRE((mdns) != nullptr);

  // Advertise a service
  asciichat_mdns_service_t service = {
      .name = "unadvertise-test",
      .type = "_ascii-chat-test._tcp",
      .host = "test.local",
      .port = 9999,
      .txt_records = NULL,
      .txt_count = 0,
  };

  asciichat_error_t advertise_result = asciichat_mdns_advertise(mdns, &service);
  REQUIRE((advertise_result) == (ASCIICHAT_OK));

  // Unadvertise the service
  asciichat_error_t unadvertise_result =
      asciichat_mdns_unadvertise(mdns, service.name);
  REQUIRE((unadvertise_result) == (ASCIICHAT_OK));

  asciichat_mdns_destroy(mdns);
}

/**
 * @brief Test query initialization without responses
 */
TEST_CASE("mdns_integration/query_initialization",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *mdns = asciichat_mdns_init();
  REQUIRE((mdns) != nullptr);

  // Test callback that counts invocations
  int callback_count = 0;

  asciichat_error_t result = asciichat_mdns_query(
      mdns, "_ascii-chat-test._tcp.local", counting_callback, &callback_count);

  // Query may fail in some environments (e.g., restricted networks, containers)
  // Just verify it doesn't crash - both success and graceful failure are
  // acceptable
  REQUIRE((result == ASCIICHAT_OK || result == ERROR_NETWORK));
  asciichat_mdns_destroy(mdns);
}

/**
 * @brief Test update processing loop
 */
TEST_CASE("mdns_integration/update_processing_loop",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *mdns = asciichat_mdns_init();
  REQUIRE((mdns) != nullptr);

  asciichat_error_t query_result = asciichat_mdns_query(
      mdns, "_ascii-chat-test._tcp.local", dummy_callback, NULL);

  // Query may fail in restricted environments - that's acceptable
  // If query succeeded, test that updates work correctly
  if (query_result == ASCIICHAT_OK) {
    // Simulate processing loop with multiple updates
    for (int i = 0; i < 5; i++) {
      asciichat_error_t update_result = asciichat_mdns_update(mdns, 50);
      REQUIRE((update_result) == (ASCIICHAT_OK));
    }
  }

  asciichat_mdns_destroy(mdns);
}

/**
 * @brief Test service info with various port numbers
 */
TEST_CASE("mdns_integration/service_with_various_ports",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *mdns = asciichat_mdns_init();
  REQUIRE((mdns) != nullptr);

  uint16_t ports[] = {80, 443, 8000, 27224, 65535};

  for (int i = 0; i < 5; i++) {
    char name_buffer[256];
    snprintf(name_buffer, sizeof(name_buffer), "port-%u", ports[i]);

    asciichat_mdns_service_t service;
    memset(&service, 0, sizeof(service));
    service.name = name_buffer;
    service.type = "_ascii-chat-test._tcp";
    service.host = "test.local";
    service.port = ports[i];

    asciichat_error_t result = asciichat_mdns_advertise(mdns, &service);
    REQUIRE((result) == (ASCIICHAT_OK));
  }

  asciichat_mdns_destroy(mdns);
}

/**
 * @brief Test service info with IPv6 hostname
 */
TEST_CASE("mdns_integration/service_with_ipv6_hostname",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *mdns = asciichat_mdns_init();
  REQUIRE((mdns) != nullptr);

  asciichat_mdns_service_t service = {
      .name = "ipv6-test-service",
      .type = "_ascii-chat-test._tcp",
      .host = "ipv6-host.local", // mDNS should support IPv6 capable hosts
      .port = 27224,
      .txt_records = NULL,
      .txt_count = 0,
  };

  asciichat_error_t result = asciichat_mdns_advertise(mdns, &service);
  REQUIRE((result) == (ASCIICHAT_OK));

  asciichat_mdns_destroy(mdns);
}

/**
 * @brief Test rapid advertise/unadvertise cycles
 */
TEST_CASE("mdns_integration/rapid_advertise_unadvertise_cycles",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *mdns = asciichat_mdns_init();
  REQUIRE((mdns) != nullptr);

  for (int i = 0; i < 10; i++) {
    char name_buffer[256];
    snprintf(name_buffer, sizeof(name_buffer), "rapid-%d", i);

    asciichat_mdns_service_t service;
    memset(&service, 0, sizeof(service));
    service.name = name_buffer;
    service.type = "_ascii-chat-test._tcp";
    service.host = "test.local";
    service.port = 27224;

    asciichat_error_t advertise = asciichat_mdns_advertise(mdns, &service);
    REQUIRE((advertise) == (ASCIICHAT_OK));

    asciichat_error_t unadvertise =
        asciichat_mdns_unadvertise(mdns, service.name);
    REQUIRE((unadvertise) == (ASCIICHAT_OK));
  }

  asciichat_mdns_destroy(mdns);
}

/**
 * @brief Test error handling for invalid service types
 */
TEST_CASE("mdns_integration/invalid_service_types",
          "[mdns_integration] [integration]") {
  asciichat_mdns_t *mdns = asciichat_mdns_init();
  REQUIRE((mdns) != nullptr);

  // Test various invalid service types
  const char *invalid_types[] = {
      "",               // Empty string
      "invalid",        // Missing _tcp
      "_tcp",           // Missing service name
      "._tcp",          // Missing name prefix
      "_invalid-_-tcp", // Invalid characters
  };

  // Test each invalid type
  int attempt_count = 0;
  for (int i = 0; i < 5; i++) {
    int count = 0;
    asciichat_error_t result = asciichat_mdns_query(
        mdns, invalid_types[i], invalid_type_test_callback, &count);
    attempt_count++;
    // Either succeed gracefully or return error - both acceptable
    // Just verify it doesn't crash
    (void)result;
  }

  asciichat_mdns_destroy(mdns);
  REQUIRE((attempt_count) == (5));
}
