# =============================================================================
# Options Configuration Module
# =============================================================================
# This module configures build options like mimalloc and musl
#
# Prerequisites:
#   - USE_MUSL must be set (declared before project())
#   - CMAKE_BUILD_TYPE must be set
#
# Outputs:
#   - USE_MIMALLOC option configured based on build type and musl
#   - USE_CCACHE remains available for musl builds
# =============================================================================

# Option to use mimalloc (must be defined early so build type flags can check
# it)
# =============================================================================
# mimalloc Configuration
# =============================================================================
# mimalloc provides significant performance benefits for all Release builds
#
# Default behavior by platform and build type:
#   Linux Release/RelWithDebInfo + musl:
#     - ON (musl + mimalloc = ~85% faster than glibc, MI_OVERRIDE=OFF)
#   macOS/Windows Release/RelWithDebInfo:
#     - ON (system libc + mimalloc with MI_OVERRIDE=ON for global replacement)
#   Debug/Dev builds:
#     - OFF (use system allocator for better debugging)
#
# Performance results:
#   - glibc + mimalloc:  ~60 FPS
#   - musl + mimalloc:   ~100 FPS (recommended for Linux)
#   - musl only:         ~55 FPS
#
if(USE_MUSL)
  # musl + mimalloc with MI_OVERRIDE=OFF (explicit mi_malloc/mi_free calls)
  if(CMAKE_BUILD_TYPE STREQUAL "Release"
     OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
    option(
      USE_MIMALLOC
      "Use mimalloc with musl for optimal performance (MI_OVERRIDE=OFF)" ON)
    if(USE_MIMALLOC)
      message(
        STATUS
          "${BoldGreen}mimalloc${ColorReset} enabled for musl build (MI_OVERRIDE=OFF, MI_LOCAL_DYNAMIC_TLS=ON)"
      )
    endif()
  else()
    set(USE_MIMALLOC OFF
        CACHE BOOL "Use mimalloc with musl (disabled for Debug/Dev)" FORCE)
    message(
      STATUS
        "${BoldYellow}mimalloc${ColorReset} disabled for musl Debug/Dev build - using musl's allocator"
    )
  endif()
elseif(CMAKE_BUILD_TYPE STREQUAL "Debug" OR CMAKE_BUILD_TYPE STREQUAL "Dev")
  # Debug/Dev: disable mimalloc for better debugging experience
  set(USE_MIMALLOC OFF
      CACHE
        BOOL "Use mimalloc high-performance allocator (disabled for Debug/Dev)"
        FORCE)
else()
  # Release/RelWithDebInfo on non-musl (macOS, Windows, glibc Linux)
  option(USE_MIMALLOC "Use mimalloc high-performance allocator (MI_OVERRIDE=ON)"
         ON)
endif()

# musl builds configuration
if(USE_MUSL)
  # Note: Sanitizers are automatically disabled for musl+mimalloc builds
  # in configure_sanitizers() - no need to change build type
endif()

# =============================================================================
# vcpkg Package Manager
# =============================================================================
# vcpkg provides consistent cross-platform package management
#
# Supports two modes:
#   1. Manifest mode: vcpkg.json in project root (recommended)
#   2. Classic mode: Global vcpkg installation with VCPKG_ROOT env var
#
# Default behavior by platform:
#   Windows: ON (vcpkg is the standard package manager)
#   Unix/macOS: OFF (use pkg-config/Homebrew by default)
#   musl: OFF (dependencies built from source)
#
# Auto-enabled when vcpkg toolchain is detected (CMAKE_TOOLCHAIN_FILE).
#
# When enabled, vcpkg is tried first for all dependencies before falling back
# to pkg-config (Linux/macOS) or Homebrew (macOS). Dependencies in deps/
# (like bearssl) are always built from source regardless of this setting.
#

# Auto-detect vcpkg toolchain (loaded via preset or command line)
if(DEFINED CMAKE_TOOLCHAIN_FILE AND CMAKE_TOOLCHAIN_FILE MATCHES "vcpkg")
  set(_vcpkg_toolchain_detected TRUE)
else()
  set(_vcpkg_toolchain_detected FALSE)
endif()

if(USE_MUSL)
  # musl builds always use source dependencies
  option(
    USE_VCPKG "Use vcpkg for dependency management (disabled for musl)" OFF)
elseif(_vcpkg_toolchain_detected)
  # vcpkg toolchain detected - auto-enable
  option(USE_VCPKG "Use vcpkg for dependency management" ON)
elseif(WIN32)
  # Windows defaults to vcpkg
  option(USE_VCPKG "Use vcpkg for dependency management" ON)
else()
  # Unix/macOS defaults to pkg-config/Homebrew
  option(USE_VCPKG "Use vcpkg for dependency management" OFF)
endif()

if(USE_VCPKG)
  message(STATUS "${BoldGreen}vcpkg${ColorReset} package manager enabled")
else()
  if(WIN32)
    message(
      STATUS
        "${BoldYellow}vcpkg${ColorReset} disabled - dependency resolution may fail on Windows"
    )
  else()
    message(
      STATUS
        "${BoldBlue}vcpkg${ColorReset} disabled - using pkg-config/Homebrew for dependencies"
    )
  endif()
endif()

# =============================================================================
# Shared/Dynamic Library Linking
# =============================================================================
# For package manager builds (Homebrew), use shared libraries from the system
# instead of static linking. This ensures the binary links against Homebrew's
# dynamic libraries rather than bundling static copies.
#
# Default: OFF (GitHub releases use static linking for portability)
# Homebrew: ON (link against Homebrew's shared libraries)
#
set(_asciichat_shared_deps_default OFF)
if(CMAKE_BUILD_TYPE STREQUAL "Debug" OR CMAKE_BUILD_TYPE STREQUAL "Dev")
  set(_asciichat_shared_deps_default ON)
endif()
option(
  BUILD_SHARED_LIBS
  "Build and link shared libraries instead of static libraries"
  ${_asciichat_shared_deps_default})
unset(_asciichat_shared_deps_default)
option(
  ASCIICHAT_BUILD_DEPS_FROM_SOURCE
  "Build converted dependencies from upstream sources instead of installed packages"
  OFF)
option(ASCIICHAT_INSTALLED_BY_HOMEBREW
       "Build package-managed update behavior for Homebrew" OFF)
option(ASCIICHAT_INSTALLED_BY_SCOOP
       "Build package-managed update behavior for Scoop" OFF)
option(ASCIICHAT_INSTALLED_BY_AUR
       "Build package-managed update behavior for an Arch AUR helper" OFF)

# Release tuning controls
set(ASCIICHAT_RELEASE_CPU_TUNE "portable"
    CACHE
      STRING
      "CPU tuning profile for Release builds (portable, native, x86-64-v2, x86-64-v3, custom)"
)
set_property(
  CACHE ASCIICHAT_RELEASE_CPU_TUNE
  PROPERTY STRINGS "portable;x86-64-v2;x86-64-v3;native;custom")
set(ASCIICHAT_RELEASE_CPU_CUSTOM_FLAGS ""
    CACHE
      STRING
      "Custom CPU compiler flags for Release builds (used when ASCIICHAT_RELEASE_CPU_TUNE=custom)"
)
option(ASCIICHAT_RELEASE_ENABLE_FAST_MATH
       "Enable aggressive fast-math optimizations in Release builds" OFF)
option(ASCIICHAT_RELEASE_KEEP_FRAME_POINTERS
       "Preserve frame pointers in Release builds for better diagnostics" ON)

# Static analysis is a developer-time Debug check.  Release builds must not
# invoke clang-tidy/cppcheck as part of every compilation.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  option(ASCIICHAT_ENABLE_ANALYZERS "Run clang-tidy and cppcheck during builds"
         ON)
