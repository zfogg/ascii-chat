# =============================================================================
# iOS Platform Configuration Module
# =============================================================================
# This module handles iOS cross-compilation setup.
#
# Options:
#   - BUILD_IOS:       Build for iOS device (arm64)
#   - BUILD_IOS_SIM:   Build for iOS Simulator (arm64)
#
# These are cache options, not presets. Usage:
#   cmake --preset default -B build-ios -DBUILD_IOS=ON
#   cmake --preset default -B build-ios-sim -DBUILD_IOS_SIM=ON
#
# The toolchain is configured directly in CMakeLists.txt before project().
# =============================================================================

option(BUILD_IOS "Build for iOS device (arm64)" OFF)
option(BUILD_IOS_SIM "Build for iOS Simulator (arm64)" OFF)

# Configure cross-compilation settings if building for iOS
if(BUILD_IOS OR BUILD_IOS_SIM)
  set(PLATFORM_IOS TRUE CACHE BOOL "Build for iOS" FORCE)
  set(PLATFORM_POSIX TRUE CACHE BOOL "iOS uses POSIX" FORCE)
  set(PLATFORM_DARWIN TRUE CACHE BOOL "iOS is Darwin-based" FORCE)
  set(CMAKE_CROSSCOMPILING TRUE CACHE BOOL "iOS is cross-compile" FORCE)
  set(CMAKE_SYSTEM_NAME iOS CACHE STRING "iOS system name" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "17.0"
      CACHE STRING "iOS deployment target" FORCE)
  if(NOT CMAKE_OSX_ARCHITECTURES)
    set(_ios_host_arch "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    if(NOT _ios_host_arch)
      execute_process(
        COMMAND uname -m
        OUTPUT_VARIABLE _ios_host_arch OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
    if(BUILD_IOS_SIM AND _ios_host_arch MATCHES "^(x86_64|AMD64|i686)$")
      set(CMAKE_OSX_ARCHITECTURES "x86_64"
          CACHE STRING "iOS architecture" FORCE)
    else()
      set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "iOS architecture" FORCE)
    endif()
  endif()
  set(IOS_ARCH "${CMAKE_OSX_ARCHITECTURES}"
      CACHE STRING "iOS target architecture" FORCE)
  unset(ENV{LDFLAGS})
  unset(ENV{CPPFLAGS})
  set(CMAKE_XCODE_ATTRIBUTE_ENABLE_BITCODE NO
      CACHE BOOL "Disable bitcode" FORCE)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "iOS uses static libs" FORCE)
  set(BUILD_TESTING OFF CACHE BOOL "iOS disables tests" FORCE)
  if(NOT DEFINED BUILD_CLI)
    set(BUILD_CLI OFF CACHE BOOL "Build command-line executables" FORCE)
  endif()

  # Set centralized iOS dependencies cache directory
  # Used by all iOS dependencies (OpenSSL, BearSSL, zstd, yyjson, libsodium,
  # FreeType, libvterm, WebRTC, etc.)
  # Note: ASCIICHAT_DEPS_CACHE_DIR already includes CMAKE_BUILD_TYPE, so just
  # append /ios
  if(BUILD_IOS_SIM)
    set(CMAKE_OSX_SYSROOT "iphonesimulator")
    set(IOS_BUILD_VARIANT "sim")
    set(IOS_MIN_VERSION_FLAG
        "-mios-simulator-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}"
        CACHE STRING "iOS minimum deployment version compiler flag" FORCE)
    message(STATUS "Platform: iOS Simulator (${IOS_ARCH})")
  else()
    set(CMAKE_OSX_SYSROOT "iphoneos")
    set(IOS_BUILD_VARIANT "device")
    set(IOS_MIN_VERSION_FLAG
        "-miphoneos-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}"
        CACHE STRING "iOS minimum deployment version compiler flag" FORCE)
    message(STATUS "Platform: iOS Device (${IOS_ARCH})")
  endif()

  if(DEPENDENCY_CACHE_ROOT)
    set(_ios_cache_root "${DEPENDENCY_CACHE_ROOT}")
  elseif(ASCIICHAT_DEPS_CACHE_ROOT)
    set(_ios_cache_root "${ASCIICHAT_DEPS_CACHE_ROOT}")
  else()
    set(_ios_cache_root "${CMAKE_SOURCE_DIR}/.deps-cache")
  endif()
  if(NOT ASCIICHAT_DEPS_CACHE_ROOT)
    set(ASCIICHAT_DEPS_CACHE_ROOT "${_ios_cache_root}"
        CACHE PATH "Compatibility deps cache root for iOS" FORCE)
  endif()
  if(NOT ASCIICHAT_DEPS_CACHE_DIR)
    set(_ios_cache_type "${CMAKE_BUILD_TYPE}")
    if(NOT _ios_cache_type)
      set(_ios_cache_type "Debug")
    endif()
    set(ASCIICHAT_DEPS_CACHE_DIR "${_ios_cache_root}/${_ios_cache_type}"
        CACHE PATH "Compatibility deps cache dir for iOS" FORCE)
  endif()

  if(IOS_ARCH STREQUAL "arm64")
    set(IOS_DEPS_CACHE_DIR "${ASCIICHAT_DEPS_CACHE_DIR}/ios"
        CACHE PATH "iOS deps cache" FORCE)
  else()
    set(IOS_DEPS_CACHE_DIR
        "${ASCIICHAT_DEPS_CACHE_DIR}/ios-${IOS_BUILD_VARIANT}-${IOS_ARCH}"
        CACHE PATH "iOS deps cache" FORCE)
  endif()
  file(MAKE_DIRECTORY "${IOS_DEPS_CACHE_DIR}")

  message(STATUS "iOS deps cache: ${IOS_DEPS_CACHE_DIR}")
endif()
