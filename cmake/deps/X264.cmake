# =============================================================================
# x264 H.264/AVC Encoder Library Configuration
# =============================================================================
# Finds and configures x264 for H.264 encoding support in FFmpeg
#
# Platform-specific dependency management:
#   - musl: Built from source with the selected Clang musl target
#   - Linux/macOS (non-musl): Uses pkg-config for system packages
#   - Windows: Uses vcpkg
#
# Output: `x264::x264` and `x264`; `X264_PREFIX` is retained as
# install metadata for FFmpeg's autotools configure step.
# =============================================================================

# Stable snapshot from code.videolan.org (x264 doesn't do versioned releases)
set(X264_COMMIT "4613ac3c15fd75cebc4b9f65b7fb95e70a3acce1")
set(X264_HASH "44ce79258656d7dbe06165321cb989cc242a66effa308e25d2f0a197b50f8398"
)

# =============================================================================
# Windows: x264 supplied through the vcpkg FFmpeg feature
# =============================================================================
if(WIN32)
  message(STATUS "⚠ x264 supplied by vcpkg FFmpeg")
  add_library(x264 INTERFACE)
  return()
endif()

# Emscripten's web builds do not link the native FFmpeg encoder path.  Do not
# require a host x264 pkg-config module when generating the browser targets.
if(EMSCRIPTEN OR PLATFORM_IOS)
  message(STATUS "⚠ x264 not needed for this platform's FFmpeg configuration")
  add_library(x264 INTERFACE)
  return()
endif()

# =============================================================================
# musl: Build from source
# =============================================================================
if(USE_MUSL)
  message(
    STATUS "Configuring ${BoldBlue}x264${ColorReset} from source (musl)...")
  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _x264_script_id)
  asciichat_musl_autotools_project(
    x264
    TARGET_NAME
    x264-musl
    USE_WRAPPER
    NO_DEFAULT_AUTOTOOLS_ARGS
    PASS_ENV_TO_BUILD
    URL
    "https://codeload.github.com/mirror/x264/tar.gz/${X264_COMMIT}"
    URL_HASH
    "SHA256=${X264_HASH}"
    PREFIX_VAR
    X264_PREFIX
    BUILD_DIR_VAR
    X264_BUILD_DIR
    CACHE_INPUTS
    "${_x264_script_id}"
    CONFIGURE_ARGS
    "--prefix=<PREFIX>"
    --enable-static
    --disable-shared
    --enable-pic
    --disable-cli
    --disable-asm
    --disable-opencl
    --disable-avs
    --disable-swscale
    --disable-lavf
    --disable-ffms
    --disable-gpac
    --disable-lsmash
    ARCHIVES
    libx264.a)

  if(NOT TARGET x264::x264)
    add_library(x264::x264 STATIC IMPORTED GLOBAL)
    set_target_properties(
      x264::x264
      PROPERTIES
        IMPORTED_LOCATION "${X264_PREFIX}/lib/libx264.a"
        INTERFACE_INCLUDE_DIRECTORIES "${X264_PREFIX}/include")
  endif()
  if(TARGET x264-musl)
    add_dependencies(x264::x264 x264-musl)
  endif()

  if(NOT TARGET x264)
    add_library(x264 INTERFACE)
    target_link_libraries(x264 INTERFACE x264::x264)
  endif()
  message(
    STATUS
      "${BoldGreen}✓${ColorReset} x264 (musl): ${X264_PREFIX}/lib/libx264.a")
  return()
endif()

# =============================================================================
# Non-musl: Use system package via pkg-config
# =============================================================================
include(FindPkgConfig)
pkg_check_modules(_asciichat_x264 REQUIRED x264)

if(APPLE AND CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT BUILD_SHARED_LIBS)
  find_library(
    _asciichat_x264_static_library
    NAMES libx264.a
    PATHS ${_asciichat_x264_LIBRARY_DIRS} NO_DEFAULT_PATH)
  if(NOT _asciichat_x264_static_library)
    message(
      FATAL_ERROR "Static x264 is required for portable macOS Release builds")
  endif()
  set(_asciichat_x264_link "${_asciichat_x264_static_library}")
  message(
    STATUS
      "${BoldGreen}✓${ColorReset} x264 (static): ${_asciichat_x264_static_library}"
  )
else()
  set(_asciichat_x264_link "${_asciichat_x264_LDFLAGS}")
  message(STATUS "${BoldGreen}✓${ColorReset} x264 found")
endif()

if(NOT TARGET x264::x264)
  add_library(x264::x264 INTERFACE IMPORTED)
  target_include_directories(
    x264::x264
    SYSTEM
    INTERFACE ${_asciichat_x264_INCLUDE_DIRS})
  target_link_libraries(x264::x264 INTERFACE ${_asciichat_x264_link})
  if(ASCIICHAT_MACOS_STATIC_SDK)
    set_property(
      TARGET x264::x264
      PROPERTY
        INTERFACE_ASCIICHAT_SDK_ARCHIVES "${_asciichat_x264_static_library}")
  endif()
endif()
if(NOT TARGET x264)
  add_library(x264 INTERFACE)
  target_link_libraries(x264 INTERFACE x264::x264)
endif()
