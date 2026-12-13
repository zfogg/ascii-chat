cmake_minimum_required(VERSION 3.30)
project(cached_opus LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(OPUS_BUILD_SHARED_LIBRARY OFF)
set(OPUS_BUILD_TESTING OFF)
set(OPUS_BUILD_PROGRAMS OFF)
if(EMSCRIPTEN)
  set(OPUS_DISABLE_INTRINSICS ON)
endif()
add_subdirectory("${OPUS_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
set_target_properties(
  opus
  PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    opus
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
