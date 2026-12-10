cmake_minimum_required(VERSION 3.30)
project(cached_libflags LANGUAGES C)
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
add_library(libplatform INTERFACE)
add_library(libplatform::libplatform ALIAS libplatform)
add_library(libflags-tomlc17 INTERFACE)
add_library(cyaml_static INTERFACE)
target_include_directories(
  cyaml_static
  INTERFACE "${LIBFLAGS_CYAML_SOURCE_DIR}/src")
add_library(asciichat-utf8proc INTERFACE)
target_include_directories(
  asciichat-utf8proc
  INTERFACE "${LIBPLATFORM_UTF8PROC_SOURCE_DIR}")
add_library(asciichat-pcre2 INTERFACE)
add_library(asciichat-yyjson INTERFACE)
set(LIBFLAGS_UTF8PROC_TARGET asciichat-utf8proc)
set(LIBFLAGS_PCRE2_TARGET asciichat-pcre2)
set(LIBFLAGS_YYJSON_TARGET asciichat-yyjson)
include("${LIBFLAGS_SOURCE_DIR}/deps/cmake-utils/CxxApi.cmake")
include("${LIBFLAGS_SOURCE_DIR}/cmake/LibflagsTarget.cmake")
add_subdirectory("${LIBFLAGS_SOURCE_DIR}/lib" upstream EXCLUDE_FROM_ALL)
target_compile_definitions(libflags PRIVATE UTF8PROC_STATIC=1)
if(EMSCRIPTEN)
  target_compile_options(libflags PRIVATE -pthread)
endif()
set_target_properties(
  libflags
  PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    libflags
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
