#include <catch2/catch_test_macros.hpp>
#include <libplatform/size.h>
#include <string>

extern "C" {
#include <libflags/values.h>
}
TEST_CASE("data_size/size_values_accept_si_iec_bits_and_decimals",
          "[unit][size]") {
  struct size_case {
    const char *text;
    uint64_t bytes;
  };
  const size_case cases[] = {{"0.5mb", 500000},
                             {"0.5Mb", 500000},
                             {"0.5MB", 500000},
                             {"0.5 mb", 500000},
                             {" 1.2 GiB ", 1288490188},
                             {"1024", 1024},
                             {"1024 bytes", 1024},
                             {"1024 bits", 128},
                             {"1024 Bits", 128},
                             {"9 bits", 1},
                             {"0.9 Bytes", 0},
                             {"8 Kilobits", 1000},
                             {"9 Kibibits", 1152},
                             {"1 GB", 1000000000},
                             {"1 Gb", 1000000000},
                             {"1 terabyte", 1000000000000},
                             {"1 Petabytes", 1000000000000000},
                             {"1 EB", 1000000000000000000},
                             {"1 PiB", 1125899906842624},
                             {"18446744073709551615", UINT64_MAX},
                             {"18446744073709551615.999", UINT64_MAX}};
  for (const auto &[text, expected] : cases) {
    CAPTURE(text);
    uint64_t result = 0;
    REQUIRE(flags_parse_size(text, &result));
    CHECK(result == expected);
  }
}

TEST_CASE("data_size/size_values_reject_invalid_units_and_overflow",
          "[unit][size]") {
  const char *cases[] = {"",
                         " ",
                         "-1",
                         "1e2",
                         "1.",
                         "nan",
                         "1 mB",
                         "1 gB",
                         "1 YOTTABYTES",
                         "1 yottaBytes",
                         "1 gigabyte junk",
                         "1 XB",
                         "1 GB/s",
                         "18446744073709551616",
                         "1 YB"};
  for (const char *text : cases) {
    CAPTURE(text);
    uint64_t result = 17;
    CHECK_FALSE(flags_parse_size(text, &result));
    CHECK(result == 17);
  }
}

TEST_CASE("data_size/wide_sizes_keep_yottabytes_exact", "[unit][size]") {
  platform_data_size_t wide = {};
  REQUIRE(flags_parse_size_wide("999999 Yottabytes", &wide));
  CHECK(std::string(wide.bytes) == "999999000000000000000000000000");
  char pretty[48];
  platform_format_data_size(&wide, false, pretty, sizeof(pretty));
  CHECK(std::string(pretty) == "999999.00 YB");
  REQUIRE(platform_parse_data_size("1 YiB", &wide));
  CHECK(std::string(wide.bytes) == "1208925819614629174706176");
  platform_format_data_size(&wide, true, pretty, sizeof(pretty));
  CHECK(std::string(pretty) == "1.00 YiB");
}
