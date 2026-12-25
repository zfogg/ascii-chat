#include <ascii-chat/audio/captions/rollup.h>

#include <ascii-chat/media/ffmpeg_decoder.h>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/system.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string_view>

using word_file = std::unique_ptr<FILE, decltype(&std::fclose)>;
using decoder_handle =
    std::unique_ptr<ffmpeg_decoder_t, decltype(&ffmpeg_decoder_destroy)>;

template <size_t N>
static word_file timed_words(const caption_rollup_word_t (&words)[N]) {
  word_file file(std::tmpfile(), std::fclose);
  REQUIRE(file);
  REQUIRE(std::fwrite(words, sizeof(*words), N, file.get()) == N);
  std::rewind(file.get());
  return file;
}

static void check_caption_rows(const caption_rollup_t &layout,
                               std::string_view first,
                               std::string_view second) {
  CHECK(std::string_view(layout.rows[0]) == first);
  CHECK(std::string_view(layout.rows[1]) == second);
  CHECK_FALSE(layout.read_failed);
}

TEST_CASE(
    "Timed captions open at the top and scroll one complete row at a time",
    "[captions][unit]") {
  const caption_rollup_word_t words[] = {
      {300, 450, "First"},         {500, 850, " line."},
      {1100, 1310, " Second"},     {1400, 1530, " sentence"},
      {1600, 1850, " continues."}, {2100, 2220, " Third"},
      {2300, 2460, " sentence."},  {2600, 2800, " Fourth"},
      {5400, 5600, "Restart."},
  };
  auto file = timed_words(words);
  caption_rollup_t layout{};
  caption_rollup_init(&layout, file.get(), 22);
  const struct {
    uint64_t ms;
    const char *first, *second;
  } expected[] = {
      {299, "", ""},
      {300, "First", ""},
      {500, "First line.", ""},
      {1099, "First line.", ""},
      {1100, "First line.", "Second"},
      {1400, "First line.", "Second sentence"},
      {1599, "First line.", "Second sentence"},
      {1600, "Second sentence", "continues."},
      {2100, "continues.", "Third"},
      {2300, "continues.", "Third sentence."},
      {2600, "Third sentence.", "Fourth"},
      {4799, "Third sentence.", "Fourth"},
      {4800, "", ""},
      {5400, "Restart.", ""},
  };
  for (const auto &frame : expected) {
    CAPTURE(frame.ms);
    caption_rollup_advance(&layout, frame.ms);
    check_caption_rows(layout, frame.first, frame.second);
  }
}

TEST_CASE("Caption sentence boundaries work with Unicode punctuation",
          "[captions][unit]") {
  const caption_rollup_word_t words[] = {
      {100, 200, "海"},   {210, 240, "上。"}, {250, 300, "船"},
      {310, 400, "来！"}, {430, 460, "家"},
  };
  auto file = timed_words(words);
  caption_rollup_t layout{};
  caption_rollup_init(&layout, file.get(), CAPTION_ROLLUP_COLS);
  caption_rollup_advance(&layout, 249);
  check_caption_rows(layout, "海上。", "");
  caption_rollup_advance(&layout, 310);
  check_caption_rows(layout, "海上。", "船来！");
  caption_rollup_advance(&layout, 430);
  check_caption_rows(layout, "船来！", "家");
}

TEST_CASE("Lighthouse decoded frames reveal each caption word on its "
          "presentation clock",
          "[captions][media][integration]") {
  decoder_handle video(ffmpeg_decoder_create(ASCIICHAT_LIGHTHOUSE_FIXTURE),
                       ffmpeg_decoder_destroy);
  decoder_handle audio(ffmpeg_decoder_create(ASCIICHAT_LIGHTHOUSE_FIXTURE),
                       ffmpeg_decoder_destroy);
  REQUIRE(video);
  REQUIRE(audio);
  REQUIRE(ffmpeg_decoder_has_video(video.get()));
  REQUIRE(ffmpeg_decoder_has_audio(audio.get()));

  // Check that the asset still has leading silence followed by its opening
  // speech.
  std::array<float, 960> samples{};
  size_t voiced_ms = 0;
  for (size_t ms = 0; ms < 800; ms += 10) {
    REQUIRE(ffmpeg_decoder_read_audio_samples(
                audio.get(), samples.data(), samples.size()) == samples.size());
    if (std::any_of(samples.begin(), samples.end(),
                    [](float sample) { return std::abs(sample) > 0.03f; })) {
      voiced_ms = ms;
      break;
    }
  }
  CHECK(voiced_ms >= 350);
  CHECK(voiced_ms <= 550);

  // Fixed word timings for the recorded narration. This keeps row and frame
  // assertions deterministic across Whisper versions and machine speeds.
  const caption_rollup_word_t words[] = {
      {430, 500, "The"},          {520, 675, " little"},
      {700, 1130, " lighthouse"}, {1220, 1490, " guides"},
      {1500, 1600, " the"},       {1700, 1900, " boats"},
      {2150, 2660, " home."},     {3620, 3860, " Each"},
      {3890, 4200, " evening"},   {4300, 4430, " its"},
      {4470, 4680, " beam"},      {4720, 5120, " sweeps"},
      {5180, 5420, " across"},    {5430, 5590, " the"},
      {5720, 6255, " water,"},    {6710, 6880, " and"},
      {6900, 7000, " the"},       {7050, 7380, " harbor"},
      {7460, 7620, " comes"},     {7640, 7750, " to"},
      {7890, 8260, " life."},
  };
  auto file = timed_words(words);
  caption_rollup_t layout{};
  caption_rollup_init(&layout, file.get(), CAPTION_ROLLUP_COLS);
  REQUIRE(ffmpeg_decoder_start_prefetch(video.get()) == ASCIICHAT_OK);
  const struct {
    uint64_t ms;
    const char *first, *second;
  } checkpoints[] = {
      {0, "", ""},
      {300, "", ""},
      {430, "The", ""},
      {700, "The little lighthouse", ""},
      {2150, "The little lighthouse guides the boats home.", ""},
      {3550, "The little lighthouse guides the boats home.", ""},
      {3620, "The little lighthouse guides the boats home.", "Each"},
      {7050, "The little lighthouse guides the boats home.",
       "Each evening its beam sweeps across the water, and the harbor"},
      {7460, "Each evening its beam sweeps across the water, and the harbor",
       "comes"},
      {7890, "Each evening its beam sweeps across the water, and the harbor",
       "comes to life."},
      {10260, "", ""},
  };
  const uint64_t deadline = platform_get_monotonic_time_us() + 15000000;
  size_t next = 0;
  while (next < std::size(checkpoints) &&
         platform_get_monotonic_time_us() < deadline) {
    image_t *frame = nullptr;
    asciichat_error_context_t failure{};
    const auto status =
        ffmpeg_decoder_poll_video(video.get(), &frame, &failure);
    if (status == FFMPEG_FRAME_WAITING) {
      platform_sleep_ms(1);
      continue;
    }
    REQUIRE(status == FFMPEG_FRAME_READY);
    REQUIRE(frame);
    const auto ms = static_cast<uint64_t>(
        std::llround(ffmpeg_decoder_get_video_position(video.get()) * 1000));
    caption_rollup_advance(&layout, ms);
    if (ms >= checkpoints[next].ms) {
      CAPTURE(ms, checkpoints[next].ms);
      CHECK(ms - checkpoints[next].ms <= 42);
      check_caption_rows(layout, checkpoints[next].first,
                         checkpoints[next].second);
      ++next;
    }
  }
  REQUIRE(next == std::size(checkpoints));
}
