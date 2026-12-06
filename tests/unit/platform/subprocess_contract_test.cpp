#include <ascii-chat/log/log.h>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/system.h>
#include <string.h>

static void setup(void) { log_init(NULL, LOG_FATAL, false, false); }
#ifndef _WIN32
#include <signal.h>
#include <unistd.h>

extern "C" {
#include <deps/ascii-chat-deps/libplatform/lib/posix/terminal.h>
}

TEST_CASE("subprocess_contract/closed_gate_with_ignored_sigpipe_does_not_block",
          "[subprocess_contract] [unit]") {
  int gate[2];
  REQUIRE((pipe(gate)) == (0));
  close(gate[0]);
  struct sigaction ignore = {.sa_handler = SIG_IGN}, previous;
  sigemptyset(&ignore.sa_mask);
  REQUIRE((sigaction(SIGPIPE, &ignore, &previous)) == (0));
  bool released = terminal_release_subprocess_gate(gate[1]);
  REQUIRE((sigaction(SIGPIPE, &previous, NULL)) == (0));
  close(gate[1]);
  REQUIRE(!(released));
}

TEST_CASE("subprocess_contract/"
          "capture_preserves_empty_arguments_and_shell_metacharacters",
          "[subprocess_contract] [unit]") {
  const char *args[] = {"printf",    "<%s>|<%s>|<%s>|<%s>", "",
                        "two words", "$(echo changed);*",   "single'quote",
                        NULL};
  char output[256];
  REQUIRE((platform_execute_subprocess("/usr/bin/printf", args, output,
                                       sizeof(output), NULL, NULL)) == (0));
  REQUIRE(std::strcmp((output),
                      ("<>|<two words>|<$(echo changed);*>|<single'quote>")) ==
          0);
}
TEST_CASE(
    "subprocess_contract/"
    "executable_is_independent_of_display_name_and_exit_status_is_preserved",
    "[subprocess_contract] [unit]") {
  const char *args[] = {"display-name", "%s", "literal", NULL};
  char output[32];
  REQUIRE((platform_execute_subprocess("/usr/bin/printf", args, output,
                                       sizeof(output), NULL, NULL)) == (0));
  REQUIRE(std::strcmp((output), ("literal")) == 0);
  const char *exit_args[] = {"sh", "-c", "exit 23", NULL};
  REQUIRE((platform_execute_subprocess("/bin/sh", exit_args, output,
                                       sizeof(output), NULL, NULL)) == (23));
  REQUIRE(std::strcmp((output), ("")) == 0);
  REQUIRE((platform_execute_subprocess("/bin/sh", exit_args, NULL, 0, NULL,
                                       NULL)) == (23));
  const char *missing[] = {"missing", NULL};
  REQUIRE(platform_execute_subprocess("/definitely-missing-ascii-chat-program",
                                      missing, output, sizeof(output), NULL,
                                      NULL) == 127);
  REQUIRE(std::strcmp(output, "") == 0);
}
TEST_CASE("subprocess_contract/"
          "captured_output_has_exact_capacity_and_overflow_is_drained",
          "[subprocess_contract] [unit]") {
  const char *small[] = {"printf", "abcd", NULL};
  struct {
    char output[5];
    char guard;
  } buffer = {.guard = 'G'};
  REQUIRE(platform_execute_subprocess("/usr/bin/printf", small, buffer.output,
                                      5, NULL, NULL) == 0);
  REQUIRE(std::strcmp(buffer.output, "abcd") == 0);
  REQUIRE(buffer.guard == 'G');
  REQUIRE(platform_execute_subprocess("/usr/bin/printf", small, buffer.output,
                                      4, NULL, NULL) == -1);
  REQUIRE(std::strcmp(buffer.output, "abc") == 0);
  REQUIRE(buffer.guard == 'G');
  REQUIRE(platform_execute_subprocess("/usr/bin/printf", small, buffer.output,
                                      1, NULL, NULL) == -1);
  REQUIRE(std::strcmp(buffer.output, "") == 0);
  REQUIRE(buffer.guard == 'G');
  const char *large[] = {"sh", "-c", "head -c 131072 /dev/zero", NULL};
  REQUIRE(platform_execute_subprocess("/bin/sh", large, buffer.output,
                                      sizeof(buffer.output), NULL, NULL) == -1);
  REQUIRE(buffer.output[4] == '\0');
  REQUIRE(buffer.guard == 'G');
}
TEST_CASE("subprocess_contract/"
          "invalid_parameters_and_signal_termination_report_failure",
          "[subprocess_contract] [unit]") {
  const char *args[] = {"sh", "-c", "kill -TERM $$", NULL};
  char output[16];
  REQUIRE(platform_execute_subprocess(NULL, args, output, sizeof(output), NULL,
                                      NULL) == -1);
  REQUIRE(platform_execute_subprocess("/bin/sh", NULL, output, sizeof(output),
                                      NULL, NULL) == -1);
  const char *empty[] = {NULL};
  REQUIRE(platform_execute_subprocess("/bin/sh", empty, output, sizeof(output),
                                      NULL, NULL) == -1);
  REQUIRE(platform_execute_subprocess("/bin/sh", args, output, sizeof(output),
                                      NULL, NULL) == -1);
  REQUIRE(platform_execute_subprocess("/bin/sh", args, NULL, 0, NULL, NULL) ==
          -1);
}
#endif
