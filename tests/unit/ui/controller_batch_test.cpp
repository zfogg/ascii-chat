#include <ascii-chat/options/rcu.h>
#include <ascii-chat/tests/logging.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/tui/prompt.h>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/filesystem.h>
#include <libplatform/system.h>
#include <options/options.h>
#include <string.h>
#include <string>

struct ControllerBatchFixture {
  ControllerBatchFixture() { REQUIRE(options_state_init() == ASCIICHAT_OK); }
  ~ControllerBatchFixture() { options_state_destroy(); }
};

class stdout_capture final {
public:
  stdout_capture()
      : saved_fd_(platform_dup(STDOUT_FILENO)), file_(platform_tmpfile()) {
    REQUIRE(saved_fd_ >= 0);
    REQUIRE(file_ != nullptr);
    fflush(stdout);
    REQUIRE(platform_dup2(platform_fileno(file_), STDOUT_FILENO) ==
            ASCIICHAT_OK);
  }

  ~stdout_capture() {
    if (file_ != nullptr)
      fflush(stdout);
    if (saved_fd_ >= 0) {
      platform_dup2(saved_fd_, STDOUT_FILENO);
      platform_close(saved_fd_);
    }
    if (file_ != nullptr)
      fclose(file_);
  }

  std::string read() {
    fflush(stdout);
    REQUIRE(fseek(file_, 0, SEEK_SET) == 0);
    std::string result;
    char buffer[256];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), file_)) != 0)
      result.append(buffer, count);
    return result;
  }

private:
  int saved_fd_;
  FILE *file_;
};

TEST_CASE_METHOD(ControllerBatchFixture,
                 "controller_batch/utf8_chunk_trim_does_not_read_past_chunk",
                 "[controller_batch] [unit]") {
  char data[32769];
  memset(data, 'A', sizeof(data));
  // This byte belongs to the next chunk and must not affect the boundary.
  data[32768] = (char)0x80;
  REQUIRE((ui_controller_trim_utf8_chunk(data, 32768)) == (32768));
}

static void render_snapshot(terminal_size_t size, const void *snapshot) {
  REQUIRE(ui_controller_is_owner());
  REQUIRE((size.cols) == (32));
  REQUIRE((size.rows) == (12));
  REQUIRE((ui_controller_size().cols) == (32));
  REQUIRE((ui_controller_printf(-1, "%s %d\n", (const char *)snapshot,
                                size.rows)) == (ASCIICHAT_OK));
}

TEST_CASE_METHOD(
    ControllerBatchFixture,
    "controller_batch/redirected_output_is_synchronous_and_restores_ownership",
    "[controller_batch] [unit]") {
  options_t options = *options_get();
  options.width = 32;
  options.height = 12;
  options_state_set(&options);
  char path[1024];
  int fd;
  REQUIRE((platform_create_temp_file(path, sizeof(path), "ascii-batch", &fd)) ==
          (0));
  terminal_size_t minimum = {.cols = 8, .rows = 4};
  const char snapshot[] = "rendered";
  REQUIRE(!(ui_controller_is_owner()));
  REQUIRE((ui_controller_submit(UI_SCREEN_STATUS, fd, minimum, render_snapshot,
                                snapshot, sizeof(snapshot))) == (ASCIICHAT_OK));
  REQUIRE(!(ui_controller_is_owner()));
  REQUIRE(!(ui_controller_is_presenting()));
  REQUIRE((ui_controller_write(fd, "direct\n", 7)) == (ASCIICHAT_OK));
  REQUIRE((ui_controller_present(UI_SCREEN_STATUS, fd, minimum, "frame\n",
                                 6)) == (ASCIICHAT_OK));
  REQUIRE((ui_controller_present_retained(UI_SCREEN_STATUS, fd, minimum,
                                          "retained\n", 9)) == (ASCIICHAT_OK));
  ui_controller_finish(fd, "done\n", 5);
  platform_close(fd);
  FILE *stream = platform_fopen("batch-test", path, "r");
  REQUIRE((stream) != nullptr);
  char output[1024] = {0};
  size_t length = fread(output, 1, sizeof(output) - 1, stream);
  REQUIRE((length) > (0));
  REQUIRE((strstr(output, "rendered 12\n")) != nullptr);
  REQUIRE((strstr(output, "direct\n")) != nullptr);
  REQUIRE((strstr(output, "frame\n")) != nullptr);
  REQUIRE((strstr(output, "retained\n")) != nullptr);
  REQUIRE((strstr(output, "done\n")) != nullptr);
  fclose(stream);
  REQUIRE((platform_delete_temp_file(path)) == (0));
}

