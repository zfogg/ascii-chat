#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <ascii-chat/common.h>
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/thread_pool.h>
#include <ascii-chat/tui/session.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/video/face_follow_image.h>
#include <errno.h>
#include <libplatform/filesystem.h>
#include <libplatform/mmap.h>
#include <string.h>

namespace {
struct RuntimeResourcesFixture {
  RuntimeResourcesFixture() {
    log_init(NULL, LOG_ERROR, false, false);
    REQUIRE(options_state_init() == ASCIICHAT_OK);
  }
  ~RuntimeResourcesFixture() {
    options_state_destroy();
    CLEAR_ERRNO_ALL();
    log_destroy();
  }
};

struct work_t {
  atomic_t ready, release, completed, expired;
};

void *blocked_work(void *arg) {
  work_t *work = static_cast<work_t *>(arg);
  atomic_store_bool(&work->ready, true);
  uint64_t deadline = time_get_ns() + 5 * NS_PER_SEC_INT;
  while (!atomic_load_bool(&work->release) && time_get_ns() < deadline)
    platform_sleep_ms(1);
  if (!atomic_load_bool(&work->release))
    atomic_store_bool(&work->expired, true);
  atomic_fetch_add_u64(&work->completed, 1);
  return NULL;
}

void *count_work(void *arg) {
  atomic_fetch_add_u64(&static_cast<work_t *>(arg)->completed, 1);
  return NULL;
}
} // namespace

TEST_CASE_METHOD(
    RuntimeResourcesFixture,
    "runtime_resources/work_queue_drains_pending_tasks_before_join_and_keeps_"
    "modes_distinct",
    "[runtime_resources] [unit]") {
  work_t work = {};
  thread_pool_t *pool = thread_pool_create_with_workers("drain-contract", 1);
  REQUIRE(pool != NULL);
  REQUIRE(thread_pool_queue_work("blocked", pool, blocked_work, &work) ==
          ASCIICHAT_OK);
  uint64_t deadline = time_get_ns() + 2 * NS_PER_SEC_INT;
  while (!atomic_load_bool(&work.ready) && time_get_ns() < deadline)
    platform_sleep_ms(1);
  bool ready = atomic_load_bool(&work.ready);
  for (unsigned i = 0; i < 8; ++i)
    REQUIRE(thread_pool_queue_work("count", pool, count_work, &work) ==
            ASCIICHAT_OK);
  REQUIRE(thread_pool_spawn(pool, count_work, &work, 1, NULL) ==
          ERROR_INVALID_STATE);
  REQUIRE(thread_pool_queue_work(NULL, pool, count_work, &work) ==
          ERROR_INVALID_PARAM);
  REQUIRE(thread_pool_queue_work("invalid", pool, NULL, &work) ==
          ERROR_INVALID_PARAM);
  REQUIRE(thread_pool_interrupt_all(pool, 0) == ASCIICHAT_OK);
  atomic_store_bool(&work.release, true);
  asciichat_error_t stopped = thread_pool_stop_all(pool);
  size_t count = thread_pool_get_count(pool);
  thread_pool_destroy(pool);
  REQUIRE(ready);
  REQUIRE_FALSE(atomic_load_bool(&work.expired));
  REQUIRE(stopped == ASCIICHAT_OK);
  REQUIRE(count == 0);
  REQUIRE(atomic_load_u64(&work.completed) == 9);
}

