#include <ascii-chat/audio/visualization.h>
#include <ascii-chat/common.h>
#include <ascii-chat/network/acip/settings.h>
#include <ascii-chat/session/capture.h>
#include <ascii-chat/util/password.h>
#include <ascii-chat/version.h>
#include <ascii-chat/video/anim/waveform.h>
#include <ascii-chat/video/ascii/render/render.h>
#include <libplatform/atomic.h>
#include <libplatform/cond.h>
#include <libplatform/mutex.h>
#include <libplatform/rwlock.h>
#include <stdio.h>
#include <string.h>

#if defined(SDK_CONSUMER_EXPECT_DEBUG) && defined(NDEBUG)
#error "Debug SDK consumer must compile without NDEBUG"
#endif
#if defined(SDK_CONSUMER_EXPECT_RELEASE_ABI)
_Static_assert(
    LIBPLATFORM_DEBUG_SYNC == 0,
    "Release SDK must freeze LIBPLATFORM_DEBUG_SYNC=0 in abi_config.h");
#endif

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

static bool check_platform_sync_abi(void) {
  const uint64_t guard_magic = 0xDEADBEEFCAFEBABEULL;

  struct {
    mutex_t first;
    mutex_t second;
  } adj_mutex = {0};
  if (mutex_init(&adj_mutex.first, "sdk_first") != 0 ||
      mutex_init(&adj_mutex.second, "sdk_second") != 0) {
    return false;
  }
  for (int i = 0; i < 8; ++i) {
    if (mutex_lock(&adj_mutex.first) != 0 ||
        mutex_unlock(&adj_mutex.first) != 0) {
      return false;
    }
  }
  if (mutex_destroy(&adj_mutex.second) != 0 ||
      mutex_destroy(&adj_mutex.first) != 0) {
    return false;
  }

  struct {
    mutex_t mutex;
    volatile int initialized;
  } static_like = {.initialized = 2};
  if (mutex_init(&static_like.mutex, "sdk_static") != 0 ||
      mutex_lock(&static_like.mutex) != 0 || static_like.initialized != 2 ||
      mutex_unlock(&static_like.mutex) != 0 || static_like.initialized != 2 ||
      mutex_destroy(&static_like.mutex) != 0) {
    return false;
  }

  struct {
    rwlock_t lock;
    uint64_t guard;
  } adj_rwlock = {.guard = guard_magic};
  if (rwlock_init(&adj_rwlock.lock, "sdk_rwlock") != 0 ||
      rwlock_rdlock(&adj_rwlock.lock) != 0 ||
      rwlock_rdunlock(&adj_rwlock.lock) != 0 ||
      rwlock_wrlock(&adj_rwlock.lock) != 0 ||
      rwlock_wrunlock(&adj_rwlock.lock) != 0 ||
      adj_rwlock.guard != guard_magic ||
      rwlock_destroy(&adj_rwlock.lock) != 0) {
    return false;
  }

  struct {
    cond_t cond;
    uint64_t guard;
  } adj_cond = {.guard = guard_magic};
  if (cond_init(&adj_cond.cond, "sdk_cond") != 0 ||
      cond_signal(&adj_cond.cond) != 0 || cond_broadcast(&adj_cond.cond) != 0 ||
      adj_cond.guard != guard_magic || cond_destroy(&adj_cond.cond) != 0) {
    return false;
  }

  struct {
    atomic_t value;
    uint64_t guard;
  } adj_atomic = {.guard = guard_magic};
  atomic_store_u64(&adj_atomic.value, 42);
  if (atomic_load_u64(&adj_atomic.value) != 42 ||
      adj_atomic.guard != guard_magic) {
    return false;
  }

  int target = 7;
  struct {
    atomic_ptr_t ptr;
    uint64_t guard;
  } adj_ptr = {.guard = guard_magic};
  atomic_ptr_store(&adj_ptr.ptr, &target);
  if (atomic_ptr_load(&adj_ptr.ptr) != &target ||
      adj_ptr.guard != guard_magic) {
    return false;
  }

  return true;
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
  bool sync_abi = check_platform_sync_abi();
  const char password[] = "SDK-fixture-21!";
  bool password_policy =
      password_validate(password, sizeof(password) - 1) == PASSWORD_POLICY_OK;
  asciichat_shared_destroy();
  if (!rendered || !renderers || !visualization || !acip || !sync_abi ||
      !password_policy) {
    fprintf(stderr,
            "SDK checks: media=%d renderers=%d visualization=%d ACIP=%d "
            "sync_abi=%d password=%d\n",
            rendered, renderers, visualization, acip, sync_abi,
            password_policy);
    return 3;
  }
  puts(ASCII_CHAT_VERSION_STRING);
  return 0;
}
