cmake_minimum_required(VERSION 3.30)
project(cached_libflags LANGUAGES C)
set(BUILD_SHARED_LIBS ${ASCIICHAT_CACHED_LIBRARY_SHARED})
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
add_library(libplatform INTERFACE)
add_library(libplatform::libplatform ALIAS libplatform)
if(LIBFLAGS_PLATFORM_STATIC)
  target_compile_definitions(libplatform INTERFACE PLATFORM_STATIC)
endif()
if(EXISTS
   "${LIBFLAGS_LIBPLATFORM_SOURCE_DIR}/include/libplatform/abi_config.h.in")
  set(_libflags_effective_c_flags "${CMAKE_C_FLAGS}")
  if(CMAKE_BUILD_TYPE)
    string(TOUPPER "${CMAKE_BUILD_TYPE}" _libflags_build_type_upper)
    if(DEFINED CMAKE_C_FLAGS_${_libflags_build_type_upper})
      string(APPEND _libflags_effective_c_flags
             " ${CMAKE_C_FLAGS_${_libflags_build_type_upper}}")
    endif()
  endif()
  if(NDEBUG
     OR _libflags_effective_c_flags MATCHES "(^|[ \t])[-/]DNDEBUG([= \t]|$)")
    set(LIBPLATFORM_DEBUG_SYNC 0)
  else()
    set(LIBPLATFORM_DEBUG_SYNC 1)
  endif()
  configure_file(
    "${LIBFLAGS_LIBPLATFORM_SOURCE_DIR}/include/libplatform/abi_config.h.in"
    "${CMAKE_BINARY_DIR}/generated/include/libplatform/abi_config.h"
    @ONLY)
  target_include_directories(
    libplatform
    BEFORE
    INTERFACE "${CMAKE_BINARY_DIR}/generated/include")
  unset(_libflags_effective_c_flags)
  unset(_libflags_build_type_upper)
  unset(LIBPLATFORM_DEBUG_SYNC)
endif()
if(ASCIICHAT_CACHED_LIBRARY_SHARED)
  # libflags is not sanitizer-instrumented in the parent build. Keep its TOML
  # implementation in this child graph rather than linking the application's
  # instrumented archive into an otherwise uninstrumented DLL.
  add_library(
    libflags-tomlc17
    STATIC "${LIBFLAGS_TOMLC17_SOURCE_DIR}/src/tomlc17.c")
  set_target_properties(
    libflags-tomlc17
    PROPERTIES POSITION_INDEPENDENT_CODE ON)
  if(WIN32)
    target_compile_definitions(libflags-tomlc17 PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
else()
  add_library(libflags-tomlc17 INTERFACE)
endif()
add_library(cyaml_static INTERFACE)
target_include_directories(
  cyaml_static
  INTERFACE "${LIBFLAGS_CYAML_SOURCE_DIR}/src")
add_library(utf8proc INTERFACE)
target_include_directories(
  utf8proc
  INTERFACE "${LIBPLATFORM_UTF8PROC_SOURCE_DIR}")
add_library(pcre2 INTERFACE)
add_library(yyjson INTERFACE)
if(ASCIICHAT_CACHED_LIBRARY_SHARED)
  target_link_libraries(libplatform INTERFACE "${LIBFLAGS_PLATFORM_LIBRARY}")
  target_link_libraries(cyaml_static INTERFACE "${LIBFLAGS_CYAML_LIBRARY}")
  target_link_libraries(utf8proc INTERFACE "${LIBFLAGS_UTF8PROC_LIBRARY}")
  target_link_libraries(pcre2 INTERFACE "${LIBFLAGS_PCRE2_LIBRARY}")
  target_link_libraries(yyjson INTERFACE "${LIBFLAGS_YYJSON_LIBRARY}")
endif()
set(LIBFLAGS_UTF8PROC_TARGET utf8proc)
set(LIBFLAGS_PCRE2_TARGET pcre2)
set(LIBFLAGS_YYJSON_TARGET yyjson)
include("${LIBFLAGS_SOURCE_DIR}/deps/cmake-utils/CxxApi.cmake")
include("${LIBFLAGS_SOURCE_DIR}/cmake/LibflagsTarget.cmake")
add_subdirectory("${LIBFLAGS_SOURCE_DIR}/lib" upstream EXCLUDE_FROM_ALL)
if(LIBFLAGS_PLATFORM_STATIC)
  target_compile_definitions(libflags PRIVATE PLATFORM_STATIC)
endif()
if(NDEBUG)
  target_compile_definitions(libflags PRIVATE NDEBUG)
endif()
if(UNIX AND NOT EMSCRIPTEN)
  target_link_libraries(libflags PRIVATE m)
endif()
target_compile_definitions(libflags PRIVATE UTF8PROC_STATIC=1)
if(WIN32 AND ASCIICHAT_CACHED_LIBRARY_SHARED)
  target_compile_definitions(libflags PRIVATE YYJSON_IMPORTS=1)
endif()
if(EMSCRIPTEN)
  target_compile_options(libflags PRIVATE -pthread)
endif()
set_target_properties(
  libflags
  PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib" RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/bin" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    libflags
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
