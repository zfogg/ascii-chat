#include <catch2/catch_test_macros.hpp>

#include <ascii-chat/common.h>
#include <ascii-chat/options/registry.h>
#include <ascii-chat/options/registry/core.h>
#include <string.h>

namespace {
struct RegistryViewsFixture {
  RegistryViewsFixture() { log_init(NULL, LOG_ERROR, false, false); }
  ~RegistryViewsFixture() {
    CLEAR_ERRNO_ALL();
    log_destroy();
  }
};
} // namespace

TEST_CASE_METHOD(
    RegistryViewsFixture,
    "registry_views/mode_views_have_unique_names_and_expose_only_matching_"
    "options",
    "[registry_views] [unit]") {
  const asciichat_mode_t modes[] = {MODE_SERVER,    MODE_CLIENT,
                                    MODE_MIRROR,    MODE_DISCOVERY_SERVICE,
                                    MODE_DISCOVERY, MODE_MCP_SERVER};
  const option_mode_bitmask_t masks[] = {
      OPTION_MODE_SERVER,        OPTION_MODE_CLIENT,    OPTION_MODE_MIRROR,
      OPTION_MODE_DISCOVERY_SVC, OPTION_MODE_DISCOVERY, OPTION_MODE_MCP_SERVER};
  registry_init_size();
  const registry_entry_t *raw = g_options_registry;
  size_t total = g_registry_size;
  REQUIRE(raw != NULL);
  REQUIRE(total > 0);
  REQUIRE(raw[total].long_name == NULL);
  for (size_t mode = 0; mode < ARRAY_SIZE(modes); ++mode) {
    size_t count;
    const option_descriptor_t *view =
        options_registry_get_for_mode(modes[mode], &count);
    REQUIRE(view != NULL);
    REQUIRE(count > 0);
    size_t expected = 0;
    for (size_t i = 0; i < total; ++i)
      if (raw[i].mode_bitmask & masks[mode])
        ++expected;
    REQUIRE(count == expected);
    for (size_t i = 0; i < count; ++i) {
      REQUIRE(view[i].long_name != NULL);
      REQUIRE((view[i].mode_bitmask & masks[mode]) != 0);
      for (size_t j = i + 1; j < count; ++j)
        REQUIRE(strcmp(view[i].long_name, view[j].long_name) != 0);
    }
    SAFE_FREE(view);
  }
}

TEST_CASE_METHOD(
    RegistryViewsFixture,
    "registry_views/metadata_queries_distinguish_enum_numeric_and_absent_"
    "options",
    "[registry_views] [unit]") {
  registry_init_size();
  const registry_entry_t *raw = g_options_registry;
  for (size_t i = 0; i < g_registry_size; ++i) {
    const option_metadata_t *meta =
        options_registry_get_metadata(raw[i].long_name);
    REQUIRE(meta != NULL);
    REQUIRE(options_registry_get_input_type(raw[i].long_name) ==
            meta->input_type);
    int min = -1, max = -1, step = -1;
    bool numeric =
        options_registry_get_numeric_range(raw[i].long_name, &min, &max, &step);
    REQUIRE(numeric == (meta->input_type == OPTION_INPUT_NUMERIC));
    if (numeric) {
      REQUIRE(min == meta->numeric_range.min);
      REQUIRE(max == meta->numeric_range.max);
      REQUIRE(step == meta->numeric_range.step);
    } else {
      REQUIRE(min == 0);
      REQUIRE(max == 0);
      REQUIRE(step == 0);
    }
    size_t count;
    const char **examples =
        options_registry_get_examples(raw[i].long_name, &count);
    if (examples) {
      REQUIRE(count > 0);
      REQUIRE(examples[count] == NULL);
    } else
      REQUIRE(count == 0);
    const char **descriptions = NULL;
    const char **values = options_registry_get_enum_values(
        raw[i].long_name, &descriptions, &count);
    if (values) {
      REQUIRE(meta->input_type == OPTION_INPUT_ENUM);
      REQUIRE(count > 0);
      REQUIRE(values[count] == NULL);
    } else
      REQUIRE(count == 0);
    CLEAR_ERRNO_ALL();
  }
}

TEST_CASE_METHOD(
    RegistryViewsFixture,
    "registry_views/rejected_queries_return_empty_results_and_do_not_"
    "dereference_outputs",
    "[registry_views] [unit]") {
  size_t count = 99;
  REQUIRE(options_registry_get_for_mode(static_cast<asciichat_mode_t>(-1),
                                        &count) == NULL);
  REQUIRE(count == 0);
  REQUIRE(options_registry_get_for_mode(MODE_CLIENT, NULL) == NULL);
  REQUIRE(options_registry_get_for_display(MODE_CLIENT, false, NULL) == NULL);
  REQUIRE(options_registry_get_metadata(NULL) == NULL);
  REQUIRE(options_registry_get_input_type(NULL) == OPTION_INPUT_NONE);
  REQUIRE(options_registry_get_enum_values(NULL, NULL, &count) == NULL);
  REQUIRE(count == 0);
  REQUIRE(options_registry_get_enum_values("color-mode", NULL, NULL) == NULL);
  REQUIRE(options_registry_get_examples(NULL, &count) == NULL);
  REQUIRE(count == 0);
  REQUIRE(options_registry_get_examples("color-mode", NULL) == NULL);
  int min, max, step;
  REQUIRE_FALSE(options_registry_get_numeric_range(NULL, &min, &max, &step));
  REQUIRE_FALSE(options_registry_get_numeric_range("width", NULL, &max, &step));
  REQUIRE_FALSE(options_registry_get_numeric_range("width", &min, NULL, &step));
  REQUIRE_FALSE(options_registry_get_numeric_range("width", &min, &max, NULL));
}