TEST_CASE_METHOD(
    RuntimeResourcesFixture,
    "runtime_resources/named_thread_pool_retains_ordered_entries_and_can_be_"
    "stopped_repeatedly",
    "[runtime_resources] [unit]") {
  work_t work = {};
  thread_pool_t *pool = thread_pool_create(NULL);
  REQUIRE(pool != NULL);
  REQUIRE(strcmp(pool->name, "unnamed") == 0);
  REQUIRE(thread_pool_queue_work("wrong-mode", pool, count_work, &work) ==
          ERROR_INVALID_STATE);
  const int order[] = {8, 3, 8, 1};
  for (size_t i = 0; i < ARRAY_SIZE(order); ++i)
    REQUIRE(thread_pool_spawn(pool, blocked_work, &work, order[i],
                              i == 0 ? "first" : NULL) == ASCIICHAT_OK);
  REQUIRE(thread_pool_get_count(pool) == 4);
  REQUIRE(thread_pool_has_threads(pool));
  int previous = 0;
  for (thread_pool_entry_t *entry = pool->threads; entry; entry = entry->next) {
    REQUIRE(entry->stop_id >= previous);
    previous = entry->stop_id;
  }
  atomic_store_bool(&work.release, true);
  REQUIRE(thread_pool_stop_all(pool) == ASCIICHAT_OK);
  REQUIRE(thread_pool_stop_all(pool) == ASCIICHAT_OK);
  REQUIRE(thread_pool_interrupt_all(pool, 0) == ASCIICHAT_OK);
  REQUIRE_FALSE(thread_pool_has_threads(pool));
  REQUIRE(atomic_load_u64(&work.completed) == 4);
  thread_pool_destroy(pool);
  thread_pool_destroy(NULL);
  REQUIRE(thread_pool_create_with_workers(NULL, 0) == NULL);
  REQUIRE(thread_pool_spawn(NULL, count_work, &work, 1, NULL) ==
          ERROR_INVALID_PARAM);
  REQUIRE(thread_pool_queue_work("x", NULL, count_work, &work) ==
          ERROR_INVALID_PARAM);
  REQUIRE(thread_pool_stop_all(NULL) == ERROR_INVALID_PARAM);
  REQUIRE(thread_pool_interrupt_all(NULL, 0) == ERROR_INVALID_PARAM);
  REQUIRE(thread_pool_get_count(NULL) == 0);
}

TEST_CASE_METHOD(
    RuntimeResourcesFixture,
    "runtime_resources/memory_mapping_persists_bytes_preserves_larger_files_"
    "and_supports_repeated_close",
    "[runtime_resources] [unit]") {
  char path[PLATFORM_MAX_PATH_LENGTH];
  int fd = -1;
  REQUIRE(platform_create_temp_file(path, sizeof(path), "mapping-contract",
                                    &fd) == 0);
  REQUIRE(platform_close(fd) == 0);
  platform_mmap_t map;
  platform_mmap_init(&map);
  REQUIRE_FALSE(platform_mmap_is_valid(&map));
  REQUIRE(platform_mmap_open("mapping", path, 4096, &map) == ASCIICHAT_OK);
  REQUIRE(platform_mmap_is_valid(&map));
  REQUIRE(map.size == 4096);
  memcpy(map.addr, "persistent\0bytes", 16);
  platform_mmap_sync(&map, false);
  platform_mmap_sync(&map, true);
  platform_mmap_close(&map);
  platform_mmap_close(&map);
  REQUIRE_FALSE(platform_mmap_is_valid(&map));
  REQUIRE(map.size == 0);
#ifndef _WIN32
  REQUIRE(map.fd == -1);
#endif
  REQUIRE(platform_mmap_open("smaller", path, 32, &map) == ASCIICHAT_OK);
  REQUIRE(map.size == 4096);
  REQUIRE(memcmp(map.addr, "persistent\0bytes", 16) == 0);
  platform_mmap_close(&map);
  REQUIRE(platform_unlink(path) == 0);
  REQUIRE(platform_mmap_open(NULL, path, 1, &map) != ASCIICHAT_OK);
  REQUIRE(platform_mmap_open("x", NULL, 1, &map) != ASCIICHAT_OK);
  REQUIRE(platform_mmap_open("x", path, 1, NULL) != ASCIICHAT_OK);
  REQUIRE(platform_mmap_open("x", path, 0, &map) != ASCIICHAT_OK);
  platform_mmap_init(NULL);
  platform_mmap_close(NULL);
  platform_mmap_sync(NULL, false);
  platform_mmap_sync(&map, false);
  REQUIRE_FALSE(platform_mmap_is_valid(NULL));
}

