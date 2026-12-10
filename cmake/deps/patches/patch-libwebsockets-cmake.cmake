set(_file "${LWS_SOURCE_DIR}/CMakeLists.txt")
file(READ "${_file}" _contents)
set(_original "${_contents}")
# zlib is built later in the same graph. TLS/platform probes only need their own
# libraries.
string(
  REPLACE
  "set(CMAKE_REQUIRED_LIBRARIES \${CMAKE_REQUIRED_LIBRARIES} \${ZLIB_LIBRARIES})"
  "" _contents "${_contents}")
if(NOT _contents STREQUAL _original)
  file(WRITE "${_file}" "${_contents}")
endif()

# OpenSSL 1.1+ makes these key contexts opaque.  The pinned libwebsockets
# compatibility probes can fail during a musl cross-compile, so select the
# modern API paths from the OpenSSL version as well.
foreach(_relative include/libwebsockets/lws-genhash.h
        lib/tls/openssl/lws-genec.c lib/tls/openssl/lws-genrsa.c)
  set(_file "${LWS_SOURCE_DIR}/${_relative}")
  file(READ "${_file}" _contents)
  if(NOT _contents MATCHES "asciichat OpenSSL opaque")
    string(
      REPLACE "#else\n\tconst EVP_MD *evp_type;"
      "#else\n/* asciichat OpenSSL opaque HMAC */\n#if defined(OPENSSL_VERSION_NUMBER) && OPENSSL_VERSION_NUMBER >= 0x10100000L\n#define LWS_HAVE_HMAC_CTX_new 1\n#endif\n\tconst EVP_MD *evp_type;"
      _contents "${_contents}")
    string(
      REGEX REPLACE "(#include \"private-lib-tls-openssl.h\")"
      "\\1\n/* asciichat OpenSSL opaque key */\n#if defined(OPENSSL_VERSION_NUMBER) && OPENSSL_VERSION_NUMBER >= 0x10100000L\n#define LWS_HAVE_ECDSA_SIG_set0 1\n#define LWS_HAVE_RSA_SET0_KEY 1\n#endif"
      _contents "${_contents}")
    file(WRITE "${_file}" "${_contents}")
  endif()
endforeach()
foreach(_relative CMakeLists.txt lib/CMakeLists.txt lib/tls/CMakeLists.txt)
  set(_file "${LWS_SOURCE_DIR}/${_relative}")
  file(READ "${_file}" _contents)
  if(NOT _contents MATCHES "asciichat target probes")
    string(
      REGEX REPLACE "(set\\(CMAKE_REQUIRED_LIBRARIES[^\n]*\\))"
      "\\1\n# asciichat target probes exclude the not-yet-built compression library.\nlist(REMOVE_ITEM CMAKE_REQUIRED_LIBRARIES \${ZLIB_LIBRARIES} asciichat-zlib ZLIB::ZLIB)"
      _contents "${_contents}")
    file(WRITE "${_file}" "${_contents}")
  endif()
endforeach()

# The iOS SDK provides getifaddrs through libSystem, but libwebsockets'
# link-based probe cannot resolve it during cross compilation.  Using its
# bundled fallback alongside the SDK's <ifaddrs.h> causes a duplicate struct
# definition, so tell the dependency to use the platform implementation.
set(_file "${LWS_SOURCE_DIR}/CMakeLists.txt")
file(READ "${_file}" _contents)
if(CMAKE_SYSTEM_NAME MATCHES "iOS"
   AND NOT _contents MATCHES "asciichat iOS getifaddrs")
  string(
    REPLACE "CHECK_FUNCTION_EXISTS(getifaddrs LWS_HAVE_GETIFADDRS)"
    "# asciichat iOS getifaddrs\nif(CMAKE_SYSTEM_NAME MATCHES \"iOS\")\n\tset(LWS_HAVE_GETIFADDRS 1)\nelse()\n\tCHECK_FUNCTION_EXISTS(getifaddrs LWS_HAVE_GETIFADDRS)\nendif()"
    _contents "${_contents}")
  file(WRITE "${_file}" "${_contents}")
endif()

# Wake-on-LAN uses ETHER_ADDR_LEN from desktop networking headers that are not
# available in the iOS SDK.  It is optional and unrelated to websocket or QUIC
# transport, so leave it out of the iOS static library.
if(CMAKE_SYSTEM_NAME MATCHES "iOS"
   AND NOT _contents MATCHES "asciichat iOS WOL")
  string(
    REPLACE "project(libwebsockets C)"
    "project(libwebsockets C)\n# asciichat iOS WOL\nset(LWS_WITH_WOL OFF CACHE BOOL \"Disable Wake-on-LAN on iOS\" FORCE)"
    _contents "${_contents}")
  file(WRITE "${_file}" "${_contents}")
endif()

# The Unix spawn tree implementation uses macOS libproc APIs that are not
# available in the iOS SDK.  Spawn support is not used by ascii-chat, so omit
# the source at its CMake source-list boundary even when a reused dependency
# build directory contains stale LWS_WITH_SPAWN state.
if(CMAKE_SYSTEM_NAME MATCHES "iOS")
  set(_file "${LWS_SOURCE_DIR}/lib/plat/unix/CMakeLists.txt")
  file(READ "${_file}" _contents)
  if(_contents MATCHES "unix-spawn\\.c")
    string(
      REPLACE
      "# asciichat iOS spawn\nif (LWS_WITH_SPAWN)\n\tlist(APPEND SOURCES plat/unix/unix-spawn.c)\nendif()\n"
      "# asciichat iOS spawn\n# Subprocess support is not used by ascii-chat on iOS.\n"
      _contents "${_contents}")
    string(
      REPLACE
      "if (LWS_WITH_SPAWN)\n\tlist(APPEND SOURCES plat/unix/unix-spawn.c)\nendif()\n"
      "# asciichat iOS spawn\n# Subprocess support is not used by ascii-chat on iOS.\n"
      _contents "${_contents}")
    file(WRITE "${_file}" "${_contents}")
  endif()
endif()

# The stub implementation is only useful when libwebsockets can spawn helper
# processes.  On iOS spawn is disabled and the stub otherwise leaves unresolved
# spawn symbols in the static archive.
if(CMAKE_SYSTEM_NAME MATCHES "iOS")
  set(LWS_WITH_STUB OFF CACHE BOOL "Disable libwebsockets spawn stubs on iOS" FORCE)
  set(_file "${LWS_SOURCE_DIR}/lib/core-net/CMakeLists.txt")
  file(READ "${_file}" _contents)
  string(
    REPLACE
    "if (LWS_WITH_STUB AND NOT LWS_WITHOUT_CLIENT)\n\tlist(APPEND SOURCES\n\t\tcore-net/stub.c\n\t)\nendif()\n"
    "# asciichat iOS stub\n# Spawn stubs are not used by ascii-chat on iOS.\n"
    _contents "${_contents}")
  file(WRITE "${_file}" "${_contents}")
endif()

set(_file "${LWS_SOURCE_DIR}/lib/CMakeLists.txt")
file(READ "${_file}" _contents)
set(_original "${_contents}")
# Staged TLS headers belong to the build tree, not an installed package
# interface.
string(REPLACE "\"$<BUILD_INTERFACE:\${inc}>\" \"$<INSTALL_INTERFACE:\${inc}>\""
       "\"$<BUILD_INTERFACE:\${inc}>\"" _contents "${_contents}")
if(NOT _contents STREQUAL _original)
  file(WRITE "${_file}" "${_contents}")
endif()
