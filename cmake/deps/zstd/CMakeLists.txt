cmake_minimum_required(VERSION 3.30)
project(cached_zstd LANGUAGES C CXX)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(ZSTD_BUILD_SHARED OFF)
set(ZSTD_BUILD_STATIC ON)
set(ZSTD_BUILD_PROGRAMS OFF)
set(ZSTD_BUILD_TESTS OFF)
if(EMSCRIPTEN)
  set(ZSTD_MULTITHREAD_SUPPORT OFF)
endif()
add_subdirectory("${ZSTD_SOURCE_DIR}/build/cmake" upstream EXCLUDE_FROM_ALL)
set_target_properties(
  libzstd_static
  PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    libzstd_static
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
