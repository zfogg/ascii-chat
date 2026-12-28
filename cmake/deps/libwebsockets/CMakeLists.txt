cmake_minimum_required(VERSION 3.30)
# Parent builds may pass strict ISO C flags such as -std=c2x via CMAKE_C_FLAGS,
# which makes CMake infer CMAKE_C_EXTENSIONS_DEFAULT=OFF and hides POSIX/BSD
# declarations (siginfo_t, gethostname, IFF_*) required by libwebsockets.
# Strip strict ISO -std= tokens before project() so this third-party child
# compiles with GNU/POSIX extensions without changing the parent's C23 policy.
if(DEFINED CMAKE_C_FLAGS AND NOT CMAKE_C_FLAGS STREQUAL "")
  set(_lws_c_flags "${CMAKE_C_FLAGS}")
  while(_lws_c_flags MATCHES "(^|[ \t])-std=(c[0-9]+|c2x|iso[0-9:]+)([ \t]|$)")
    string(REGEX REPLACE "(^|[ \t])-std=(c[0-9]+|c2x|iso[0-9:]+)([ \t]|$)" "\\1\\3" _lws_c_flags "${_lws_c_flags}")
  endwhile()
  string(STRIP "${_lws_c_flags}" _lws_c_flags)
  set(CMAKE_C_FLAGS "${_lws_c_flags}" CACHE STRING "" FORCE)
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
project(cached_libwebsockets LANGUAGES C)
if(UNIX AND NOT APPLE)
  add_compile_definitions(_DEFAULT_SOURCE _POSIX_C_SOURCE=200809L)
endif()
if(LWS_CACHE_CROSS)
  # Host pkg-config may append libraries for a different OpenSSL ABI.
  set(CMAKE_DISABLE_FIND_PACKAGE_PkgConfig TRUE)
endif()
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
set(LWS_WITH_SHARED "${LWS_CACHE_SHARED}")
if(LWS_CACHE_SHARED)
  set(LWS_WITH_STATIC OFF)
  set(_lws_target websockets_shared)
else()
  set(LWS_WITH_STATIC ON)
  set(_lws_target websockets)
endif()
set(LWS_WITHOUT_TESTAPPS ON)
set(DISABLE_WERROR ON)
set(LWS_WITH_SSL ON)
set(LWS_WITH_SCHANNEL OFF)
set(LWS_WITH_MBEDTLS OFF)
set(LWS_WITH_GNUTLS OFF)
set(LWS_WITH_LIBEV OFF)
set(LWS_WITH_LIBUV OFF)
set(LWS_WITH_LIBEVENT OFF)
set(LWS_WITH_GLIB OFF)
set(LWS_WITH_SYSTEMD OFF)
set(LWS_WITH_LIBCAP OFF)
set(LWS_WITH_JOSE OFF)
set(LWS_WITH_GENCRYPTO OFF)
set(LWS_WITH_HTTP3 OFF)
set(LWS_ROLE_QUIC OFF)
set(LWS_WITHOUT_EXTENSIONS OFF)
set(LWS_WITH_ZLIB ON)
set(LWS_WITH_BUNDLED_ZLIB OFF)
set(LWS_WITH_SOCKS5 OFF)
set(LWS_WITHOUT_DAEMONIZE ON)
set(LWS_WITH_SPAWN OFF)
set(LWS_IPV6 ON)
if(LWS_CACHE_ZLIB_LIBRARY)
  set(ZLIB_LIBRARY "${LWS_CACHE_ZLIB_LIBRARY}" CACHE FILEPATH "" FORCE)
  set(ZLIB_INCLUDE_DIR "${LWS_CACHE_ZLIB_INCLUDE}" CACHE PATH "" FORCE)
endif()
if(LWS_CACHE_CROSS)
  # Resolve the explicitly supplied target libraries before upstream checks
  # OpenSSL, so it does not invoke host pkg-config unconditionally.
  find_package(OpenSSL REQUIRED)
endif()
add_subdirectory("${LIBWEBSOCKETS_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
target_compile_definitions(
  ${_lws_target} PRIVATE LWS_HAVE_HMAC_CTX_new=1 LWS_HAVE_EVP_MD_CTX_free=1 LWS_HAVE_ECDSA_SIG_set0=1
                         LWS_HAVE_BN_bn2binpad=1 LWS_HAVE_RSA_SET0_KEY=1 LWS_HAVE_EVP_PKEY_GET_BN_PARAM=1)
set_target_properties(
  ${_lws_target} PROPERTIES C_EXTENSIONS ON OUTPUT_NAME websockets DEBUG_POSTFIX "" ARCHIVE_OUTPUT_DIRECTORY
                            "${CMAKE_BINARY_DIR}/lib" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
                            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    ${_lws_target} PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                              "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                              "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
