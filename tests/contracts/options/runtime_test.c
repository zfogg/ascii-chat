#include "../worker_assert.h"
#include <ascii-chat/common.h>
#include <ascii-chat/network/acip/settings.h>
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/options/runtime.h>
#include <ascii-chat/util/time.h>
#include <criterion/criterion.h>
#include <libplatform/atomic.h>
#include <libplatform/thread.h>
#include <math.h>
#include <string.h>

static atomic_t ready, start;
static void *writer(void *argument) {
  const char *field = argument;
  atomic_fetch_add_int(&ready, 1);
  while (!atomic_load_int(&start))
    time_sleep_ns(1000);
  for (int i = 0; i < 501; ++i)
    cr_assert_worker((options_toggle(field)) == (ASCIICHAT_OK));
  return NULL;
}

static void test_flip_defaults(void) {
  cr_assert(GET_OPTION(flip_x) && !GET_OPTION(flip_x_explicit));
  for (int i = 0; i < 3; ++i) {
    cr_assert_eq(options_set_bool("media_input", true), ASCIICHAT_OK);
    cr_assert(!GET_OPTION(flip_x) && !GET_OPTION(flip_x_explicit));
    cr_assert_eq(options_set_bool("media_input", false), ASCIICHAT_OK);
    cr_assert(GET_OPTION(flip_x));
    cr_assert_eq(options_set_bool("waveform", true), ASCIICHAT_OK);
    cr_assert(!GET_OPTION(flip_x));
    cr_assert_eq(options_set_bool("fft", true), ASCIICHAT_OK);
    cr_assert(!GET_OPTION(flip_x));
    cr_assert_eq(options_set_bool("fft", false), ASCIICHAT_OK);
    cr_assert(GET_OPTION(flip_x));
  }
  options_edit_t invalid[] = {
      {.name = "flip_x", .type = OPTIONS_VALUE_BOOL, .value.boolean = false},
      {.name = "fps", .type = OPTIONS_VALUE_INT, .value.integer = -1}};
  options_patch_t patch = {
      .edits = invalid, .count = 2, .expected_revision = OPTIONS_REVISION_ANY};
  cr_assert_neq(options_apply_patch(&patch, NULL), ASCIICHAT_OK);
  CLEAR_ERRNO();
  cr_assert(GET_OPTION(flip_x) && !GET_OPTION(flip_x_explicit));
  // An explicit assignment of the current value still selects an orientation.
  cr_assert_eq(options_set_bool("flip_x", true), ASCIICHAT_OK);
  cr_assert(GET_OPTION(flip_x_explicit));
  cr_assert_eq(options_set_bool("media_input", true), ASCIICHAT_OK);
  cr_assert_eq(options_set_bool("waveform", true), ASCIICHAT_OK);
  cr_assert(GET_OPTION(flip_x));
  cr_assert_eq(options_set_bool("flip_x", false), ASCIICHAT_OK);
  cr_assert_eq(options_set_bool("media_input", false), ASCIICHAT_OK);
  cr_assert_eq(options_set_bool("waveform", false), ASCIICHAT_OK);
  cr_assert(!GET_OPTION(flip_x));
  cr_assert_neq(options_set_bool("flip_x_explicit", false), ASCIICHAT_OK);
  CLEAR_ERRNO();
  cr_assert(GET_OPTION(flip_x_explicit));
  options_t defaults = options_t_new();
  cr_assert_eq(options_state_set(&defaults), ASCIICHAT_OK);
  cr_assert(!GET_OPTION(flip_x) && GET_OPTION(flip_x_explicit));
  options_state_destroy();
  cr_assert_eq(options_state_init(), ASCIICHAT_OK);
  cr_assert(GET_OPTION(flip_x) && !GET_OPTION(flip_x_explicit));
}

