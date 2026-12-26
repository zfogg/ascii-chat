#include "../worker_assert.h"
#include <ascii-chat/common.h>
#include <ascii-chat/network/acip/settings.h>
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/util/time.h>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/atomic.h>
#include <libplatform/thread.h>
#include <math.h>
#include <options/runtime.h>
#include <string.h>

TEST_CASE("Option state and CLI presentation keep distinct defaults",
          "[options][defaults]") {
  const options_t initial = options_t_new();
  CHECK(initial.width == OPT_STATE_WIDTH_DEFAULT);
  CHECK(initial.auto_width);
  CHECK(initial.audio_fft_size == OPT_STATE_AUDIO_FFT_SIZE_DEFAULT);
  CHECK(initial.mode_arg_index == -1);
  CHECK(strcmp(initial.address, OPT_STATE_ADDRESS_DEFAULT) == 0);
  CHECK(strcmp(OPT_FLAG_NETWORK_ADDRESS_DEFAULT, "127.0.0.1") == 0);
  const char *width_help = options_get_help_text(MODE_MIRROR, "width");
  REQUIRE(width_help);
  CHECK(strstr(width_help, "(default: auto)"));
}

static atomic_t ready, start;
static void *writer(void *argument) {
  const char *field = static_cast<const char *>(argument);
  atomic_fetch_add_int(&ready, 1);
  while (!atomic_load_int(&start))
    time_sleep_ns(1000);
  for (int i = 0; i < 501; ++i)
    ASCIICHAT_WORKER_ASSERT((options_toggle(field)) == (ASCIICHAT_OK));
  return NULL;
}

static void test_flip_defaults(void) {
  REQUIRE((GET_OPTION(flip_x) && !GET_OPTION(flip_x_explicit)));
  for (int i = 0; i < 3; ++i) {
    REQUIRE((options_set_bool("media_input", true)) == (ASCIICHAT_OK));
    REQUIRE((!GET_OPTION(flip_x) && !GET_OPTION(flip_x_explicit)));
    REQUIRE((options_set_bool("media_input", false)) == (ASCIICHAT_OK));
    REQUIRE(GET_OPTION(flip_x));
    REQUIRE((options_set_bool("waveform", true)) == (ASCIICHAT_OK));
    REQUIRE(!GET_OPTION(flip_x));
    REQUIRE((options_set_bool("fft", true)) == (ASCIICHAT_OK));
    REQUIRE(!GET_OPTION(flip_x));
    REQUIRE((options_set_bool("fft", false)) == (ASCIICHAT_OK));
    REQUIRE(GET_OPTION(flip_x));
  }
  options_edit_t invalid[] = {
      {.name = "flip_x", .type = OPTIONS_VALUE_BOOL, .value.boolean = false},
      {.name = "fps", .type = OPTIONS_VALUE_INT, .value.integer = -1}};
  options_patch_t patch = {
      .edits = invalid, .count = 2, .expected_revision = OPTIONS_REVISION_ANY};
  REQUIRE((options_apply_patch(&patch, NULL)) != (ASCIICHAT_OK));
  CLEAR_ERRNO();
  REQUIRE((GET_OPTION(flip_x) && !GET_OPTION(flip_x_explicit)));
  // An explicit assignment of the current value still selects an orientation.
  const options_t *automatic = options_get();
  const uint64_t before_selection = options_revision();
  REQUIRE((options_set_bool("flip_x", true)) == (ASCIICHAT_OK));
  REQUIRE(GET_OPTION(flip_x_explicit));
  REQUIRE(options_revision() == before_selection + 1);
  char *automatic_json = options_values_json(automatic, false);
  REQUIRE(automatic_json);
  CHECK(strstr(automatic_json, "\"flip_x_explicit\":false"));
  SAFE_FREE(automatic_json);
  REQUIRE((options_set_bool("media_input", true)) == (ASCIICHAT_OK));
  REQUIRE((options_set_bool("waveform", true)) == (ASCIICHAT_OK));
  REQUIRE(GET_OPTION(flip_x));
  REQUIRE((options_set_bool("flip_x", false)) == (ASCIICHAT_OK));
  REQUIRE((options_set_bool("media_input", false)) == (ASCIICHAT_OK));
  REQUIRE((options_set_bool("waveform", false)) == (ASCIICHAT_OK));
  REQUIRE(!GET_OPTION(flip_x));
  REQUIRE((options_set_bool("flip_x_explicit", false)) != (ASCIICHAT_OK));
  CLEAR_ERRNO();
  REQUIRE(GET_OPTION(flip_x_explicit));
  options_t defaults = options_t_new();
  REQUIRE((options_state_set(&defaults)) == (ASCIICHAT_OK));
  REQUIRE((!GET_OPTION(flip_x) && GET_OPTION(flip_x_explicit)));
  options_state_destroy();
  REQUIRE((options_state_init()) == (ASCIICHAT_OK));
  REQUIRE((GET_OPTION(flip_x) && !GET_OPTION(flip_x_explicit)));
}

