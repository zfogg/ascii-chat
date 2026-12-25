#include <ascii-chat/audio/captions/stream.h>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace {
struct capture {
  std::vector<size_t> decoded_lengths;
  std::vector<uint64_t> decoded_starts;
  std::vector<bool> first_passes;
  std::string published;
};

int decode(void *context, const float *samples, size_t count, uint64_t start_ms,
           bool first_pass, caption_unit_t units[CAPTION_MAX_UNITS]) {
  auto &output = *static_cast<capture *>(context);
  REQUIRE(count <= CAPTION_WINDOW_SAMPLES);
  INFO("recognition window beginning at " << start_ms);
  CHECK(samples[0] >= 0.0f);
  output.decoded_lengths.push_back(count);
  output.decoded_starts.push_back(start_ms);
  output.first_passes.push_back(first_pass);
  if (!output.published.empty())
    return 0;
  units[0] = {start_ms + 100, start_ms + 300, "hello", "hello"};
  return 1;
}

void publish(void *context, const caption_unit_t *units, size_t count) {
  auto &output = *static_cast<capture *>(context);
  for (size_t i = 0; i < count; ++i)
    output.published += units[i].text;
}
} // namespace

TEST_CASE("Caption stream gates silence and confirms while speech continues",
          "[audio][captions]") {
  auto stream = std::make_unique<caption_stream_t>();
  caption_stream_reset(stream.get(), 1000);
  capture output;
  const std::array<float, CAPTION_FRAME_SAMPLES> silence{};
  std::array<float, CAPTION_FRAME_SAMPLES> speech;
  speech.fill(0.1f);
  for (int i = 0; i < 20; ++i)
    caption_stream_feed(stream.get(), silence.data(), false, decode, publish,
                        &output);
  REQUIRE(output.decoded_lengths.empty());

  for (int i = 0; i < 40; ++i)
    caption_stream_feed(stream.get(), speech.data(), false, decode, publish,
                        &output);
  REQUIRE(output.decoded_lengths.size() == 1);
  CHECK(output.decoded_starts[0] == 1240);
  CHECK(output.decoded_lengths[0] == 960 * CAPTION_SAMPLE_RATE / 1000);
  CHECK(output.published.empty());

  for (int i = 0; i < 23; ++i)
    caption_stream_feed(stream.get(), speech.data(), false, decode, publish,
                        &output);
  REQUIRE(output.decoded_lengths.size() == 2);
  CHECK(output.published == "hello");

  for (int i = 0; i < 20; ++i)
    caption_stream_feed(stream.get(), silence.data(), false, decode, publish,
                        &output);
  REQUIRE(output.decoded_lengths.size() == 3);
  caption_stream_finish(stream.get(), decode, publish, &output);
  CHECK(output.decoded_lengths.size() == 3);
  CHECK(output.published == "hello");
  CHECK(output.first_passes == std::vector<bool>{true, false, false});

  for (int i = 0; i < 40; ++i)
    caption_stream_feed(stream.get(), speech.data(), false, decode, publish,
                        &output);
  REQUIRE(output.first_passes.size() == 4);
  CHECK(output.first_passes.back());
}

TEST_CASE("Caption stream keeps a bounded window and can finalize short input",
          "[audio][captions]") {
  auto stream = std::make_unique<caption_stream_t>();
  std::array<float, CAPTION_FRAME_SAMPLES> speech;
  speech.fill(0.1f);
  caption_stream_reset(stream.get(), 0);
  capture output;
  for (int i = 0; i < 400; ++i)
    caption_stream_feed(stream.get(), speech.data(), false, decode, publish,
                        &output);
  REQUIRE(output.decoded_lengths.back() == CAPTION_WINDOW_SAMPLES);
  CHECK(output.decoded_starts.back() > 0);
  CHECK_FALSE(output.first_passes.back());

  caption_stream_reset(stream.get(), 5000);
  output = {};
  for (int i = 0; i < 19; ++i)
    caption_stream_feed(stream.get(), speech.data(), false, decode, publish,
                        &output);
  CHECK(output.decoded_lengths.empty());
  caption_stream_finish(stream.get(), decode, publish, &output);
  REQUIRE(output.decoded_lengths.size() == 1);
  CHECK(output.decoded_starts.front() == 5000);
  CHECK(output.published == "hello");
}

TEST_CASE("A caption worker can drain queued audio before re-decoding",
          "[audio][captions]") {
  auto stream = std::make_unique<caption_stream_t>();
  caption_stream_reset(stream.get(), 0);
  capture output;
  std::array<float, CAPTION_FRAME_SAMPLES> speech;
  speech.fill(0.1f);
  for (int i = 0; i < 50; ++i)
    caption_stream_feed(stream.get(), speech.data(), true, decode, publish,
                        &output);
  REQUIRE(output.decoded_lengths.empty());
  caption_stream_feed(stream.get(), speech.data(), false, decode, publish,
                      &output);
  REQUIRE(output.decoded_lengths.size() == 1);
  CHECK(output.decoded_lengths.front() == 51 * CAPTION_FRAME_SAMPLES);
}
