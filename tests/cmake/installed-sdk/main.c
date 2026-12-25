#include <ascii-chat/audio/visualization.h>
#include <ascii-chat/common.h>
#include <ascii-chat/network/acip/settings.h>
#include <ascii-chat/session/capture.h>
#include <ascii-chat/util/password.h>
#include <ascii-chat/version.h>
#include <ascii-chat/video/anim/waveform.h>
#include <ascii-chat/video/ascii/render/render.h>
#include <stdio.h>
#include <string.h>

#if __has_include(<ascii-chat/discovery/database.h>) ||                        \
    __has_include(<ascii-chat/otel.h>)
#error "Implementation headers must stay out of the SDK"
#endif

static bool check_rendering(const char *path) {
  const session_capture_config_t capture_config = {
      .type = MEDIA_SOURCE_FILE, .path = path, .target_fps = 30};
  session_capture_ctx_t *capture = session_capture_create(&capture_config);
  if (!capture) {
    return false;
  }

  // File decoding runs on the prefetch thread.
  const image_t *image = NULL;
  for (int attempt = 0; attempt < 60 && !image; ++attempt) {
    image = session_capture_read_frame(capture);
    if (!image) {
      session_capture_sleep_for_fps(capture);
    }
  }
  const ascii_render_options_t options = {.kind = ASCII_RENDERER_LUMINANCE,
                                          .color = ASCII_COLOR_NONE,
                                          .palette = " .:-=+*#%@"};
  char *text = image ? ascii_render_image(image, &options) : NULL;
  bool rendered = text && *text;
  asciichat_free(text);
  session_capture_destroy(capture);
  return rendered;
}

static bool check_renderers(void) {
  rgb_pixel_t pixels[64] = {0};
  image_t image = {.w = 8, .h = 8, .pixels = pixels};
  char *luminance = ascii_luminance_render(
      &image, " .:-=+*#%@", ASCII_COLOR_NONE, false, false, NULL);
  char *glyph = ascii_glyph_render(&image, ASCII_COLOR_NONE, NULL, NULL, false);
  bool rendered = luminance && *luminance && glyph && *glyph;
  asciichat_free(luminance);
  asciichat_free(glyph);
  return rendered;
}

static bool check_visualization(void) {
  const float samples[] = {-1.f, -.5f, 0.f, .5f, 1.f};
  audio_visualization_submit(AUDIO_VISUALIZATION_SOURCE_MEDIA, samples,
                             sizeof(samples) / sizeof(samples[0]));
  char *text = audio_visualization_render_waveform(
      20, 8, AUDIO_VISUALIZATION_SOURCE_MEDIA, false,
      AUDIO_VISUALIZATION_COLOR_STANDARD, false, false);
  bool rendered = text && *text;
  asciichat_free(text);
  return rendered;
}

static bool check_acip(void) {
  const acip_settings_header_t outgoing = {.schema = ACIP_SETTINGS_SCHEMA,
                                           .request = 37};
  const char settings[] = "{}";
  uint8_t wire[64];
  size_t written;
  if (acip_settings_encode(&outgoing, settings, wire, sizeof(wire), &written) !=
      ASCIICHAT_OK) {
    return false;
  }
  acip_settings_header_t incoming;
  const char *decoded;
  size_t length;
  return acip_settings_decode(wire, written, &incoming, &decoded, &length) ==
             ASCIICHAT_OK &&
         incoming.request == outgoing.request &&
         length == sizeof(settings) - 1 &&
         memcmp(decoded, settings, length) == 0;
}

int main(int argc, char **argv) {
  semantic_version_t version = version_parse(ASCII_CHAT_VERSION_STRING);
  if (argc > 2 || !version.valid || version.major != ASCII_CHAT_VERSION_MAJOR) {
    return 1;
  }
  if (argc == 1) {
    puts(ASCII_CHAT_VERSION_STRING);
    return 0;
  }
  if (asciichat_shared_init_embedded() != ASCIICHAT_OK) {
    return 2;
  }
  bool rendered = check_rendering(argv[1]);
  bool renderers = check_renderers();
  bool visualization = check_visualization();
  bool acip = check_acip();
  const char password[] = "SDK-fixture-21!";
  bool password_policy =
      password_validate(password, sizeof(password) - 1) == PASSWORD_POLICY_OK;
  asciichat_shared_destroy();
  if (!rendered || !renderers || !visualization || !acip || !password_policy) {
    fprintf(stderr,
            "SDK checks: media=%d renderers=%d visualization=%d ACIP=%d "
            "password=%d\n",
            rendered, renderers, visualization, acip, password_policy);
    return 3;
  }
  puts(ASCII_CHAT_VERSION_STRING);
  return 0;
}