static void test_transactions(void) {
  REQUIRE((options_set_int("renderer", ASCII_RENDERER_GLYPH)) ==
          (ASCIICHAT_OK));
  REQUIRE(GET_OPTION(renderer) == ASCII_RENDERER_GLYPH);
  uint64_t palette_revision = options_revision();
  palette_type_t previous_palette = GET_OPTION(palette_type);
  REQUIRE((options_set_int("palette_type", PALETTE_DIGITAL)) != (ASCIICHAT_OK));
  REQUIRE((GET_OPTION(palette_type)) == (previous_palette));
  REQUIRE((options_revision()) == (palette_revision));
  CLEAR_ERRNO();
  REQUIRE((options_set_int("renderer", ASCII_RENDERER_LUMINANCE)) ==
          (ASCIICHAT_OK));
  REQUIRE((GET_OPTION(renderer)) == (ASCII_RENDERER_LUMINANCE));
  uint64_t renderer_revision = options_revision();
  REQUIRE((options_set_int("renderer", 99)) != (ASCIICHAT_OK));
  CLEAR_ERRNO();
  REQUIRE((GET_OPTION(renderer)) == (ASCII_RENDERER_LUMINANCE));
  REQUIRE((options_revision()) == (renderer_revision));
  REQUIRE((options_set_int("color_mode", TERM_COLOR_AUTO)) == (ASCIICHAT_OK));
  REQUIRE((options_set_int("width", 80)) == (ASCIICHAT_OK));
  const options_t *borrowed = options_get();
  uint64_t before = options_revision();
  options_edit_t edits[] = {
      {.name = "width", .type = OPTIONS_VALUE_INT, .value.integer = 120},
      {.name = "fps", .type = OPTIONS_VALUE_INT, .value.integer = -1}};
  options_patch_t patch = {
      .edits = edits, .count = 2, .expected_revision = OPTIONS_REVISION_ANY};
  REQUIRE((options_apply_patch(&patch, NULL)) != (ASCIICHAT_OK));
  REQUIRE((GET_OPTION(width) == 80 && options_revision() == before));
  CLEAR_ERRNO();
  edits[1].value.integer = 30;
  options_patch_result_t result;
  REQUIRE((options_apply_patch(&patch, &result) == ASCIICHAT_OK &&
           result.changed && result.revision == before + 1));
  patch.expected_revision = before;
  edits[0].value.integer = 90;
  REQUIRE((options_apply_patch(&patch, NULL) == ERROR_INVALID_STATE &&
           GET_OPTION(width) == 120));
  CLEAR_ERRNO();
  REQUIRE((options_set_double("speakers_volume", NAN)) != (ASCIICHAT_OK));
  CLEAR_ERRNO();
  REQUIRE(
      (options_apply_json("{\"fps\":30,\"fps\":60}", 19, OPTIONS_REVISION_ANY,
                          OPTIONS_ORIGIN_LOCAL, NULL)) != (ASCIICHAT_OK));
  CLEAR_ERRNO();
  const char nul_key[] = "{\"width\\u0000hidden\":99}";
  REQUIRE(
      (options_apply_json(nul_key, sizeof(nul_key) - 1, OPTIONS_REVISION_ANY,
                          OPTIONS_ORIGIN_LOCAL, NULL)) != (ASCIICHAT_OK));
  REQUIRE((GET_OPTION(width)) == (120));
  CLEAR_ERRNO();
  REQUIRE((options_set_bool("flip_x", false)) == (ASCIICHAT_OK));
  REQUIRE((options_set_bool("flip_y", false)) == (ASCIICHAT_OK));
  before = options_revision();
  char flip_x[] = "flip_x";
  char flip_y[] = "flip_y";
  platform_thread_t threads[4];
  for (int i = 0; i < 4; ++i)
    REQUIRE((platform_thread_create(&threads[i], "settings_writer", writer,
                                    i % 2 ? flip_x : flip_y)) ==
            (ASCIICHAT_OK));
  while (atomic_load_int(&ready) != 4)
    time_sleep_ns(1000);
  atomic_store_int(&start, 1);
  for (int i = 0; i < 4; ++i)
    REQUIRE((thread_join(&threads[i], NULL)) == (ASCIICHAT_OK));
  REQUIRE((!GET_OPTION(flip_x) && !GET_OPTION(flip_y)));
  REQUIRE((options_revision()) == (before + 2004));
  REQUIRE((borrowed->width) == (80));
  REQUIRE((options_set_bool("matrix_rain", true)) == (ASCIICHAT_OK));
  REQUIRE((options_set_bool("fft", true)) == (ASCIICHAT_OK));
  REQUIRE(
      (GET_OPTION(fft) && !GET_OPTION(matrix_rain) && !GET_OPTION(waveform)));
  options_snapshot_t *snapshot =
      SAFE_MALLOC(sizeof(*snapshot), options_snapshot_t *);
  REQUIRE((options_read_snapshot(snapshot) == ASCIICHAT_OK &&
           snapshot->revision == options_revision()));
  REQUIRE((options_set_bool("fft", true) == ASCIICHAT_OK &&
           snapshot->revision == options_revision()));
  SAFE_FREE(snapshot);
  before = options_revision();
  REQUIRE(options_retired_snapshot_count() > 0);
  options_state_destroy();
  REQUIRE(
      (options_state_init() == ASCIICHAT_OK && options_revision() > before));
  patch.expected_revision = before;
  REQUIRE((options_apply_patch(&patch, NULL)) == (ERROR_INVALID_STATE));
  CLEAR_ERRNO();
}

