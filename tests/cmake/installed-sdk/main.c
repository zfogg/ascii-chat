#include <ascii-chat/log/log.h>
#include <ascii-chat/version.h>
#include <stdio.h>

#if __has_include(<ascii-chat/discovery/database.h>) ||                        \
    __has_include(<ascii-chat/otel.h>)
#error "Implementation headers must stay out of the SDK"
#endif

int main(void) {
  semantic_version_t version = version_parse(ASCII_CHAT_VERSION_STRING);
  if (!version.valid || version.major != ASCII_CHAT_VERSION_MAJOR) {
    return 1;
  }
  puts(ASCII_CHAT_VERSION_STRING);
  return 0;
}