TEST_CASE_METHOD(
    RuntimeResourcesFixture,
    "runtime_resources/file_errors_include_the_path_and_binary_cache_is_"
    "reusable_after_cleanup",
    "[runtime_resources] [unit]") {
  const int read_codes[] = {ENOENT, EACCES, EISDIR, EIO};
  for (size_t i = 0; i < ARRAY_SIZE(read_codes); ++i) {
    errno = read_codes[i];
    REQUIRE(strstr(file_read_error_message("fixture-path"), "fixture-path") !=
            NULL);
  }
  const int write_codes[] = {ENOENT, EACCES, EROFS, ENOSPC, EISDIR, EIO};
  for (size_t i = 0; i < ARRAY_SIZE(write_codes); ++i) {
    errno = write_codes[i];
    REQUIRE(strstr(file_write_error_message("fixture-path"), "fixture-path") !=
            NULL);
  }
  for (unsigned cycle = 0; cycle < 2; ++cycle) {
    REQUIRE_FALSE(platform_is_binary_in_path(NULL));
    REQUIRE_FALSE(platform_is_binary_in_path(""));
    REQUIRE(platform_is_binary_in_path("cmake"));
    REQUIRE(platform_is_binary_in_path("cmake"));
    REQUIRE_FALSE(
        platform_is_binary_in_path("ascii-coverage-nonexistent-command-78261"));
    REQUIRE_FALSE(
        platform_is_binary_in_path("ascii-coverage-nonexistent-command-78261"));
    platform_cleanup_binary_path_cache();
    platform_cleanup_binary_path_cache();
  }
}

TEST_CASE_METHOD(
    RuntimeResourcesFixture,
    "runtime_resources/session_keyboard_changes_wrap_modes_clamp_volume_and_"
    "restore_mute_level",
    "[runtime_resources] [unit]") {
  double saved = 0;
  REQUIRE(options_set_double("speakers_volume", 0.05) == ASCIICHAT_OK);
  REQUIRE(ui_session_key(KEY_DOWN, &saved) == UI_ACTION_VOLUME);
  REQUIRE(GET_OPTION(speakers_volume) == Catch::Approx(0.0).margin(1e-6));
  REQUIRE(ui_session_key(KEY_M, &saved) == UI_ACTION_SETTINGS);
  REQUIRE(GET_OPTION(speakers_volume) == Catch::Approx(0.5).margin(1e-6));
  ui_session_key(KEY_M, &saved);
  REQUIRE(GET_OPTION(speakers_volume) == Catch::Approx(0.0).margin(1e-6));
  ui_session_key(KEY_M, &saved);
  REQUIRE(GET_OPTION(speakers_volume) == Catch::Approx(0.5).margin(1e-6));
  REQUIRE(options_set_double("speakers_volume", 0.95) == ASCIICHAT_OK);
  ui_session_key(KEY_UP, &saved);
  REQUIRE(GET_OPTION(speakers_volume) == Catch::Approx(1.0).margin(1e-6));
  REQUIRE(options_set_int("color_mode", 0) == ASCIICHAT_OK);
  for (int i = 1; i <= 4; ++i) {
    ui_session_key(KEY_C, &saved);
    REQUIRE(GET_OPTION(color_mode) == i % 4);
  }
  REQUIRE(options_set_int("render_mode", 0) == ASCIICHAT_OK);
  for (int i = 1; i <= 3; ++i) {
    ui_session_key(KEY_R, &saved);
    REQUIRE(static_cast<int>(GET_OPTION(render_mode)) == i % 3);
  }
  REQUIRE(options_set_int("color_filter", 0) == ASCIICHAT_OK);
  for (int i = 1; i <= 13; ++i) {
    ui_session_key(KEY_F, &saved);
    REQUIRE(static_cast<int>(GET_OPTION(color_filter)) == i % 13);
  }
  const keyboard_key_t keys[] = {static_cast<keyboard_key_t>('x'),
                                 static_cast<keyboard_key_t>('y'), KEY_1,
                                 static_cast<keyboard_key_t>('w'), KEY_MINUS};
  const char *names[] = {"flip_x", "flip_y", "matrix_rain", "face_follow",
                         "fps_counter"};
  for (size_t i = 0; i < ARRAY_SIZE(keys); ++i) {
    REQUIRE(options_set_bool(names[i], false) == ASCIICHAT_OK);
    REQUIRE(ui_session_key(keys[i], &saved) == UI_ACTION_SETTINGS);
    bool enabled[] = {GET_OPTION(flip_x), GET_OPTION(flip_y),
                      GET_OPTION(matrix_rain), GET_OPTION(face_follow),
                      GET_OPTION(fps_counter)};
    REQUIRE(enabled[i]);
    REQUIRE(ui_session_key(keys[i], &saved) == UI_ACTION_SETTINGS);
    bool disabled[] = {GET_OPTION(flip_x), GET_OPTION(flip_y),
                       GET_OPTION(matrix_rain), GET_OPTION(face_follow),
                       GET_OPTION(fps_counter)};
    REQUIRE_FALSE(disabled[i]);
  }
  ui_session_key(static_cast<keyboard_key_t>('z'), &saved);
  REQUIRE(GET_OPTION(zalgo) == 8);
  ui_session_key(static_cast<keyboard_key_t>('Z'), &saved);
  REQUIRE(GET_OPTION(zalgo) == 0);
  REQUIRE(ui_session_key(KEY_QUESTION, &saved) == UI_ACTION_HELP);
  REQUIRE(ui_session_key(KEY_ESCAPE, &saved) == UI_ACTION_CLOSE);
  REQUIRE(ui_session_key(KEY_LEFT, &saved) == UI_ACTION_SEEK_BACK);
  REQUIRE(ui_session_key(KEY_RIGHT, &saved) == UI_ACTION_SEEK_FORWARD);
  REQUIRE(ui_session_key(KEY_SPACE, &saved) == UI_ACTION_PAUSE);
  REQUIRE(ui_session_key(static_cast<keyboard_key_t>('['), &saved) ==
          UI_ACTION_TOGGLE_MEDIA);
  REQUIRE(ui_session_key(static_cast<keyboard_key_t>(']'), &saved) ==
          UI_ACTION_LOGS);
  REQUIRE(ui_session_key(KEY_BACKTICK, &saved) == UI_ACTION_DEBUG);
  REQUIRE(ui_session_key(KEY_NONE, &saved) == UI_ACTION_NONE);
}