TEST_CASE_METHOD(ControllerBatchFixture,
                 "controller_batch/"
                 "invalid_snapshots_and_frames_are_rejected_before_rendering",
                 "[controller_batch] [unit]") {
  terminal_size_t minimum = {.cols = 8, .rows = 4};
  const char snapshot[] = "unused";
  REQUIRE((ui_controller_submit(UI_SCREEN_COUNT, -1, minimum, render_snapshot,
                                snapshot, sizeof(snapshot))) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((ui_controller_submit(UI_SCREEN_STATUS, -1, minimum, NULL, snapshot,
                                sizeof(snapshot))) == (ERROR_INVALID_PARAM));
  REQUIRE((ui_controller_submit(UI_SCREEN_STATUS, -1, minimum, render_snapshot,
                                NULL, sizeof(snapshot))) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((ui_controller_submit(UI_SCREEN_STATUS, -1, minimum, render_snapshot,
                                snapshot, 0)) == (ERROR_INVALID_PARAM));
  minimum.cols = 0;
  REQUIRE((ui_controller_submit(UI_SCREEN_STATUS, -1, minimum, render_snapshot,
                                snapshot, sizeof(snapshot))) ==
          (ERROR_INVALID_PARAM));
  minimum.cols = 8;
  REQUIRE((ui_controller_present(UI_SCREEN_STATUS, -1, minimum, NULL, 1)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((ui_controller_present(UI_SCREEN_STATUS, -1, minimum, snapshot, 0)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((ui_controller_present(UI_SCREEN_STATUS, -1, minimum, snapshot,
                                 UI_CONTROLLER_MAX_FRAME_BYTES + 1)) ==
          (ERROR_INVALID_PARAM));
  REQUIRE((ui_controller_write(-1, NULL, 1)) == (ASCIICHAT_OK));
  REQUIRE((ui_controller_write(-1, snapshot, 0)) == (ASCIICHAT_OK));
  REQUIRE(!(ui_controller_is_owner()));
}

TEST_CASE_METHOD(
    ControllerBatchFixture,
    "controller_batch/prompt_dismissal_terminates_redirected_output",
    "[controller_batch] [unit]") {
  stdout_capture capture;
  REQUIRE(!(ui_controller_is_presenting()));
  ui_prompt_dismiss(-1);
  ui_prompt_remove();
  REQUIRE((capture.read()) == (std::string("\r\n\r\n")));
}

static void dismiss_over_sync(terminal_size_t size, const void *snapshot) {
  (void)size;
  (void)snapshot;
  REQUIRE(ui_controller_is_owner());
  REQUIRE((ui_controller_current_screen()) == (UI_SCREEN_SYNC));
  REQUIRE((ui_controller_state().screen) == (-1));
  ui_prompt_dismiss(UI_SCREEN_SYNC);
}

TEST_CASE_METHOD(
    ControllerBatchFixture,
    "controller_batch/sync_mailbox_dismissal_does_not_emit_batch_newline",
    "[controller_batch] [unit]") {
  stdout_capture capture;
  ui_controller_select_interactive(UI_SCREEN_SYNC);
  const bool snapshot = true;
  asciichat_error_t result = ui_controller_submit(
      UI_SCREEN_STATUS, STDOUT_FILENO, (terminal_size_t){.cols = 8, .rows = 4},
      dismiss_over_sync, &snapshot, sizeof(snapshot));
  ui_controller_select_interactive(-1);
  REQUIRE((result) == (ASCIICHAT_OK));
  REQUIRE((ui_controller_write(STDOUT_FILENO, "sentinel", 8)) ==
          (ASCIICHAT_OK));
  REQUIRE((capture.read()) == (std::string("sentinel")));
}