else()
  set(ASCIICHAT_ENABLE_ANALYZERS OFF
      CACHE BOOL "Run clang-tidy and cppcheck during builds" FORCE)
endif()
set(ASCIICHAT_CLANG_TIDY ""
    CACHE STRING "Override clang-tidy executable (leave empty for auto-detect)")
set(ASCIICHAT_CPPCHECK ""
    CACHE STRING "Override cppcheck executable (leave empty for auto-detect)")

option(ASCIICHAT_ENABLE_UNITY_BUILDS
       "Enable unity builds (batch compilation) for faster rebuilds" OFF)
option(ASCIICHAT_ENABLE_CTEST_DASHBOARD
       "Configure CTest dashboards (include(CTest))" OFF)
option(
  ASCIICHAT_FORMAT_ONLY
  "Configure only the source-formatting target without project dependencies" OFF
)

# =============================================================================
# Web Build Configuration
# =============================================================================
# Build WASM/web targets as a subdirectory when enabled
#
# Default: OFF (web components are optional)
# When ON: src/web/ is added as a CMake subdirectory
#
include(CMakeDependentOption)

# BUILD_WASM is a separate Emscripten configure, so require both compiler
# drivers to be discoverable on PATH before exposing the option as enabled.
find_program(ASCIICHAT_EMCC_EXECUTABLE NAMES emcc emcc.bat)
find_program(ASCIICHAT_EMXX_EXECUTABLE NAMES em++ em++.bat)
set(ASCIICHAT_EMSCRIPTEN_ON_PATH FALSE)
if(ASCIICHAT_EMCC_EXECUTABLE AND ASCIICHAT_EMXX_EXECUTABLE)
  set(ASCIICHAT_EMSCRIPTEN_ON_PATH TRUE)
endif()

cmake_dependent_option(BUILD_WASM "Build web components (WASM, browser targets)"
                       OFF "ASCIICHAT_EMSCRIPTEN_ON_PATH" OFF)

# =============================================================================
# Executable Build Configuration
# =============================================================================
# Controls whether CLI executables are built
#
# Default: ON on desktop, OFF for iOS / WASM unless explicitly enabled.
set(_asciichat_default_build_cli ON)
if(BUILD_IOS OR BUILD_IOS_SIM OR PLATFORM_IOS OR EMSCRIPTEN)
  set(_asciichat_default_build_cli OFF)
endif()
option(BUILD_CLI "Build command-line executables"
       ${_asciichat_default_build_cli})
unset(_asciichat_default_build_cli)

