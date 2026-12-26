#include <ascii-chat/audio/captions/agreement.h>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("Live captions commit only an agreed prefix", "[audio][captions]") {
  caption_agreement_t state{};
  const caption_unit_t first[] = {
      {100, 400, "We", "we"},
      {420, 630, " need"},
      {640, 900, " tea"},
  };
  const caption_unit_t second[] = {
      {110, 410, "we", "we"},
      {450, 650, " need"},
      {660, 900, " three"},
      {910, 1130, " tickets"},
  };
  const caption_unit_t third[] = {
      {115, 415, "We", "we"},  {430, 640, " need"},    {670, 870, " three"},
      {900, 1160, " tickets"}, {1170, 1450, " today"},
  };

  CHECK(caption_agreement_update(&state, first, 3, 1000, false).count == 0);
  CHECK(caption_agreement_update(&state, first, 3, 1000, false).count == 0);

  auto commit = caption_agreement_update(&state, second, 4, 1250, false);
  REQUIRE(commit.first == 0);
  REQUIRE(commit.count == 2);

  commit = caption_agreement_update(&state, third, 5, 1500, false);
  REQUIRE(commit.first == 2);
  REQUIRE(commit.count == 2);

  commit = caption_agreement_update(&state, third, 5, 1500, true);
  REQUIRE(commit.first == 4);
  REQUIRE(commit.count == 1);
  CHECK(caption_agreement_update(&state, third, 5, 1500, true).count == 0);
}

TEST_CASE("Caption agreement uses audio position and rejects stale windows",
          "[audio][captions]") {
  caption_agreement_t state{};
  const caption_unit_t early[] = {{100, 300, " yes"}};
  const caption_unit_t late[] = {{600, 800, " yes"}};

  CHECK(caption_agreement_update(&state, early, 1, 450, false).count == 0);
  CHECK(caption_agreement_update(&state, late, 1, 900, false).count == 0);
  CHECK(caption_agreement_update(&state, early, 1, 500, true).count == 0);
  CHECK(caption_agreement_update(&state, late, 1, 1000, false).count == 1);
}

TEST_CASE(
    "Caption agreement skips a published yes that shifts before pending today",
    "[audio][captions]") {
  caption_agreement_t state{};
  const caption_unit_t first[] = {{100, 200, "Yes", "yes"}};
  const caption_unit_t second[] = {{110, 215, "Yes", "yes"},
                                   {510, 680, " today", "today"}};
  const caption_unit_t shifted[] = {{390, 485, " yes", "yes"},
                                    {530, 685, " today", "today"}};

  CHECK(caption_agreement_update(&state, first, 1, 560, false).count == 0);
  REQUIRE(caption_agreement_update(&state, second, 2, 880, false).count == 1);
  const auto result = caption_agreement_update(&state, shifted, 2, 1100, false);
  CHECK(result.first == 1);
  CHECK(result.count == 1);
  CHECK(caption_agreement_update(&state, shifted, 2, 1300, false).count == 0);
}

TEST_CASE("Caption agreement preserves a pending yes when the earlier yes "
          "leaves the window",
          "[audio][captions]") {
  caption_agreement_t state{};
  const caption_unit_t first[] = {{100, 200, "Yes,", "yes"}};
  const caption_unit_t second[] = {{105, 205, "Yes,", "yes"},
                                   {310, 415, " yes", "yes"}};
  const caption_unit_t clipped[] = {{320, 430, " yes", "yes"},
                                    {510, 685, " today", "today"}};

  CHECK(caption_agreement_update(&state, first, 1, 360, false).count == 0);
  REQUIRE(caption_agreement_update(&state, second, 2, 680, false).count == 1);
  const auto result = caption_agreement_update(&state, clipped, 2, 950, false);
  CHECK(result.first == 0);
  CHECK(result.count == 1);
}

TEST_CASE("Caption agreement supports units without word spaces",
          "[audio][captions]") {
  caption_agreement_t state{};
  const caption_unit_t first[] = {{100, 250, "你好"}};
  const caption_unit_t second[] = {{115, 260, "你好"}, {270, 430, "世界"}};

  CHECK(caption_agreement_update(&state, first, 1, 400, false).count == 0);
  CHECK(caption_agreement_update(&state, second, 2, 550, false).count == 1);
  CHECK(caption_agreement_update(&state, second, 2, 550, true).count == 1);
}

