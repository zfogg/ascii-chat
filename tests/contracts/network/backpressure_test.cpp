#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(backpressure_test_control_bypasses_audio_waiting_for_backend,
                 "transport_backpressure/control_bypasses_waiting_audio",
                 "[transport_backpressure] [contract]")

ASCIICHAT_C_TEST(
    backpressure_test_plaintext_class_reaches_backend_and_unsupported_delivery_is_rejected,
    "transport_backpressure/"
    "plaintext_class_reaches_backend_and_unsupported_delivery_is_rejected",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_destruction_serializes_backend_close_after_a_blocked_send_fails,
    "transport_backpressure/"
    "destruction_serializes_backend_close_after_a_blocked_send_fails",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(backpressure_test_slow_peer_does_not_block_healthy_peer,
                 "transport_backpressure/slow_peer_does_not_block_healthy_peer",
                 "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(backpressure_test_codec_recovery_requires_keyframe,
                 "transport_backpressure/codec_recovery_requires_keyframe",
                 "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_concurrent_streams_obey_budget_and_keep_control,
    "transport_backpressure/concurrent_streams_obey_budget_and_keep_control",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_close_wakes_controls_waiting_behind_undrainable_backend_bytes,
    "transport_backpressure/"
    "close_wakes_controls_waiting_behind_undrainable_backend_bytes",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_interrupt_wakes_controls_even_without_a_backend_interrupt_method,
    "transport_backpressure/"
    "interrupt_wakes_controls_even_without_a_backend_interrupt_method",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_unsupported_backend_preserves_failure_for_all_producers,
    "transport_backpressure/"
    "unsupported_backend_preserves_failure_for_all_producers",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_fatal_backend_preserves_failure_for_all_producers,
    "transport_backpressure/fatal_backend_preserves_failure_for_all_producers",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_backend_status_cannot_inherit_unrelated_context,
    "transport_backpressure/backend_status_cannot_inherit_unrelated_context",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_wrapped_backend_preserves_nested_system_error,
    "transport_backpressure/wrapped_backend_preserves_nested_system_error",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_asynchronous_media_failure_reaches_next_producer,
    "transport_backpressure/asynchronous_media_failure_reaches_next_producer",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_expired_control_reports_timeout_without_backend_send,
    "transport_backpressure/"
    "expired_control_reports_timeout_without_backend_send",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_congestion_recovers_without_terminal_error,
    "transport_backpressure/congestion_recovers_without_terminal_error",
    "[transport_backpressure] [contract]")
ASCIICHAT_C_TEST(
    backpressure_test_evicts_oldest_inactive_encoded_stream_state,
    "transport_backpressure/evicts_oldest_inactive_encoded_stream_state",
    "[transport_backpressure] [contract]")