static void test_transactions(void) {
  cr_assert_eq(options_set_int("renderer", ASCII_RENDERER_GLYPH), ASCIICHAT_OK);
  cr_assert(GET_OPTION(renderer) == ASCII_RENDERER_GLYPH);
  uint64_t palette_revision = options_revision();
  palette_type_t previous_palette = GET_OPTION(palette_type);
  cr_assert_neq(options_set_int("palette_type", PALETTE_DIGITAL), ASCIICHAT_OK);
  cr_assert_eq(GET_OPTION(palette_type), previous_palette);
  cr_assert_eq(options_revision(), palette_revision);
  CLEAR_ERRNO();
  cr_assert_eq(options_set_int("renderer", ASCII_RENDERER_LUMINANCE),
               ASCIICHAT_OK);
  cr_assert_eq(GET_OPTION(renderer), ASCII_RENDERER_LUMINANCE);
  uint64_t renderer_revision = options_revision();
  cr_assert_neq(options_set_int("renderer", 99), ASCIICHAT_OK);
  CLEAR_ERRNO();
  cr_assert_eq(GET_OPTION(renderer), ASCII_RENDERER_LUMINANCE);
  cr_assert_eq(options_revision(), renderer_revision);
  cr_assert_eq(options_set_int("color_mode", TERM_COLOR_AUTO), ASCIICHAT_OK);
  cr_assert_eq(options_set_int("width", 80), ASCIICHAT_OK);
  const options_t *borrowed = options_get();
  uint64_t before = options_revision();
  options_edit_t edits[] = {
      {.name = "width", .type = OPTIONS_VALUE_INT, .value.integer = 120},
      {.name = "fps", .type = OPTIONS_VALUE_INT, .value.integer = -1}};
  options_patch_t patch = {
      .edits = edits, .count = 2, .expected_revision = OPTIONS_REVISION_ANY};
  cr_assert_neq(options_apply_patch(&patch, NULL), ASCIICHAT_OK);
  cr_assert(GET_OPTION(width) == 80 && options_revision() == before);
  CLEAR_ERRNO();
  edits[1].value.integer = 30;
  options_patch_result_t result;
  cr_assert(options_apply_patch(&patch, &result) == ASCIICHAT_OK &&
            result.changed && result.revision == before + 1);
  cr_assert_eq(GET_OPTION(fps), 30);
  edits[0].value.integer = 100;
  edits[1].value.integer = 0;
  cr_assert_eq(options_apply_patch(&patch, &result), ASCIICHAT_OK);
  cr_assert(result.changed && result.revision == before + 2);
  cr_assert(GET_OPTION(width) == 100 && GET_OPTION(fps) == 0);
  patch.expected_revision = before;
  edits[0].value.integer = 90;
  cr_assert(options_apply_patch(&patch, NULL) == ERROR_INVALID_STATE &&
            GET_OPTION(width) == 100);
  CLEAR_ERRNO();
  cr_assert_neq(options_set_double("speakers_volume", NAN), ASCIICHAT_OK);
  CLEAR_ERRNO();
  cr_assert_neq(options_apply_json("{\"fps\":30,\"fps\":60}", 19,
                                   OPTIONS_REVISION_ANY, OPTIONS_ORIGIN_LOCAL,
                                   NULL),
                ASCIICHAT_OK);
  CLEAR_ERRNO();
  const char nul_key[] = "{\"width\\u0000hidden\":99}";
  cr_assert_neq(options_apply_json(nul_key, sizeof(nul_key) - 1,
                                   OPTIONS_REVISION_ANY, OPTIONS_ORIGIN_LOCAL,
                                   NULL),
                ASCIICHAT_OK);
  cr_assert_eq(GET_OPTION(width), 100);
  CLEAR_ERRNO();
  cr_assert_eq(
      options_apply_json("{\"render_font_size\":8.5,\"audio_fft_size\":2048,"
                         "\"webcam_index\":1,"
                         "\"microphone_channels\":2,\"microphone_channel\":0,"
                         "\"webrtc_ice_timeout\":15000,"
                         "\"webrtc_reconnect_attempts\":5,\"discovery_service_"
                         "url\":\"wss://example.test\"}",
                         strlen("{\"render_font_size\":8.5,\"audio_fft_size\":"
                                "2048,\"webcam_index\":1,"
                                "\"microphone_channels\":2,\"microphone_"
                                "channel\":0,\"webrtc_ice_timeout\":15000,"
                                "\"webrtc_reconnect_attempts\":5,\"discovery_"
                                "service_url\":\"wss://example.test\"}"),
                         OPTIONS_REVISION_ANY, OPTIONS_ORIGIN_LOCAL, NULL),
      ASCIICHAT_OK);
  cr_assert_eq(GET_OPTION(render_font_size), 8.5);
  cr_assert_eq(GET_OPTION(audio_fft_size), 2048);
  cr_assert_eq(GET_OPTION(webcam_index), 1);
  cr_assert_eq(GET_OPTION(microphone_channels), 2);
  cr_assert_eq(GET_OPTION(microphone_channel), 0);
  cr_assert_eq(GET_OPTION(webrtc_ice_timeout_ms), 15000);
  cr_assert_eq(GET_OPTION(webrtc_reconnect_attempts), 5);
  cr_assert_str_eq(GET_OPTION(discovery_service_url), "wss://example.test");
  CLEAR_ERRNO();
  cr_assert_eq(options_set_bool("flip_x", false), ASCIICHAT_OK);
  cr_assert_eq(options_set_bool("flip_y", false), ASCIICHAT_OK);
  before = options_revision();
  platform_thread_t threads[4];
  for (int i = 0; i < 4; ++i)
    cr_assert_eq(platform_thread_create(&threads[i], "settings_writer", writer,
                                        i % 2 ? "flip_x" : "flip_y"),
                 ASCIICHAT_OK);
  while (atomic_load_int(&ready) != 4)
    time_sleep_ns(1000);
  atomic_store_int(&start, 1);
  for (int i = 0; i < 4; ++i)
    cr_assert_eq(thread_join(&threads[i], NULL), ASCIICHAT_OK);
  cr_assert(!GET_OPTION(flip_x) && !GET_OPTION(flip_y));
  cr_assert_eq(options_revision(), before + 2004);
  cr_assert_eq(borrowed->width, 80);
  cr_assert_eq(options_set_bool("matrix_rain", true), ASCIICHAT_OK);
  cr_assert_eq(options_set_bool("fft", true), ASCIICHAT_OK);
  cr_assert(GET_OPTION(fft) && !GET_OPTION(matrix_rain) &&
            !GET_OPTION(waveform));
  options_snapshot_t *snapshot =
      SAFE_MALLOC(sizeof(*snapshot), options_snapshot_t *);
  cr_assert(options_read_snapshot(snapshot) == ASCIICHAT_OK &&
            snapshot->revision == options_revision());
  cr_assert(options_set_bool("fft", true) == ASCIICHAT_OK &&
            snapshot->revision == options_revision());
  SAFE_FREE(snapshot);
  before = options_revision();
  cr_assert(options_retired_snapshot_count() > 0);
  options_state_destroy();
  cr_assert(options_state_init() == ASCIICHAT_OK &&
            options_revision() > before);
  patch.expected_revision = before;
  cr_assert_eq(options_apply_patch(&patch, NULL), ERROR_INVALID_STATE);
  CLEAR_ERRNO();
}

