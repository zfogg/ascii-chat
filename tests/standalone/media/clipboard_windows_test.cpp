#include "clipboard_windows_fixture.h"
#include <ascii-chat/media/playlist.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <string_view>

extern "C" {
#include <libplatform/clipboard.h>
}

static int format_paths(const char *const *paths, size_t count, char *output,
                        size_t capacity) {
  media_playlist_t playlist{};
  asciichat_error_t result = ASCIICHAT_OK;
  for (size_t i = 0; i < count && result == ASCIICHAT_OK; ++i)
    result = media_playlist_append(&playlist, paths[i], false);
  if (result == ASCIICHAT_OK)
    result = media_playlist_format(&playlist, output, capacity);
  media_playlist_destroy(&playlist);
  return result == ASCIICHAT_OK ? 0 : -1;
}

struct ClipboardFormatter {
  ClipboardFormatter() { platform_clipboard_set_path_formatter(format_paths); }
  ~ClipboardFormatter() { platform_clipboard_set_path_formatter(nullptr); }
};

TEST_CASE("Windows clipboard reads text and file drops",
          "[unit][standalone][media][platform]") {
  char output[1024];
  SECTION("Unicode text") {
    clipboard_fixture_set(L"https://example.com/video.mp4", 0);
    REQUIRE(platform_clipboard_read(output, sizeof(output)) == 0);
    CHECK(std::string_view(output) == "https://example.com/video.mp4");
  }
  SECTION("File drops delegate UTF-8 path formatting") {
    const ClipboardFormatter formatter;
    const unsigned int count = GENERATE(1U, 2U);
    clipboard_fixture_set(L"C:\\Videos\\caf\u00e9 movie.mp4", count);
    REQUIRE(platform_clipboard_read(output, sizeof(output)) == 0);
    const std::string_view result(output);
    CHECK(result.substr(0, result.find('\n')) ==
          "\"C:\\Videos\\caf\xc3\xa9 movie.mp4\"");
    CHECK((result.find('\n') != std::string_view::npos) == (count == 2));
  }
  SECTION("Insufficient output capacity") {
    clipboard_fixture_set(L"C:\\Videos\\caf\u00e9 movie.mp4", 0);
    CHECK(platform_clipboard_read(output, 4) != 0);
  }
  SECTION("Empty clipboard") {
    clipboard_fixture_set(nullptr, 0);
    CHECK(platform_clipboard_read(output, sizeof(output)) != 0);
  }
  CHECK(clipboard_fixture_closed());
}
