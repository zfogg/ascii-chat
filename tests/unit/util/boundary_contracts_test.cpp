#include <catch2/catch_test_macros.hpp>

#include <ascii-chat/common.h>
#include <ascii-chat/network/websocket/callback_timing.h>
#include <ascii-chat/options/enums.h>
#include <ascii-chat/options/levenshtein.h>
#include <ascii-chat/util/image.h>
#include <ascii-chat/util/parsing.h>
#include <ascii-chat/video/rgba/image.h>
#include <limits.h>
#include <string.h>

namespace {
struct BoundaryContractsFixture {
  BoundaryContractsFixture() { log_init(NULL, LOG_ERROR, false, false); }
  ~BoundaryContractsFixture() {
    CLEAR_ERRNO_ALL();
    log_destroy();
  }
};
} // namespace

TEST_CASE_METHOD(
    BoundaryContractsFixture,
    "boundary_contracts/image_size_arithmetic_rejects_overflow_without_"
    "mutating_output",
    "[boundary_contracts] [unit]") {
  size_t size = 777;
  REQUIRE(image_calc_pixel_count(0, 1, &size) == ERROR_INVALID_PARAM);
  REQUIRE(image_calc_pixel_count(1, 0, &size) == ERROR_INVALID_PARAM);
  REQUIRE(image_calc_pixel_count(SIZE_MAX, 2, &size) == ERROR_INVALID_PARAM);
  REQUIRE(image_calc_pixel_count(1, 1, NULL) == ERROR_INVALID_PARAM);
  REQUIRE(image_calc_pixel_buffer_size(0, 3, &size) == ERROR_INVALID_PARAM);
  REQUIRE(image_calc_pixel_buffer_size(1, 0, &size) == ERROR_INVALID_PARAM);
  REQUIRE(image_calc_pixel_buffer_size(SIZE_MAX, 3, &size) ==
          ERROR_INVALID_PARAM);
  REQUIRE(image_calc_pixel_buffer_size(1, 3, NULL) == ERROR_INVALID_PARAM);
  REQUIRE(image_calc_rgb_size(0, 2, &size) == ERROR_INVALID_PARAM);
  REQUIRE(image_calc_rgb_size(1, 2, NULL) == ERROR_INVALID_PARAM);
  REQUIRE(image_calc_total_allocation(0, 2, 8, 3, &size) ==
          ERROR_INVALID_PARAM);
  REQUIRE(image_calc_total_allocation(SIZE_MAX, 1, 8, 3, &size) ==
          ERROR_INVALID_PARAM);
  REQUIRE(image_calc_total_allocation(1, 1, SIZE_MAX, 1, &size) ==
          ERROR_INVALID_PARAM);
  REQUIRE(image_calc_total_allocation(1, 1, 8, 3, NULL) == ERROR_INVALID_PARAM);
  REQUIRE(size == 777);
  REQUIRE(image_calc_total_allocation(7, 5, 16, 3, &size) == ASCIICHAT_OK);
  REQUIRE(size == 121);
  REQUIRE(image_calc_rgb_size(7, 5, &size) == ASCIICHAT_OK);
  REQUIRE(size == 105);
  REQUIRE(image_validate_dimensions(0, 1) == ERROR_INVALID_PARAM);
  REQUIRE(image_validate_dimensions(1, 0) == ERROR_INVALID_PARAM);
  REQUIRE(image_validate_dimensions(static_cast<size_t>(IMAGE_MAX_WIDTH) + 1,
                                    1) == ERROR_INVALID_PARAM);
  REQUIRE(image_validate_dimensions(1, static_cast<size_t>(IMAGE_MAX_HEIGHT) +
                                           1) == ERROR_INVALID_PARAM);
  REQUIRE(image_validate_dimensions(IMAGE_MAX_WIDTH, IMAGE_MAX_HEIGHT) ==
          ASCIICHAT_OK);
  REQUIRE(image_validate_buffer_size(IMAGE_MAX_PIXELS_SIZE) == ASCIICHAT_OK);
  REQUIRE(image_validate_buffer_size(
              static_cast<size_t>(IMAGE_MAX_PIXELS_SIZE) + 1) ==
          ERROR_INVALID_PARAM);
}