TEST_CASE("A retimed caption word does not reappear after commit",
          "[audio][captions]") {
  caption_agreement_t state{};
  const caption_unit_t first[] = {{1170, 2000, " Americans!", "americans"}};
  const caption_unit_t later[] = {{1510, 3000, " Americans...", "americans"},
                                  {3290, 3650, " ask"}};

  REQUIRE(caption_agreement_update(&state, first, 1, 2700, true).count == 1);
  const auto result = caption_agreement_update(&state, later, 2, 3700, true);
  REQUIRE(result.first == 1);
  REQUIRE(result.count == 1);
}

TEST_CASE("Caption agreement preserves definite word repeats across a retimed "
          "boundary",
          "[audio][captions]") {
  const caption_unit_t first[] = {{620, 740, " fox"}};
  const caption_unit_t retimed[] = {{755, 850, " fox"}, {860, 990, " jumps"}};
  const caption_unit_t repeated[] = {{755, 850, " fox"}, {1020, 1160, " fox"}};

  caption_agreement_t state{};
  REQUIRE(caption_agreement_update(&state, first, 1, 1000, true).count == 1);
  auto result = caption_agreement_update(&state, retimed, 2, 1300, true);
  CHECK(result.first == 1);
  CHECK(result.count == 1);

  state = {};
  REQUIRE(caption_agreement_update(&state, first, 1, 1000, true).count == 1);
  result = caption_agreement_update(&state, repeated, 2, 1300, true);
  CHECK(result.first == 1);
  CHECK(result.count == 1);
}

TEST_CASE("Caption agreement aligns two committed words when their timings "
          "move together",
          "[audio][captions]") {
  const caption_unit_t committed[] = {{1190, 1420, " over"},
                                      {1420, 1590, " the"}};
  const caption_unit_t shifted[] = {
      {1440, 1740, " over"},
      {1750, 1980, " the"},
      {1980, 2290, " lazy"},
      {2290, 2570, " dog."},
  };
  caption_agreement_t state{};
  REQUIRE(caption_agreement_update(&state, committed, 2, 2280, true).count ==
          2);
  auto result = caption_agreement_update(&state, shifted, 4, 2920, true);
  CHECK(result.first == 2);
  CHECK(result.count == 2);

  const caption_unit_t repeated[] = {
      {1190, 1420, " over"},
      {1420, 1590, " the"},
      {1700, 1850, " over"},
      {1850, 1960, " the"},
  };
  state = {};
  REQUIRE(caption_agreement_update(&state, committed, 2, 1700, true).count ==
          2);
  result = caption_agreement_update(&state, repeated, 4, 2100, true);
  CHECK(result.first == 2);
  CHECK(result.count == 2);
}

TEST_CASE("Three committed words anchor a longer timestamp shift",
          "[audio][captions]") {
  const caption_unit_t committed[] = {
      {11610, 11820, " jumps"},
      {11880, 12040, " over"},
      {12040, 12140, " the"},
  };
  const caption_unit_t shifted[] = {
      {12040, 12430, " jumps"}, {12430, 12730, " over"}, {12740, 12980, " the"},
      {12980, 13290, " lazy"},  {13290, 13580, " dog."},
  };
  caption_agreement_t state{};
  REQUIRE(caption_agreement_update(&state, committed, 3, 13280, false).count ==
          0);
  REQUIRE(caption_agreement_update(&state, committed, 3, 13500, false).count ==
          3);
  auto result = caption_agreement_update(&state, shifted, 5, 13740, false);
  CHECK(result.first == 3);
  CHECK(result.count == 0);
  result = caption_agreement_update(&state, shifted, 5, 13940, true);
  CHECK(result.first == 3);
  CHECK(result.count == 2);
}

TEST_CASE("A repeated phrase after the committed boundary stays visible",
          "[audio][captions]") {
  const caption_unit_t first[] = {
      {1000, 1180, " tell"},
      {1190, 1370, " me"},
      {1380, 1490, " why"},
  };
  const caption_unit_t second[] = {
      {1510, 1630, " tell"},
      {1640, 1820, " me"},
      {1830, 2080, " why"},
  };
  caption_agreement_t state{};
  REQUIRE(caption_agreement_update(&state, first, 3, 1600, false).count == 0);
  REQUIRE(caption_agreement_update(&state, first, 3, 2050, false).count == 3);
  const auto result = caption_agreement_update(&state, second, 3, 2250, true);
  CHECK(result.first == 0);
  CHECK(result.count == 3);
}
