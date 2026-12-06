#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    pipeline_latest_test_bounded_queue_preserves_fifo_and_rejects_overflow,
    "media_pipeline/bounded_queue_preserves_fifo_and_rejects_overflow",
    "[media_pipeline] [contract]")
ASCIICHAT_C_TEST(
    pipeline_latest_test_slots_preserve_pixels_and_reuse_released_storage,
    "media_pipeline/slots_preserve_pixels_and_reuse_released_storage",
    "[media_pipeline] [contract]")
ASCIICHAT_C_TEST(pipeline_latest_test_reusable_render_matches_owned_output,
                 "media_pipeline/reusable_render_matches_owned_output",
                 "[media_pipeline] [contract]")
ASCIICHAT_C_TEST(
    pipeline_latest_test_flushing_queued_frames_releases_each_owned_frame_and_slots_can_be_reused,
    "media_pipeline/"
    "flushing_queued_frames_releases_each_owned_frame_and_slots_can_be_reused",
    "[media_pipeline] [contract]")
ASCIICHAT_C_TEST(
    pipeline_latest_test_timed_full_queue_rejects_new_ownership_without_discarding_the_existing_frame,
    "media_pipeline/"
    "timed_full_queue_rejects_new_ownership_without_discarding_the_existing_"
    "frame",
    "[media_pipeline] [contract]")
ASCIICHAT_C_TEST(
    pipeline_latest_test_corrupted_dimensions_and_missing_pixels_are_rejected_before_rendering,
    "media_pipeline/"
    "corrupted_dimensions_and_missing_pixels_are_rejected_before_rendering",
    "[media_pipeline] [contract]")
ASCIICHAT_C_TEST(
    pipeline_latest_test_failed_display_wakeup_does_not_start_workers_or_consume_borrowed_contexts,
    "media_pipeline/"
    "failed_display_wakeup_does_not_start_workers_or_consume_borrowed_contexts",
    "[media_pipeline] [contract]")
ASCIICHAT_C_TEST(
    pipeline_latest_test_failed_capture_worker_rolls_back_queues_without_consuming_borrowed_contexts,
    "media_pipeline/"
    "failed_capture_worker_rolls_back_queues_without_consuming_borrowed_"
    "contexts",
    "[media_pipeline] [contract]")
ASCIICHAT_C_TEST(
    pipeline_latest_test_failed_encode_worker_joins_capture_before_releasing_its_slots,
    "media_pipeline/"
    "failed_encode_worker_joins_capture_before_releasing_its_slots",
    "[media_pipeline] [contract]")
