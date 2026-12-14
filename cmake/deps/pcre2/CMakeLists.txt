cmake_minimum_required(VERSION 3.30)
project(cached_pcre2 LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_STATIC_LIBS ON)
set(PCRE2_BUILD_PCRE2_8 ON)
set(PCRE2_BUILD_PCRE2_16 OFF)
set(PCRE2_BUILD_PCRE2_32 OFF)
set(PCRE2_BUILD_PCRE2GREP OFF)
set(PCRE2_BUILD_TESTS OFF)
# These libraries are only used by the disabled command-line tools.  In a
# cross build, discovering them on the host also leaks host include paths into
# the PCRE2 library compilation.
set(PCRE2_SUPPORT_LIBBZ2 OFF)
set(PCRE2_SUPPORT_LIBZ OFF)
set(PCRE2_SUPPORT_LIBEDIT OFF)
set(PCRE2_SUPPORT_LIBREADLINE OFF)
set(PCRE2_STATIC_PIC ON)
if(EMSCRIPTEN)
  set(PCRE2_SUPPORT_JIT OFF)
endif()
add_subdirectory("${PCRE2_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
set_target_properties(
  pcre2-8-static
  PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    pcre2-8-static
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
