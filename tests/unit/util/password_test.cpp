#include <ascii-chat/util/password.h>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>

static password_policy_result_t validate(std::string_view value) {
  return password_validate(value.data(), value.size());
}

TEST_CASE("Password composition accepts the specified class combinations",
          "[unit][password]") {
  const char *classes[] = {"ABCD", "abcd", "1234", "!@#$"};
  const unsigned accepted = (1u << 7) | (1u << 11) | (1u << 12) | (1u << 13) |
                            (1u << 14) | (1u << 15);
  for (unsigned mask = 0; mask < 16; ++mask) {
    CAPTURE(mask);
    const bool expected = (accepted & (1u << mask)) != 0;
    CHECK(password_has_valid_composition(mask & 1, mask & 2, mask & 4, mask & 8,
                                         mask == 12, 4, 4) == expected);
    std::string value;
    for (unsigned i = 0; i < 4; ++i)
      if (mask & (1u << i))
        value += classes[i];
    const std::string repeat = value;
    while (!repeat.empty() && value.size() < 12)
      value += repeat;
    CHECK((validate(value) == PASSWORD_POLICY_OK) == expected);
  }
  CHECK_FALSE(
      password_has_valid_composition(false, false, true, true, true, 3, 4));
  CHECK_FALSE(
      password_has_valid_composition(false, false, true, true, true, 4, 3));
  CHECK_FALSE(
      password_has_valid_composition(false, false, true, true, false, 4, 4));
  CHECK(validate("1234!!!!1234") == PASSWORD_POLICY_COMPOSITION);
  CHECK(validate("1111!@#$1111") == PASSWORD_POLICY_COMPOSITION);
}

TEST_CASE("Password validation counts Unicode code points",
          "[unit][password]") {
  for (const auto length : {11u, 12u, 256u, 257u}) {
    const auto result = length == 12 || length == 256 ? PASSWORD_POLICY_OK
                                                      : PASSWORD_POLICY_LENGTH;
    CHECK(validate("Aa1" + std::string(length - 3, 'a')) == result);
    std::string multibyte = "Aa1";
    for (unsigned i = 3; i < length; ++i)
      multibyte += "\xf0\x9f\x94\x91";
    CHECK(validate(multibyte) == result);
  }
  std::string maximum_bytes = "𐐀𐐨𝟎";
  for (size_t i = 3; i < 256; ++i)
    maximum_bytes += "🔑";
  REQUIRE(maximum_bytes.size() == PASSWORD_POLICY_MAX_BYTES);
  CHECK(validate(maximum_bytes) == PASSWORD_POLICY_OK);
  CHECK(validate(maximum_bytes + "A") == PASSWORD_POLICY_LENGTH);
  CHECK(validate("ÉéÈè١٢٣٤€£¥¢") == PASSWORD_POLICY_OK);
  CHECK(validate("١٢٣٤€£¥¢١٢٣٤") == PASSWORD_POLICY_OK);
  CHECK(validate("١٢٣٤€£¥¢漢字١٢") == PASSWORD_POLICY_COMPOSITION);
  CHECK(validate("١٢٣٤€£¥¢\xcc\x81"
                 "١٢٣") == PASSWORD_POLICY_COMPOSITION);
  CHECK(validate("Éxy123!abcde") == PASSWORD_POLICY_OK);
  CHECK(validate("E\xcc\x81xy123!abcde") == PASSWORD_POLICY_OK);
}

TEST_CASE("Password policy rejects malformed and forbidden input",
          "[unit][password]") {
  for (std::string_view suffix :
       {"\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe2\x82", "\x80",
        "\xf0\x80\x80\x80"}) {
    CHECK(validate("Abcdefgh123!" + std::string(suffix)) ==
          PASSWORD_POLICY_UTF8);
  }
  for (std::string_view suffix : {" ", "\t", "\x7f", "\xc2\x85", "\xc2\xa0",
                                  "\xe2\x80\x8b", "\xe2\x80\xa8"}) {
    CHECK(validate("Abcdefgh123!" + std::string(suffix)) ==
          PASSWORD_POLICY_FORBIDDEN);
  }
  CHECK(validate(std::string_view{"Abcdefgh\0"
                                  "123!",
                                  13}) == PASSWORD_POLICY_FORBIDDEN);
}
