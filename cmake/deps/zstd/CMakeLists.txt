cmake_minimum_required(VERSION 3.30)
project(cached_zstd LANGUAGES C CXX)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(ZSTD_BUILD_SHARED "${ZSTD_CACHE_SHARED}")
if(ZSTD_CACHE_SHARED)
  set(ZSTD_BUILD_STATIC OFF)
  set(_zstd_target libzstd_shared)
else()
  set(ZSTD_BUILD_STATIC ON)
  set(_zstd_target libzstd_static)
endif()
set(ZSTD_BUILD_PROGRAMS OFF)
set(ZSTD_BUILD_TESTS OFF)
if(EMSCRIPTEN)
  set(ZSTD_MULTITHREAD_SUPPORT OFF)
endif()
add_subdirectory("${ZSTD_SOURCE_DIR}/build/cmake" upstream EXCLUDE_FROM_ALL)
if(WIN32 AND ZSTD_CACHE_SHARED)
  # Upstream sets this only for MSVC, but Clang targeting the MSVC ABI also
  # needs exported symbols in the DLL and its import library.
  target_compile_definitions(libzstd_shared PRIVATE ZSTD_DLL_EXPORT=1)
endif()
if(USE_MUSL)
  # Avoid selecting glibc's qsort_r path in the dictionary builder.
  target_compile_options(${_zstd_target} PRIVATE -U_GNU_SOURCE)
  target_compile_definitions(${_zstd_target} PRIVATE __ANDROID__)
  set_source_files_properties("${ZSTD_SOURCE_DIR}/lib/dictBuilder/cover.c" PROPERTIES COMPILE_DEFINITIONS __ANDROID__)
endif()
set_target_properties(
  ${_zstd_target} PROPERTIES OUTPUT_NAME zstd DEBUG_POSTFIX "" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
                             LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib" RUNTIME_OUTPUT_DIRECTORY
                             "${CMAKE_BINARY_DIR}/bin")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    ${_zstd_target} PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                               "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                               "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