static acip_settings_header_t request(acip_render_settings_t *state,
                                      const char *json, uint32_t expected) {
  uint8_t input[ACIP_SETTINGS_MAX_SIZE], output[ACIP_SETTINGS_MAX_SIZE];
  size_t input_length, output_length;
  acip_settings_header_t header = {
      .schema = 1, .request = 17, .expected_revision = expected};
  REQUIRE((acip_settings_encode(&header, json, input, sizeof(input),
                                &input_length)) == (ASCIICHAT_OK));
  REQUIRE((acip_settings_request(state, input, input_length, output,
                                 sizeof(output), &output_length)) ==
          (ASCIICHAT_OK));
  const char *effective;
  size_t effective_length;
  REQUIRE((acip_settings_decode(output, output_length, &header, &effective,
                                &effective_length)) == (ASCIICHAT_OK));
  REQUIRE((header.request == 17 && effective_length > 0));
  return header;
}

static void test_remote(void) {
  acip_render_settings_t clients[2]{};
  options_t *values = SAFE_MALLOC(sizeof(*values), options_t *);
  *values = options_t_new();
  values->width = 80;
  values->height = 24;
  values->fps = 30;
  values->color_mode = TERM_COLOR_TRUECOLOR;
  values->palette_type = PALETTE_STANDARD;
  values->renderer = ASCII_RENDERER_LUMINANCE;
  for (int i = 0; i < 2; ++i)
    REQUIRE((acip_render_settings_prepare(&clients[i], values)) ==
            (ASCIICHAT_OK));
  uint64_t local_revision = options_revision();
  REQUIRE((request(&clients[0],
                   "{\"width\":55,\"color_filter\":3,\"render_mode\":2,"
                   "\"palette_type\":6,\"palette_custom\":\" .+#\"}",
                   UINT32_MAX)
               .status) == (0));
  REQUIRE((clients[0].width == 55 &&
           clients[0].caps.palette_type == PALETTE_CUSTOM &&
           !strcmp(clients[0].palette, " .+#")));
  REQUIRE((clients[1].width == 80 &&
           clients[1].caps.palette_type == PALETTE_STANDARD));
  REQUIRE((request(&clients[1], "{\"renderer\":1,\"palette_explicit\":false}",
                   UINT32_MAX)
               .status) == (0));
  REQUIRE((clients[1].caps.text_renderer) == (ASCII_RENDERER_GLYPH));
  REQUIRE((clients[1].palette_length) == (95));
  REQUIRE((clients[0].caps.text_renderer) == (ASCII_RENDERER_LUMINANCE));
  REQUIRE(
      (request(&clients[1],
               "{\"renderer\":1,\"palette_type\":6,\"palette_custom\":\"@#\"}",
               UINT32_MAX)
           .status) == (0));
  REQUIRE(
      (clients[1].caps.palette_explicit && !strcmp(clients[1].palette, "@#")));
  acip_render_settings_t glyph_previous = clients[1];
  REQUIRE((request(&clients[1], "{\"palette_custom\":\"\\u2603\"}", UINT32_MAX)
               .status) != (0));
  REQUIRE(!memcmp(&glyph_previous, &clients[1], sizeof(glyph_previous)));
  acip_render_settings_t previous = clients[0];
  REQUIRE((request(&clients[0], "{\"width\":90,\"password\":\"secret\"}",
                   UINT32_MAX)
               .status) != (0));
  REQUIRE(!memcmp(&previous, &clients[0], sizeof(previous)));
  REQUIRE(
      (request(&clients[0], "{\"width\":90,\"fps\":-1}", UINT32_MAX).status) !=
      (0));
  REQUIRE(!memcmp(&previous, &clients[0], sizeof(previous)));
  REQUIRE((request(&clients[0], "{\"fps\":25}", 0).status) ==
          (ERROR_INVALID_STATE));
  REQUIRE(!memcmp(&previous, &clients[0], sizeof(previous)));
  REQUIRE((options_revision()) == (local_revision));
  SAFE_FREE(values);
}

