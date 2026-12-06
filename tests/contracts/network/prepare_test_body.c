#include "../../catch2_c_assertions.h"
#undef CHECK
#define CHECK(...) REQUIRE(__VA_ARGS__)
#include "../../standalone/network/prepare_fixture.h"

void network_prepare_test_setup(void) {
  log_init(NULL, LOG_WARN, false, false);
  errno_suppress(true);
  REQUIRE((socket_init()) == (ASCIICHAT_OK));
}

void network_prepare_test_teardown(void) {
  socket_cleanup();
  buffer_stats_t stats;
  buffer_domain_stats(buffer_default_domain(), &stats);
  REQUIRE((stats.outstanding) == (0));
  buffer_system_cleanup();
  REQUIRE((buffer_process_reserved()) == (0));
  log_destroy();
}
void prepare_test_wire_headers_and_crc(void) {
  fixtures();
}

void prepare_test_retained_async_owners(void) {
  retained_async_receive();
}

void prepare_test_sync_plain(void) {
  tcp_fixture(false, false);
}

void prepare_test_sync_encrypted(void) {
  tcp_fixture(false, true);
}

void prepare_test_async_plain(void) {
  tcp_fixture(true, false);
}

void prepare_test_async_encrypted(void) {
  tcp_fixture(true, true);
}
