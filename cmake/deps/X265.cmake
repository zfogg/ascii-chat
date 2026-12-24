# =============================================================================
# x265 HEVC Encoder Library Configuration
# =============================================================================
# Finds and configures x265 for HEVC encoding support in FFmpeg
#
# Platform-specific dependency management:
#   - musl: Built from source with the selected Clang musl target
#   - Linux/macOS (non-musl): Uses pkg-config for system packages
#   - Windows: Uses vcpkg
#
# Output: `x265::x265` and `asciichat-x265`; `X265_PREFIX` is retained as
# install metadata for FFmpeg's autotools configure step.
# =============================================================================

set(X265_VERSION "4.1")
set(X265_HASH "7d23cdcdbd510728202c0dfbf7c51eda26a395de2096c504c2b10d6035711102"
)

# =============================================================================
# Windows: x265 supplied through the vcpkg FFmpeg feature
# =============================================================================
if(WIN32)
  message(STATUS "⚠ x265 supplied by vcpkg FFmpeg")
  add_library(asciichat-x265 INTERFACE)
  return()
endif()

if(EMSCRIPTEN)
  message(STATUS "⚠ x265 not needed for Emscripten web targets")
  add_library(asciichat-x265 INTERFACE)
  return()
endif()

# =============================================================================
# musl: Build from source
# =============================================================================
if(USE_MUSL OR PLATFORM_IOS)
  # GCC's host libstdc++/glibc toolchain cannot produce a musl-compatible
  # x265 archive on this platform: GCC 16 emits glibc __isoc23_* and libmvec
  # references from x265's C++ sources. Clang's musl libc++ path remains
  # supported; GCC+musl uses FFmpeg's built-in codecs instead.
  if(USE_MUSL AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(
      STATUS
        "x265 disabled for GCC musl builds (host C++ runtime is not musl-compatible)"
    )
    add_library(asciichat-x265 INTERFACE)
    return()
  endif()
  include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
  set(X265_PREFIX "${DEPENDENCY_CACHE_BUILD_DIR}/x265/install")
  function(asciichat_build_x265)
    asciichat_dependency_defaults()
    set(_prefix "${X265_PREFIX}")
    set(CMAKE_INSTALL_PREFIX "${_prefix}")
    set(CMAKE_CXX_STANDARD 14)
    set(ENABLE_SHARED OFF)
    set(ENABLE_CLI OFF)
    set(ENABLE_ASSEMBLY OFF)
    set(ENABLE_LIBNUMA OFF)
    dependency_cache_declare(
      x265
      BINARY_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/x265"
      URL
      "https://bitbucket.org/multicoreware/x265_git/get/${X265_VERSION}.tar.gz"
      URL_HASH
      "SHA256=${X265_HASH}"
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE
      PATCH_COMMAND
      "${CMAKE_COMMAND}"
      "-DX265_SOURCE_DIR=<SOURCE_DIR>"
      -P
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/patch-x265-cmake.cmake"
      EXCLUDE_FROM_ALL)
    fetchcontent_getproperties(x265)
    if(NOT x265_POPULATED)
      cmake_policy(PUSH)
      if(POLICY CMP0169)
        cmake_policy(SET CMP0169 OLD)
      endif()
      dependency_cache_populate(x265)
      cmake_policy(POP)
    endif()
    if(FETCHCONTENT_SOURCE_DIR_X265)
      set(X265_SOURCE_DIR "${x265_SOURCE_DIR}")
      include(
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/patch-x265-cmake.cmake")
    endif()
    file(
      SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/patch-x265-cmake.cmake"
      X265_PATCH_ID)
    include(
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
    asciichat_cached_child_library(
      x265
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/x265"
      "${x265_SOURCE_DIR}"
      X265_SOURCE_DIR
      x265-static
      x265-static
      x265
      _x265_child_binary)
    file(MAKE_DIRECTORY "${_x265_child_binary}/upstream")
    target_include_directories(
      x265-static
      INTERFACE
        "$<BUILD_INTERFACE:${x265_SOURCE_DIR}/source>"
        "$<BUILD_INTERFACE:${_x265_child_binary}/upstream>")
    add_custom_target(
      asciichat-x265-stage
      COMMAND
        "${CMAKE_COMMAND}" --install "${_x265_child_binary}/upstream" --prefix
        "${_prefix}"
      COMMAND
        "${CMAKE_COMMAND}" "-DPREFIX=${_prefix}" -P
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../scripts/FixX265PkgConfig.cmake"
      DEPENDS x265-static
      VERBATIM)
  endfunction()
  asciichat_build_x265()
  if(NOT TARGET x265::x265)
    add_library(x265::x265 ALIAS x265-static)
  endif()
  if(NOT TARGET asciichat-x265)
    add_library(asciichat-x265 INTERFACE)
    target_link_libraries(asciichat-x265 INTERFACE x265-static)
  endif()
  return()
endif()

# =============================================================================
# Non-musl: Use system package via pkg-config
# =============================================================================
include(FindPkgConfig)
pkg_check_modules(_asciichat_x265 REQUIRED x265)

if(APPLE AND CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT BUILD_SHARED_LIBS)
  find_library(
    _asciichat_x265_static_library
    NAMES libx265.a
    PATHS ${_asciichat_x265_LIBRARY_DIRS} NO_DEFAULT_PATH)
  if(NOT _asciichat_x265_static_library)
    message(
      FATAL_ERROR "Static x265 is required for portable macOS Release builds")
  endif()
  set(_asciichat_x265_link "${_asciichat_x265_static_library}")
  message(
    STATUS
      "${BoldGreen}✓${ColorReset} x265 (static): ${_asciichat_x265_static_library}"
  )
else()
  set(_asciichat_x265_link ${_asciichat_x265_LDFLAGS})
  message(STATUS "${BoldGreen}✓${ColorReset} x265 found")
endif()

if(NOT TARGET x265::x265)
  add_library(x265::x265 INTERFACE IMPORTED)
  target_include_directories(
    x265::x265
    SYSTEM
    INTERFACE ${_asciichat_x265_INCLUDE_DIRS})
  target_link_libraries(x265::x265 INTERFACE ${_asciichat_x265_link})
  if(ASCIICHAT_MACOS_STATIC_SDK)
    set_property(
      TARGET x265::x265
      PROPERTY
        INTERFACE_ASCIICHAT_SDK_ARCHIVES "${_asciichat_x265_static_library}")
  endif()
endif()
if(NOT TARGET asciichat-x265)
  add_library(asciichat-x265 INTERFACE)
  target_link_libraries(asciichat-x265 INTERFACE x265::x265)
endif()
