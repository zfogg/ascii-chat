cmake_minimum_required(VERSION 3.30)
project(cached_ctoon LANGUAGES C CXX)

if(ASCIICHAT_CACHED_LIBRARY_SHARED)
  add_library(ctoon SHARED "${CTOON_SOURCE_DIR}/src/ctoon.c")
else()
  add_library(ctoon STATIC "${CTOON_SOURCE_DIR}/src/ctoon.c")
endif()
target_include_directories(
  ctoon
  PRIVATE "${CTOON_SOURCE_DIR}/include" "${CTOON_SOURCE_DIR}/src/sources")
target_compile_options(
  ctoon
  PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4;/EHsc>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall;-Wextra;-Wpedantic>)
include("${CTOON_SOURCE_DIR}/cmake/Optimize.cmake")
apply_optimization_flags(ctoon)
if(USE_MUSL OR CMAKE_LINKER_TYPE STREQUAL "WILD")
  set_target_properties(
    ctoon
    PROPERTIES
      INTERPROCEDURAL_OPTIMIZATION OFF INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF
      INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO OFF)
endif()
set_target_properties(
  ctoon
  PROPERTIES
    POSITION_INDEPENDENT_CODE
    ON
    WINDOWS_EXPORT_ALL_SYMBOLS
    ON
    ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib"
    LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib"
    RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/bin")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    ctoon
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
