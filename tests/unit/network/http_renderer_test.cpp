#include <catch2/catch_test_macros.hpp>
#include <common/http_renderer.h>
#include <string>

TEST_CASE("http_renderer/request_initializes_safe_defaults",
          "[http_renderer] [unit]") {
  http_render_request_t request;
  http_render_request_init(&request);
  REQUIRE((request.source.type) == (HTTP_RENDER_SOURCE_UPLOAD));
  REQUIRE((request.output_type) == (HTTP_RENDER_OUTPUT_TEXT));
  REQUIRE((request.source.body_length) == (0));
  REQUIRE(!(request.restricted));
}

TEST_CASE("http_renderer/result_destroy_is_idempotent",
          "[http_renderer] [unit]") {
  http_render_result_t result = {0};
  result.ascii = SAFE_MALLOC(4, char *);
  SAFE_STRNCPY(result.ascii, "abc", 4);
  result.ascii_length = 3;
  http_render_result_destroy(&result);
  http_render_result_destroy(&result);
  REQUIRE((result.ascii) == nullptr);
  REQUIRE((result.ascii_length) == (0));
}

TEST_CASE("http_renderer/result_collects_bounded_text_frames",
          "[http_renderer] [unit]") {
  http_render_result_t result = {0};
  REQUIRE((http_render_result_add_text_frame(&result, "first", 5, 0)) ==
          (ASCIICHAT_OK));
  REQUIRE((http_render_result_add_text_frame(&result, "second", 6, 40)) ==
          (ASCIICHAT_OK));
  REQUIRE((result.frame_count) == (2));
  REQUIRE(std::strcmp((result.frames[1].text), ("second")) == 0);
  REQUIRE((result.frames[1].timestamp_ms) == (40));
  http_render_result_destroy(&result);
  REQUIRE((result.frames) == nullptr);
}

TEST_CASE("http_renderer/result_rejects_excess_frames",
          "[http_renderer] [unit]") {
  http_render_result_t result = {0};
  for (size_t i = 0; i < HTTP_RENDERER_MAX_FRAMES_DEFAULT; ++i)
    REQUIRE((http_render_result_add_file_frame(&result, "frame.png", i)) ==
            (ASCIICHAT_OK));
  REQUIRE((http_render_result_add_file_frame(&result, "overflow.png", 0)) ==
          (ERROR_BUFFER_OVERFLOW));
  http_render_result_destroy(&result);
}

TEST_CASE("http_renderer/configured_frame_limit_preserves_existing_frames",
          "[http_renderer][unit]") {
  http_render_result_t result = {};
  result.max_frames = 1;
  REQUIRE(http_render_result_add_text_frame(&result, "first", 5, 7) ==
          ASCIICHAT_OK);
  CHECK(http_render_result_add_file_frame(&result, "second.png", 8) ==
        ERROR_BUFFER_OVERFLOW);
  REQUIRE(result.frame_count == 1);
  CHECK(std::string(result.frames[0].text) == "first");
  CHECK(result.frames[0].timestamp_ms == 7);
  http_render_result_destroy(&result);
}

TEST_CASE("http_renderer/default_limits", "[http_renderer][unit]") {
  CHECK(HTTP_RENDERER_MAX_OUTPUT_DEFAULT == 1000000000);
  CHECK(HTTP_RENDERER_MAX_INLINE_OUTPUT_DEFAULT == 500000);
  CHECK(HTTP_RENDERER_MAX_FRAMES_DEFAULT == 36000);
}

TEST_CASE("http_renderer/animated_gif_uses_borrowed_frames_and_respects_limits",
          "[http_renderer][unit]") {
  // Three 2×2 RGB frames generated for this test.
  static const unsigned char gif[] = {
      0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x02, 0x00, 0x02, 0x00, 0x81, 0x00,
      0x00, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x21, 0xff, 0x0b, 0x4e, 0x45, 0x54, 0x53, 0x43, 0x41, 0x50, 0x45,
      0x32, 0x2e, 0x30, 0x03, 0x01, 0x00, 0x00, 0x00, 0x21, 0xf9, 0x04, 0x00,
      0x0a, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02,
      0x00, 0x00, 0x08, 0x06, 0x00, 0x01, 0x08, 0x04, 0x10, 0x10, 0x00, 0x21,
      0xf9, 0x04, 0x01, 0x0a, 0x00, 0x01, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00,
      0x02, 0x00, 0x02, 0x00, 0x81, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x06, 0x00, 0x01, 0x08, 0x04, 0x10,
      0x10, 0x00, 0x21, 0xf9, 0x04, 0x01, 0x0a, 0x00, 0x01, 0x00, 0x2c, 0x00,
      0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x81, 0x00, 0x00, 0xff, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x06, 0x00, 0x01,
      0x08, 0x04, 0x10, 0x10, 0x00, 0x3b,
  };
  struct temporary_directory {
    char path[PLATFORM_MAX_PATH_LENGTH] = {};
    ~temporary_directory() {
      if (path[0])
        (void)platform_rmdir_recursive(path);
    }
  } directory;
  REQUIRE(platform_mkdtemp(directory.path, sizeof(directory.path),
                           "ascii-http-gif-test") == ASCIICHAT_OK);
  std::string path = std::string(directory.path) + "/frames.gif";
  FILE *file = platform_fopen("http-render-gif-test", path.c_str(), "wb");
  REQUIRE(file != nullptr);
  size_t written = fwrite(gif, 1, sizeof(gif), file);
  int closed = fclose(file);
  REQUIRE(written == sizeof(gif));
  REQUIRE(closed == 0);

  http_render_request_t request;
  http_render_request_init(&request);
  request.max_frames = 2;
  http_render_result_t result = {};
  REQUIRE(http_renderer_render_file(path.c_str(), &request, &result, nullptr) ==
          ASCIICHAT_OK);
  CHECK(result.frame_count == 2);
  http_render_result_destroy(&result);

  request.max_output_bytes = 1;
  CHECK(http_renderer_render_file(path.c_str(), &request, &result, nullptr) ==
        ERROR_BUFFER_OVERFLOW);
  CHECK(result.frame_count == 0);
  http_render_result_destroy(&result);
  CLEAR_ERRNO_ALL();
}

TEST_CASE("http_renderer/service_reaps_failed_normalized_jobs",
          "[http_renderer] [unit]") {
  http_renderer_t *renderer = NULL;
  http_renderer_config_t config = {
      .max_jobs = 1, .max_input_bytes = 1024, .max_output_bytes = 1024};
  REQUIRE((http_renderer_init(&renderer, &config)) == (ASCIICHAT_OK));
  http_render_request_t request;
  http_render_request_init(&request);
  request.source.type = HTTP_RENDER_SOURCE_FILE;
  http_renderer_job_t *job = NULL;
  REQUIRE((http_renderer_submit(renderer, &request, NULL, &job)) ==
          (ASCIICHAT_OK));
  http_renderer_job_wait(job);
  REQUIRE((job->result.error) != (ASCIICHAT_OK));
  http_renderer_reap(renderer, false);
  http_renderer_destroy(&renderer);
  REQUIRE((renderer) == nullptr);
}
