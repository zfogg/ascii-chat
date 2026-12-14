cmake_minimum_required(VERSION 3.30)
if(NOT CMAKE_OBJECT_PATH_MAX)
  set(CMAKE_OBJECT_PATH_MAX 200)
endif()
project(cached_catch2 LANGUAGES CXX)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(BUILD_SHARED_LIBS "${CATCH2_CACHE_SHARED}")
set(CATCH_BUILD_TESTING OFF)
set(CATCH_INSTALL_DOCS OFF)
set(CATCH_INSTALL_HELPERS OFF)
add_subdirectory("${CATCH2_SOURCE_DIR}" a EXCLUDE_FROM_ALL)
foreach(_target Catch2 Catch2WithMain)
  target_include_directories(
    ${_target}
    BEFORE
    PRIVATE "${CATCH2_SOURCE_DIR}/src")
  if(
    WIN32
    AND
    CMAKE_MSVC_RUNTIME_LIBRARY
    AND
    NOT
    CMAKE_MSVC_RUNTIME_LIBRARY
    MATCHES
    "Debug")
    target_compile_definitions(${_target} PRIVATE _ITERATOR_DEBUG_LEVEL=0)
  endif()
endforeach()
export(
  TARGETS Catch2 Catch2WithMain
  NAMESPACE Catch2::
  FILE "${CMAKE_BINARY_DIR}/catch2-targets.cmake")
set(_manifest "set(ASCIICHAT_CATCH2_ARTIFACTS\n")
foreach(_target Catch2 Catch2WithMain)
  string(APPEND _manifest "  [==[$<TARGET_FILE:${_target}>]==]\n")
  if(WIN32 AND BUILD_SHARED_LIBS)
    string(APPEND _manifest "  [==[$<TARGET_LINKER_FILE:${_target}>]==]\n")
  endif()
endforeach()
string(APPEND _manifest ")\n")
file(
  GENERATE
  OUTPUT "${CMAKE_BINARY_DIR}/catch2-artifacts.cmake"
  CONTENT "${_manifest}")
add_custom_command(
  OUTPUT "${CMAKE_BINARY_DIR}/catch2-ready.stamp"
  COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_BINARY_DIR}/catch2-ready.stamp"
  DEPENDS Catch2 Catch2WithMain
  VERBATIM)
add_custom_target(catch2-cache DEPENDS "${CMAKE_BINARY_DIR}/catch2-ready.stamp")
