cmake_minimum_required(VERSION 3.30)
project(cached_zstd LANGUAGES C CXX)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(ZSTD_BUILD_SHARED OFF)
set(ZSTD_BUILD_STATIC ON)
set(ZSTD_BUILD_PROGRAMS OFF)
set(ZSTD_BUILD_TESTS OFF)
if(EMSCRIPTEN)
  set(ZSTD_MULTITHREAD_SUPPORT OFF)
endif()
add_subdirectory("${ZSTD_SOURCE_DIR}/build/cmake" upstream EXCLUDE_FROM_ALL)
if(ZSTD_CACHE_MUSL)
  # Avoid selecting glibc's qsort_r path in the dictionary builder.
  target_compile_options(libzstd_static PRIVATE -U_GNU_SOURCE)
  target_compile_definitions(libzstd_static PRIVATE __ANDROID__)
  set_source_files_properties(
    "${ZSTD_SOURCE_DIR}/lib/dictBuilder/cover.c"
    PROPERTIES COMPILE_DEFINITIONS __ANDROID__)
endif()
set_target_properties(
  libzstd_static
  PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    libzstd_static
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