TEST_CASE_METHOD(
    RuntimeResourcesFixture,
    "runtime_resources/face_follow_processing_bounds_output_and_preserves_"
    "uniform_source_pixels",
    "[runtime_resources] [unit]") {
  face_follow_image_t *context = NULL;
  image_t *image = image_new(80, 40);
  REQUIRE(image != NULL);
  for (unsigned i = 0; i < 80 * 40; ++i)
    image->pixels[i] = {11, 22, 33};
  REQUIRE(face_follow_image_process(&context, image, 1, false, false, 40, 20) ==
          image);
  REQUIRE(context == NULL);
  image_t *out =
      face_follow_image_process(&context, image, 2, false, true, 40, 20);
  REQUIRE(out != NULL);
  REQUIRE(context != NULL);
  REQUIRE(out->w == 40);
  REQUIRE(out->h == 20);
  for (unsigned i = 0; i < 40 * 20; ++i) {
    REQUIRE(out->pixels[i].r == 11);
    REQUIRE(out->pixels[i].g == 22);
    REQUIRE(out->pixels[i].b == 33);
  }
  REQUIRE(face_follow_image_process(&context, image, 2.01, false, true, 40,
                                    20) == out);
  out = face_follow_image_process(&context, image, 3, false, true, 20, 10);
  REQUIRE(out->w == 20);
  REQUIRE(out->h == 10);
  REQUIRE(face_follow_image_process(&context, NULL, 4, true, false, 20, 10) ==
          NULL);
  face_follow_image_destroy(context);
  face_follow_image_destroy(NULL);
  image_destroy(image);
}
