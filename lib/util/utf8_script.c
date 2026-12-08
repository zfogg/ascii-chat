/** @file @ingroup util */
#include <ascii-chat/util/utf8.h>

static const struct {
  uint32_t first;
  uint32_t last;
  const char *script;
} utf8_script_ranges[] = {
#include "unicode_script_data.inc"
};

const char *utf8_script(uint32_t codepoint) {
  size_t first = 0;
  size_t last = sizeof(utf8_script_ranges) / sizeof(utf8_script_ranges[0]);

  while (first < last) {
    const size_t middle = first + (last - first) / 2;
    if (codepoint < utf8_script_ranges[middle].first)
      last = middle;
    else if (codepoint > utf8_script_ranges[middle].last)
      first = middle + 1;
    else
      return utf8_script_ranges[middle].script;
  }

  return "Unknown";
}
