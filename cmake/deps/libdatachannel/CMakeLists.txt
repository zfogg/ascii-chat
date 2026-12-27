cmake_minimum_required(VERSION 3.30)
project(cached_libdatachannel LANGUAGES C CXX)
if(LIBDATACHANNEL_CACHE_CROSS)
  # Host pkg-config metadata does not describe the target's OpenSSL or zlib.
  set(CMAKE_DISABLE_FIND_PACKAGE_PkgConfig TRUE)
endif()
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS "${LIBDATACHANNEL_CACHE_SHARED}")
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
if(LIBDATACHANNEL_CACHE_ZLIB_LIBRARY)
  set(ZLIB_LIBRARY "${LIBDATACHANNEL_CACHE_ZLIB_LIBRARY}"
      CACHE FILEPATH "" FORCE)
  if(LIBDATACHANNEL_CACHE_ZLIB_INCLUDE)
    set(ZLIB_INCLUDE_DIR "${LIBDATACHANNEL_CACHE_ZLIB_INCLUDE}"
        CACHE PATH "" FORCE)
  endif()
  find_package(ZLIB REQUIRED)
elseif(NOT LIBDATACHANNEL_CACHE_CROSS)
  find_package(ZLIB QUIET)
endif()
add_subdirectory("${LIBDATACHANNEL_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
if(WIN32)
  target_compile_definitions(datachannel PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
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
set_target_properties(
  datachannel
  PROPERTIES
    OUTPUT_NAME
    datachannel
    DEBUG_POSTFIX
    ""
    LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib"
    RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/bin")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    datachannel
    PROPERTIES
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
