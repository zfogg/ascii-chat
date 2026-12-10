#include <catch2/catch_test_macros.hpp>

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
}

namespace {

int probe_media_url(const char *url) {
  AVDictionary *options = nullptr;
  av_dict_set(&options, "http_proxy", "", 0);
  av_dict_set(&options, "rw_timeout", "1000000", 0);

  AVFormatContext *format = nullptr;
  const int result = avformat_open_input(&format, url, nullptr, &options);
  avformat_close_input(&format);
  av_dict_free(&options);
  return result;
}

} // namespace

TEST_CASE("FFmpeg supports direct HTTPS media input",
          "[unit][media][ffmpeg_https]") {
  // Port zero cannot have a listener. Opening this URL exercises protocol
  // selection and connection setup without a network fixture or public host.
  constexpr const char *url = "https://127.0.0.1:0/media.mp4";
  INFO(avformat_configuration());

  REQUIRE(avformat_network_init() == 0);
  const int unknown_protocol =
      probe_media_url("ascii-chat-unsupported://127.0.0.1:0/media.mp4");
  const int https = probe_media_url(url);
  avformat_network_deinit();

  REQUIRE(unknown_protocol == AVERROR_PROTOCOL_NOT_FOUND);
  CHECK(https != AVERROR_PROTOCOL_NOT_FOUND);
  CHECK(https < 0);
  CHECK(avio_find_protocol_name(url) != nullptr);
  CHECK(avio_find_protocol_name("tls://127.0.0.1:0") != nullptr);
}