static acip_settings_header_t request(acip_render_settings_t *state,
                                      const char *json, uint32_t expected) {
  uint8_t input[ACIP_SETTINGS_MAX_SIZE], output[ACIP_SETTINGS_MAX_SIZE];
  size_t input_length, output_length;
  acip_settings_header_t header = {
      .schema = 1, .request = 17, .expected_revision = expected};
  cr_assert_eq(
      acip_settings_encode(&header, json, input, sizeof(input), &input_length),
      ASCIICHAT_OK);
  cr_assert_eq(acip_settings_request(state, input, input_length, output,
                                     sizeof(output), &output_length),
               ASCIICHAT_OK);
  const char *effective;
  size_t effective_length;
  cr_assert_eq(acip_settings_decode(output, output_length, &header, &effective,
                                    &effective_length),
               ASCIICHAT_OK);
  cr_assert(header.request == 17 && effective_length > 0);
  return header;
}

static void test_remote(void) {
  acip_render_settings_t clients[2] = {{0}};
  options_t *values = SAFE_MALLOC(sizeof(*values), options_t *);
  *values = options_t_new();
  values->width = 80;
  values->height = 24;
  values->fps = 30;
  values->color_mode = TERM_COLOR_TRUECOLOR;
  values->palette_type = PALETTE_STANDARD;
  for (int i = 0; i < 2; ++i)
    cr_assert_eq(acip_render_settings_prepare(&clients[i], values),
                 ASCIICHAT_OK);
  uint64_t local_revision = options_revision();
  cr_assert_eq(request(&clients[0],
                       "{\"width\":55,\"color_filter\":3,\"render_mode\":2,"
                       "\"palette_type\":6,\"palette_custom\":\" .+#\"}",
                       UINT32_MAX)
                   .status,
               0);
  cr_assert(clients[0].width == 55 &&
            clients[0].caps.palette_type == PALETTE_CUSTOM &&
            !strcmp(clients[0].palette, " .+#"));
  cr_assert(clients[1].width == 80 &&
            clients[1].caps.palette_type == PALETTE_STANDARD);
  cr_assert_eq(request(&clients[1],
                       "{\"renderer\":1,\"palette_explicit\":false}",
                       UINT32_MAX)
                   .status,
               0);
  cr_assert_eq(clients[1].caps.text_renderer, ASCII_RENDERER_GLYPH);
  cr_assert_eq(clients[1].palette_length, 95);
  cr_assert_eq(request(&clients[1],
                       "{\"renderer\":1,\"palette_explicit\":false,\"palette_"
                       "custom\":\" .+#\",\"palette_type\":1}",
                       UINT32_MAX)
                   .status,
               0);
  cr_assert_not(clients[1].caps.palette_explicit);
  cr_assert_eq(clients[1].palette_length, 95);
  cr_assert_eq(request(&clients[1],
                       "{\"palette_type\":1,\"palette_custom\":\" "
                       ".+#\",\"palette_explicit\":false}",
                       UINT32_MAX)
                   .status,
               0);
  cr_assert_not(clients[1].caps.palette_explicit);
  cr_assert_eq(clients[1].palette_length, 95);
  cr_assert_eq(clients[0].caps.text_renderer, ASCII_RENDERER_LUMINANCE);
  cr_assert_eq(
      request(&clients[1],
              "{\"renderer\":1,\"palette_type\":6,\"palette_custom\":\"@#\"}",
              UINT32_MAX)
          .status,
      0);
  cr_assert(clients[1].caps.palette_explicit &&
            !strcmp(clients[1].palette, "@#"));
  acip_render_settings_t glyph_previous = clients[1];
  cr_assert_neq(
      request(&clients[1], "{\"palette_custom\":\"\\u2603\"}", UINT32_MAX)
          .status,
      0);
  cr_assert(!memcmp(&glyph_previous, &clients[1], sizeof(glyph_previous)));
  acip_render_settings_t previous = clients[0];
  cr_assert_neq(
      request(&clients[0], "{\"width\":90,\"password\":\"secret\"}", UINT32_MAX)
          .status,
      0);
  cr_assert(!memcmp(&previous, &clients[0], sizeof(previous)));
  cr_assert_neq(
      request(&clients[0], "{\"width\":90,\"fps\":0}", UINT32_MAX).status, 0);
  cr_assert(!memcmp(&previous, &clients[0], sizeof(previous)));
  cr_assert_eq(request(&clients[0], "{\"fps\":25}", 0).status,
               ERROR_INVALID_STATE);
  cr_assert(!memcmp(&previous, &clients[0], sizeof(previous)));
  cr_assert_eq(options_revision(), local_revision);
  SAFE_FREE(values);
}

static void setup(void) {
  log_init(NULL, LOG_WARN, false, false);
  errno_suppress(true);
  cr_assert_eq(options_state_init(), ASCIICHAT_OK);
}

static void teardown(void) {
  options_state_destroy();
  cr_assert_eq(options_retired_snapshot_count(), 0);
  log_destroy();
}

TestSuite(runtime_settings, .init = setup, .fini = teardown, .timeout = 30);

Test(runtime_settings, flip_defaults) { test_flip_defaults(); }

Test(runtime_settings, transactions) { test_transactions(); }

Test(runtime_settings, remote) { test_remote(); }
