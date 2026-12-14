cmake_minimum_required(VERSION 3.30)
project(cached_libdatachannel LANGUAGES C CXX)
if(LIBDATACHANNEL_CACHE_MUSL)
  # The host's pkg-config metadata describes glibc libraries, not the
  # explicitly supplied musl OpenSSL installation.
  set(CMAKE_DISABLE_FIND_PACKAGE_PkgConfig TRUE)
endif()
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_SHARED_DEPS_LIBS OFF)
set(NO_TESTS ON)
set(NO_EXAMPLES ON)
set(NO_MEDIA ON)
set(NO_WEBSOCKET ON)
set(USE_GNUTLS OFF)
set(USE_MBEDTLS OFF)
set(PREFER_SYSTEM_LIB OFF)
set(WARNINGS_AS_ERRORS OFF)
set(sctp_werror OFF)
add_subdirectory("${LIBDATACHANNEL_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
foreach(_target IN ITEMS datachannel juice usrsctp)
  set_target_properties(
    ${_target}
    PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
  foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties(
      ${_target}
      PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
    )
  endforeach()
endforeach()