TEST_CASE_METHOD(
    BoundaryContractsFixture,
    "boundary_contracts/numeric_parsers_preserve_output_on_rejected_input",
    "[boundary_contracts] [unit]") {
  const char *invalid[] = {
      NULL, "", "abc", "5x", "-1", "11", "99999999999999999999999999999999999"};
  for (size_t i = 0; i < ARRAY_SIZE(invalid); ++i) {
    long signed_value = 777;
    unsigned long unsigned_value = 777;
    unsigned long long wide_value = 777;
    REQUIRE(parse_long(invalid[i], &signed_value, 0, 10) ==
            ERROR_INVALID_PARAM);
    REQUIRE(parse_ulong(invalid[i], &unsigned_value, 0, 10) ==
            ERROR_INVALID_PARAM);
    REQUIRE(parse_ulonglong(invalid[i], &wide_value, 0, 10) ==
            ERROR_INVALID_PARAM);
    REQUIRE(signed_value == 777);
    REQUIRE(unsigned_value == 777);
    REQUIRE(wide_value == 777);
  }
  REQUIRE(parse_long("5", NULL, 0, 10) == ERROR_INVALID_PARAM);
  REQUIRE(parse_ulong("5", NULL, 0, 10) == ERROR_INVALID_PARAM);
  REQUIRE(parse_ulonglong("5", NULL, 0, 10) == ERROR_INVALID_PARAM);
  long signed_value;
  unsigned long unsigned_value;
  unsigned long long wide_value;
  REQUIRE(parse_long("-5", &signed_value, -5, 5) == ASCIICHAT_OK);
  REQUIRE(signed_value == -5);
  REQUIRE(parse_ulong("5", &unsigned_value, 5, 5) == ASCIICHAT_OK);
  REQUIRE(unsigned_value == 5);
  REQUIRE(parse_ulonglong("18446744073709551615", &wide_value, 0, ULLONG_MAX) ==
          ASCIICHAT_OK);
  REQUIRE(wide_value == ULLONG_MAX);
}

TEST_CASE_METHOD(
    BoundaryContractsFixture,
    "boundary_contracts/wire_text_parsers_reject_invalid_dimensions_and_sample_"
    "counts",
    "[boundary_contracts] [unit]") {
  unsigned int width = 77, height = 88, count = 99;
  const char *sizes[] = {NULL,
                         "OTHER:1,2",
                         "SIZE:",
                         "SIZE:0,1",
                         "SIZE:1,0",
                         "SIZE:1",
                         "SIZE:1:2",
                         "SIZE:1,2x",
                         "SIZE:65536,1",
                         "SIZE:1,65536",
                         "SIZE:4294967296,1",
                         "SIZE:1,4294967296",
                         "SIZE:9999999999999999999999,1",
                         "SIZE:1,9999999999999999999999"};
  for (size_t i = 0; i < ARRAY_SIZE(sizes); ++i) {
    REQUIRE(safe_parse_size_message(sizes[i], &width, &height) ==
            ERROR_INVALID_PARAM);
    REQUIRE(width == 77);
    REQUIRE(height == 88);
  }
  REQUIRE(safe_parse_size_message("SIZE:1,2", NULL, &height) ==
          ERROR_INVALID_PARAM);
  REQUIRE(safe_parse_size_message("SIZE:1,2", &width, NULL) ==
          ERROR_INVALID_PARAM);
  REQUIRE(safe_parse_size_message("SIZE:65535,1\n", &width, &height) ==
          ASCIICHAT_OK);
  REQUIRE(width == 65535);
  REQUIRE(height == 1);
  const char *audio[] = {NULL,
                         "OTHER:1",
                         "AUDIO:",
                         "AUDIO:0",
                         "AUDIO:2x",
                         "AUDIO:4294967296",
                         "AUDIO:9999999999999999999999999"};
  for (size_t i = 0; i < ARRAY_SIZE(audio); ++i) {
    REQUIRE(safe_parse_audio_message(audio[i], &count) == ERROR_INVALID_PARAM);
    REQUIRE(count == 99);
  }
  REQUIRE(safe_parse_audio_message("AUDIO:1", NULL) == ERROR_INVALID_PARAM);
  REQUIRE(safe_parse_audio_message("AUDIO:960\n", &count) == ASCIICHAT_OK);
  REQUIRE(count == 960);
}

