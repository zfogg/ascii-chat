#include <ascii-chat/options/config.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/filesystem.h>
#include <string.h>

static asciichat_error_t load(const char *toml, bool strict,
                              options_t *options) {
  struct temp_config {
    char path[PLATFORM_MAX_PATH_LENGTH]{};
    ~temp_config() {
      if (path[0])
        platform_delete_temp_file(path);
    }
  } config;
  int fd = -1;
  REQUIRE(platform_create_temp_file(config.path, sizeof(config.path),
                                    "typed-config", &fd) == ASCIICHAT_OK);
  REQUIRE(platform_close(fd) == 0);
  FILE *file = fopen(config.path, "wb");
  REQUIRE((file) != nullptr);
  REQUIRE((fwrite(toml, 1, strlen(toml), file)) == (strlen(toml)));
  REQUIRE((fclose(file)) == (0));
  return config_load_and_apply(MODE_MIRROR, config.path, strict, options);
}
TEST_CASE("config_typed_contract/"
          "typed_toml_loads_enum_names_scalars_and_escaped_strings",
          "[config_typed_contract] [unit]") {
  options_t options = options_t_new();
  const char *toml =
      "terminal.color_mode='truecolor'\n"
      "display.render_mode='background'\n"
      "display.palette='blocks'\ndisplay.color_filter='none'\n"
      "display.fps=24\ndisplay.stretch=true\ndisplay.snapshot_delay=1.25\n"
      "display.palette_chars=\".\\\\+\"\n";
  REQUIRE((load(toml, true, &options)) == (ASCIICHAT_OK));
  REQUIRE((options.color_mode) == (TERM_COLOR_TRUECOLOR));
  REQUIRE((options.render_mode) == (RENDER_MODE_BACKGROUND));
  REQUIRE((options.palette_type) == (PALETTE_CUSTOM));
  REQUIRE((options.color_filter) == (COLOR_FILTER_NONE));
  REQUIRE((options.fps) == (24));
  REQUIRE(options.stretch);
  REQUIRE((options.snapshot_delay) == Catch::Approx(1.25));
  REQUIRE(std::strcmp(options.palette_custom, ".\\+") == 0);
  REQUIRE((load("terminal.color_mode='auto'\ndisplay.palette='blocks'\n", true,
                &options)) == (ASCIICHAT_OK));
  REQUIRE((options.color_mode) == (TERM_COLOR_AUTO));
  REQUIRE((options.palette_type) == (PALETTE_BLOCKS));
}
TEST_CASE("config_typed_contract/"
          "numeric_enum_compatibility_and_invalid_values_preserve_fields",
          "[config_typed_contract] [unit]") {
  const struct {
    const char *key;
    size_t offset;
    const char *input;
    int expected;
  } fields[] = {{"terminal.color_mode", offsetof(options_t, color_mode), "256",
                 TERM_COLOR_256},
                {"terminal.color_mode", offsetof(options_t, color_mode),
                 "'auto'", TERM_COLOR_AUTO},
                {"terminal.color_mode", offsetof(options_t, color_mode), "0",
                 TERM_COLOR_NONE},
                {"terminal.color_mode", offsetof(options_t, color_mode), "16",
                 TERM_COLOR_16},
                {"terminal.color_mode", offsetof(options_t, color_mode), "3",
                 TERM_COLOR_TRUECOLOR},
                {"display.render_mode", offsetof(options_t, render_mode), "2",
                 RENDER_MODE_HALF_BLOCK},
                {"display.render_mode", offsetof(options_t, render_mode), "0",
                 RENDER_MODE_FOREGROUND},
                {"display.render_mode", offsetof(options_t, render_mode), "1",
                 RENDER_MODE_BACKGROUND},
                {"display.palette", offsetof(options_t, palette_type), "2",
                 PALETTE_DIGITAL},
                {"display.color_filter", offsetof(options_t, color_filter),
                 "'none'", COLOR_FILTER_NONE}};
  for (const auto &field : fields) {
    options_t options = options_t_new();
    char toml[256];
    int actual;
    CAPTURE(field.key, field.input);
    safe_snprintf(toml, sizeof(toml), "%s=%s\n", field.key, field.input);
    REQUIRE((load(toml, true, &options)) == (ASCIICHAT_OK));
    memcpy(&actual, (char *)&options + field.offset, sizeof(actual));
    REQUIRE(actual == field.expected);
    const char *invalid[] = {"9999", "-9999", "'invalid'",
                             "'99999999999999999999999999'", "'12suffix'"};
    for (const char *input : invalid) {
      CAPTURE(input);
      safe_snprintf(toml, sizeof(toml), "%s=%s\n", field.key, input);
      REQUIRE((load(toml, true, &options)) == (ERROR_CONFIG));
      memcpy(&actual, (char *)&options + field.offset, sizeof(actual));
      REQUIRE(actual == field.expected);
      REQUIRE((load(toml, false, &options)) == (ASCIICHAT_OK));
      memcpy(&actual, (char *)&options + field.offset, sizeof(actual));
      REQUIRE(actual == field.expected);
    }
  }
}
TEST_CASE(
    "config_typed_contract/"
    "malformed_scalars_and_wrong_toml_types_do_not_replace_existing_values",
    "[config_typed_contract] [unit]") {
  options_t options = options_t_new();
  options.fps = 30;
  options.snapshot_delay = 2;
  const char *invalid[] = {"fps='junk'", "fps=2147483648", "fps=-2147483649",
                           "snapshot_delay='bad'"};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
    char toml[256];
    CAPTURE(invalid[i]);
    safe_snprintf(toml, sizeof(toml), "[display]\n%s\n", invalid[i]);
    REQUIRE((load(toml, true, &options)) == (ERROR_CONFIG));
    REQUIRE((options.fps) == (30));
    REQUIRE((options.snapshot_delay) == Catch::Approx(2));
  }
  REQUIRE((load("[display]\nfps=[1,2]\nstretch={x=1}\n", false, &options)) ==
          (ASCIICHAT_OK));
  REQUIRE((options.fps) == (30));
  REQUIRE(!(options.stretch));
}
