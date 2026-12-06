#define ASCIICHAT_C_SETUP session_render_loop_test_setup
#define ASCIICHAT_C_TEARDOWN session_render_loop_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    render_loop_test_event_callbacks_deliver_frames_and_temporary_gaps_do_not_exit,
    "render_loop_contract/"
    "event_callbacks_deliver_frames_and_temporary_gaps_do_not_exit",
    "[render_loop_contract] [contract]")
ASCIICHAT_C_TEST(
    render_loop_test_capture_failure_propagates_and_unregisters_display,
    "render_loop_contract/capture_failure_propagates_and_unregisters_display",
    "[render_loop_contract] [contract]")
ASCIICHAT_C_TEST(
    render_loop_test_preexisting_exit_does_not_capture_or_render,
    "render_loop_contract/preexisting_exit_does_not_capture_or_render",
    "[render_loop_contract] [contract]")
ASCIICHAT_C_TEST(
    render_loop_test_callback_pairs_and_required_parameters_are_validated_before_use,
    "render_loop_contract/"
    "callback_pairs_and_required_parameters_are_validated_before_use",
    "[render_loop_contract] [contract]")
ASCIICHAT_C_TEST(
    render_loop_test_immediate_snapshot_renders_one_frame_and_starts_its_timer,
    "render_loop_contract/"
    "immediate_snapshot_renders_one_frame_and_starts_its_timer",
    "[render_loop_contract] [contract]")
ASCIICHAT_C_TEST(
    render_loop_test_event_mode_delivers_keys_without_requiring_a_native_terminal,
    "render_loop_contract/"
    "event_mode_delivers_keys_without_requiring_a_native_terminal",
    "[render_loop_contract] [contract]")
ASCIICHAT_C_TEST(
    render_loop_test_mixed_capture_modes_and_unpaired_sleep_are_rejected_before_capture,
    "render_loop_contract/"
    "mixed_capture_modes_and_unpaired_sleep_are_rejected_before_capture",
    "[render_loop_contract] [contract]")