TEST_CASE_METHOD(
    BoundaryContractsFixture,
    "boundary_contracts/enum_views_are_owned_null_terminated_and_match_the_"
    "registry",
    "[boundary_contracts] [unit]") {
  size_t count = 99;
  REQUIRE(options_get_enum_entries(NULL, &count) == NULL);
  REQUIRE(count == 0);
  REQUIRE(options_get_enum_entries("color-mode", NULL) == NULL);
  REQUIRE(options_get_enum_values(NULL, &count) == NULL);
  REQUIRE(count == 0);
  REQUIRE(options_get_enum_values("color-mode", NULL) == NULL);
  REQUIRE_FALSE(options_is_enum_option(NULL));
  REQUIRE_FALSE(options_is_enum_option("does-not-exist"));
  REQUIRE(options_get_enum_entries("does-not-exist", &count) == NULL);
  REQUIRE(options_get_enum_values("does-not-exist", &count) == NULL);
  REQUIRE(options_is_enum_option("color-mode"));
  const enum_to_string_entry_t *entries =
      options_get_enum_entries("color-mode", &count);
  REQUIRE(entries != NULL);
  REQUIRE(count > 0);
  size_t values_count;
  const char **values = options_get_enum_values("color-mode", &values_count);
  REQUIRE(values != NULL);
  REQUIRE(values_count == count);
  for (size_t i = 0; i < count; ++i)
    REQUIRE(strcmp(entries[i].string, values[i]) == 0);
  REQUIRE(entries[count].enum_value == -1);
  REQUIRE(values[count] == NULL);
  SAFE_FREE(entries);
  SAFE_FREE(values);
}

TEST_CASE_METHOD(
    BoundaryContractsFixture,
    "boundary_contracts/fuzzy_suggestions_use_unicode_characters_and_respect_"
    "thresholds",
    "[boundary_contracts] [unit]") {
  REQUIRE(asciichat_levenshtein("kitten", "sitting") == 3);
  REQUIRE(asciichat_levenshtein("café", "cafe") == 1);
  REQUIRE(asciichat_levenshtein("界", "界界") == 1);
  REQUIRE(asciichat_levenshtein("", "界界") == 2);
  REQUIRE(asciichat_levenshtein("界界", "") == 2);
  REQUIRE(asciichat_levenshtein(NULL, "x") == SIZE_MAX);
  REQUIRE(asciichat_levenshtein("x", NULL) == SIZE_MAX);
  const char *word = "same";
  REQUIRE(asciichat_levenshtein_n(word, 4, word, 4) == 0);
  REQUIRE(asciichat_levenshtein_n("", 0, "abc", 3) == 3);
  REQUIRE(asciichat_levenshtein_n("abc", 3, "", 0) == 3);
  REQUIRE(asciichat_levenshtein_n("kitten", 6, "sitting", 7) == 3);
  const char *candidates[] = {"width", "height", "port", NULL},
             *empty[] = {NULL};
  REQUIRE(strcmp(asciichat_levenshtein_find_similar("widht", candidates),
                 "width") == 0);
  REQUIRE(asciichat_levenshtein_find_similar("unrelated-spelling",
                                             candidates) == NULL);
  REQUIRE(asciichat_levenshtein_find_similar("x", empty) == NULL);
  REQUIRE(asciichat_levenshtein_find_similar(NULL, candidates) == NULL);
  REQUIRE(asciichat_levenshtein_find_similar("x", NULL) == NULL);
}

TEST_CASE_METHOD(
    BoundaryContractsFixture,
    "boundary_contracts/callback_statistics_track_intervals_and_clamp_"
    "backwards_timestamps",
    "[boundary_contracts] [unit]") {
  websocket_callback_timing_reset();
  websocket_callback_timing_log_stats();
  websocket_callback_stats_t *stats[] = {&g_ws_callback_timing.protocol_init,
                                         &g_ws_callback_timing.protocol_destroy,
                                         &g_ws_callback_timing.server_writeable,
                                         &g_ws_callback_timing.receive};
  for (size_t i = 0; i < ARRAY_SIZE(stats); ++i) {
    websocket_callback_timing_record(stats[i], 90, 100);
    websocket_callback_timing_record(stats[i], 130, 150);
    websocket_callback_timing_record(stats[i], 200, 180);
    websocket_callback_timing_record(stats[i], 170, 180);
    websocket_callback_timing_record(stats[i], 80, 90);
    REQUIRE(atomic_load_u64(&stats[i]->count) == 5);
    REQUIRE(atomic_load_u64(&stats[i]->total_duration_ns) == 50);
    REQUIRE(atomic_load_u64(&stats[i]->min_interval_ns) == 30);
    REQUIRE(atomic_load_u64(&stats[i]->max_interval_ns) == 50);
    REQUIRE(atomic_load_u64(&stats[i]->last_ns) == 90);
  }
  websocket_callback_timing_record(NULL, 0, 1);
  websocket_callback_timing_log_stats();
  websocket_callback_timing_reset();
  REQUIRE(atomic_load_u64(&g_ws_callback_timing.receive.count) == 0);
  REQUIRE(atomic_load_u64(&g_ws_callback_timing.receive.min_interval_ns) ==
          UINT64_MAX);
}