struct runtime_settings_fixture {
  runtime_settings_fixture() {
    log_init(NULL, LOG_WARN, false, false);
    errno_suppress(true);
    REQUIRE((options_state_init()) == (ASCIICHAT_OK));
  }

  ~runtime_settings_fixture() {
    options_state_destroy();
    errno_suppress(false);
    log_destroy();
  }
};

TEST_CASE_METHOD(runtime_settings_fixture, "runtime_settings/flip_defaults",
                 "[runtime_settings] [contract]") {
  test_flip_defaults();
}

TEST_CASE_METHOD(runtime_settings_fixture, "runtime_settings/transactions",
                 "[runtime_settings] [contract]") {
  test_transactions();
}

TEST_CASE_METHOD(runtime_settings_fixture, "runtime_settings/list_lifetimes",
                 "[runtime_settings] [contract]") {
  options_t builder = options_t_new();
  options_identity_key_t keys[] = {"gpg:first", "gpg:second"};
  builder.identity_keys = keys;
  builder.num_identity_keys = 2;
  REQUIRE(media_playlist_append(&builder.media_playlist, "first.mp4", false) ==
          ASCIICHAT_OK);
  const asciichat_error_t published = options_state_set(&builder);
  media_playlist_destroy(&builder.media_playlist);
  REQUIRE(published == ASCIICHAT_OK);
  keys[0][0] = '\0';

  const options_t *initial = options_get();
  REQUIRE(initial->media_playlist.count == 1);
  REQUIRE(strcmp(initial->media_playlist.items[0].path, "first.mp4") == 0);
  REQUIRE(strcmp(initial->identity_keys[0], "gpg:first") == 0);
  REQUIRE(options_set_bool("flip_y", true) == ASCIICHAT_OK);
  CHECK(options_get()->media_playlist.items == initial->media_playlist.items);
  CHECK(options_get()->identity_keys == initial->identity_keys);

  options_t empty = options_t_new();
  REQUIRE(options_state_set(&empty) == ASCIICHAT_OK);
  CHECK(options_get()->media_playlist.items == nullptr);
  CHECK(options_get()->identity_keys == nullptr);
  CHECK(strcmp(initial->media_playlist.items[0].path, "first.mp4") == 0);
  CHECK(strcmp(initial->identity_keys[1], "gpg:second") == 0);
}

TEST_CASE_METHOD(runtime_settings_fixture, "runtime_settings/remote",
                 "[runtime_settings] [contract]") {
  test_remote();
}
