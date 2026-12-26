#include <catch2/catch_test_macros.hpp>
#include <exception>

extern "C" void session_connection_test_setup(void);
extern "C" void session_connection_test_teardown(void);

namespace {
struct ContractFixture {
  ContractFixture() { session_connection_test_setup(); }
  ~ContractFixture() noexcept(false) {
    if (std::uncaught_exceptions()) {
      try {
        session_connection_test_teardown();
      } catch (...) {
        // Catch2 recorded the cleanup failure; preserve the original exception.
      }
    } else {
      session_connection_test_teardown();
    }
  }
};
} // namespace

extern "C" void connection_test_protocol_dispatch_and_packets(void);
TEST_CASE_METHOD(ContractFixture,
                 "session_connections/protocol_dispatch_and_packets",
                 "[session_connections] [contract]") {
  connection_test_protocol_dispatch_and_packets();
}
extern "C" void connection_test_webrtc_interrupt_cancels_pending_io(void);
TEST_CASE_METHOD(ContractFixture,
                 "session_connections/webrtc_interrupt_cancels_pending_io",
                 "[session_connections] [contract]") {
  connection_test_webrtc_interrupt_cancels_pending_io();
}
extern "C" void
connection_test_disconnected_peer_preserves_receive_cause_without_queuing_rejection(
    void);
TEST_CASE_METHOD(
    ContractFixture,
    "session_connections/"
    "disconnected_peer_preserves_receive_cause_without_queuing_rejection",
    "[session_connections] [contract]") {
  connection_test_disconnected_peer_preserves_receive_cause_without_queuing_rejection();
}
extern "C" void connection_test_retains_owners_until_workers_join(void);
TEST_CASE_METHOD(ContractFixture,
                 "session_connections/retains_owners_until_workers_join",
                 "[session_connections] [contract]") {
  connection_test_retains_owners_until_workers_join();
}
