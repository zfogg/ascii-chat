cmake_minimum_required(VERSION 3.30)
project(cached_utf8proc LANGUAGES C)
if(NOT EXISTS "${UTF8PROC_SOURCE_DIR}/utf8proc.c")
  message(FATAL_ERROR "UTF8PROC_SOURCE_DIR must contain utf8proc.c")
endif()
add_library(utf8proc STATIC "${UTF8PROC_SOURCE_DIR}/utf8proc.c")
target_include_directories(utf8proc PUBLIC "${UTF8PROC_SOURCE_DIR}")
target_compile_definitions(utf8proc PUBLIC UTF8PROC_STATIC=1)
set_target_properties(
  utf8proc
  PROPERTIES
    POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    utf8proc
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
