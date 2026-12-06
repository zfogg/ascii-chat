#define ASCIICHAT_C_SETUP mcp_request_contract_test_setup
#define ASCIICHAT_C_TEARDOWN mcp_request_contract_test_teardown
#include "../../catch2_c_test.hpp"

ASCIICHAT_C_TEST(
    request_contract_test_large_upload_default_fits_in_mcp_request_body,
    "mcp_requests/large_upload_default_fits_in_mcp_request_body",
    "[mcp_requests][contract]")

ASCIICHAT_C_TEST(
    request_contract_test_base64_output_uses_private_staging_and_configured_limits,
    "mcp_requests/base64_output_uses_private_staging_and_configured_limits",
    "[mcp_requests][contract]")
ASCIICHAT_C_TEST(request_contract_test_oversized_decoded_upload_is_rejected,
                 "mcp_requests/oversized_decoded_upload_is_rejected",
                 "[mcp_requests][contract]")

ASCIICHAT_C_TEST(
    request_contract_test_malformed_arguments_and_incompatible_sources_are_rejected_and_partial_allocations_are_released,
    "mcp_requests/"
    "malformed_arguments_and_incompatible_sources_are_rejected_and_partial_"
    "allocations_are_released",
    "[mcp_requests] [contract]")
ASCIICHAT_C_TEST(
    request_contract_test_accepted_sources_produce_bounded_cli_arguments_and_staged_uploads_are_destroyed,
    "mcp_requests/"
    "accepted_sources_produce_bounded_cli_arguments_and_staged_uploads_are_"
    "destroyed",
    "[mcp_requests] [contract]")
ASCIICHAT_C_TEST(
    request_contract_test_binary_options_are_placed_before_mode_and_argument_overflow_preserves_existing_arguments,
    "mcp_requests/"
    "binary_options_are_placed_before_mode_and_argument_overflow_preserves_"
    "existing_arguments",
    "[mcp_requests] [contract]")
ASCIICHAT_C_TEST(
    request_contract_test_output_staging_does_not_create_or_replace_the_published_destination,
    "mcp_requests/"
    "output_staging_does_not_create_or_replace_the_published_destination",
    "[mcp_requests] [contract]")
ASCIICHAT_C_TEST(
    request_contract_test_protocol_envelopes_reject_invalid_types_and_worker_start_failure_releases_job,
    "mcp_requests/"
    "protocol_envelopes_reject_invalid_types_and_worker_start_failure_releases_"
    "job",
    "[mcp_requests] [contract]")
ASCIICHAT_C_TEST(
    request_contract_test_device_results_include_defaults_and_report_partial_enumeration_failure,
    "mcp_requests/"
    "device_results_include_defaults_and_report_partial_enumeration_failure",
    "[mcp_requests] [contract]")
ASCIICHAT_C_TEST(
    request_contract_test_hosted_download_names_are_strict_and_expiration_is_anchored_at_publication,
    "mcp_requests/"
    "hosted_download_names_are_strict_and_expiration_is_anchored_at_"
    "publication",
    "[mcp_requests] [contract]")
ASCIICHAT_C_TEST(
    request_contract_test_hosted_profile_accepts_url_and_stages_requested_media_format,
    "mcp_requests/hosted_profile_accepts_url_and_stages_requested_media_format",
    "[mcp_requests] [contract]")
ASCIICHAT_C_TEST(
    request_contract_test_hosted_default_format_tracks_snapshot_mode,
    "mcp_requests/hosted_default_format_tracks_snapshot_mode",
    "[mcp_requests] [contract]")
ASCIICHAT_C_TEST(
    request_contract_test_gif_media_defaults_to_animation_and_respects_snapshot_options,
    "mcp_requests/"
    "gif_media_defaults_to_animation_and_respects_snapshot_options",
    "[mcp_requests] [contract]")
