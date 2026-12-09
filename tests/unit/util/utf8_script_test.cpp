#include <ascii-chat/util/utf8.h>
#include <catch2/catch_test_macros.hpp>
#include <string_view>

TEST_CASE("utf8/looks up the Unicode Script property", "[utf8][unit]") {
  CHECK(std::string_view(utf8_script('A')) == "Latin");
  CHECK(std::string_view(utf8_script(0x03a9)) == "Greek");
  CHECK(std::string_view(utf8_script(0x0e01)) == "Thai");
  CHECK(std::string_view(utf8_script(0x3042)) == "Hiragana");
  CHECK(std::string_view(utf8_script(0xf900)) == "Han");
  CHECK(std::string_view(utf8_script(0x20000)) == "Han");
  CHECK(std::string_view(utf8_script(0x323b0)) == "Han");
  CHECK(std::string_view(utf8_script(0x1f600)) == "Common");
  CHECK(std::string_view(utf8_script(0x0301)) == "Inherited");
}

TEST_CASE("utf8/reports unknown scripts for gaps and invalid code points",
          "[utf8][unit]") {
  CHECK(std::string_view(utf8_script(0x0377)) == "Greek");
  CHECK(std::string_view(utf8_script(0x0378)) == "Unknown");
  CHECK(std::string_view(utf8_script(0x037a)) == "Greek");
  CHECK(std::string_view(utf8_script(0xd800)) == "Unknown");
  CHECK(std::string_view(utf8_script(0x110000)) == "Unknown");
}
