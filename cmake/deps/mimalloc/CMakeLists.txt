cmake_minimum_required(VERSION 3.30)
project(cached_mimalloc LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(MI_BUILD_SHARED "${ASCIICHAT_CACHED_LIBRARY_SHARED}")
if(MI_BUILD_SHARED)
  set(MI_BUILD_STATIC OFF)
  set(_mimalloc_target mimalloc)
else()
  set(MI_BUILD_STATIC ON)
  set(_mimalloc_target mimalloc-static)
endif()
set(MI_BUILD_OBJECT OFF)
set(MI_BUILD_TESTS OFF)
set(MI_OVERRIDE OFF)
set(MI_WIN_REDIRECT OFF)
set(MI_INSTALL_TOPLEVEL OFF)
set(MI_TRACK_ASAN "${MIMALLOC_CACHE_TRACK_ASAN}")
if(MIMALLOC_CACHE_MUSL)
  set(MI_LOCAL_DYNAMIC_TLS ON)
  set(CMAKE_INTERPROCEDURAL_OPTIMIZATION OFF)
endif()
add_subdirectory("${MIMALLOC_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
get_target_property(_mimalloc_links ${_mimalloc_target} LINK_LIBRARIES)
if(NOT _mimalloc_links)
  set(_mimalloc_links "")
endif()
file(WRITE "${CMAKE_BINARY_DIR}/mimalloc-link-libraries.cmake"
     "set(MIMALLOC_CACHE_LINK_LIBRARIES [==[${_mimalloc_links}]==])\n")
if(MSVC OR CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  target_compile_options(${_mimalloc_target} PRIVATE /FIerrno.h)
else()
  target_compile_options(${_mimalloc_target} PRIVATE -include errno.h)
endif()
if(UNIX)
  target_compile_options(
    ${_mimalloc_target}
    PRIVATE -fPIC -ftls-model=global-dynamic)
endif()
set_target_properties(
  ${_mimalloc_target}
  PROPERTIES
    OUTPUT_NAME
    mimalloc
    DEBUG_POSTFIX
    ""
    ARCHIVE_OUTPUT_NAME
    mimalloc
    ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib"
    LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib"
    RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/bin")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    ${_mimalloc_target}
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
