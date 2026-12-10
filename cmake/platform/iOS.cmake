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
set(ASCIICHAT_IOS_DEPLOYMENT_TARGET "17.0" CACHE STRING
    "Minimum iOS deployment target for native app and dependencies")

# Configure cross-compilation settings if building for iOS
if(BUILD_IOS OR BUILD_IOS_SIM)
  set(PLATFORM_IOS TRUE CACHE BOOL "Build for iOS" FORCE)
  set(PLATFORM_POSIX TRUE CACHE BOOL "iOS uses POSIX" FORCE)
  set(PLATFORM_DARWIN TRUE CACHE BOOL "iOS is Darwin-based" FORCE)
  set(CMAKE_CROSSCOMPILING TRUE CACHE BOOL "iOS is cross-compile" FORCE)
  set(CMAKE_SYSTEM_NAME iOS CACHE STRING "iOS system name" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "${ASCIICHAT_IOS_DEPLOYMENT_TARGET}"
      CACHE STRING "iOS deployment target" FORCE)
  if(NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "iOS architecture")
  endif()
  set(CMAKE_XCODE_ATTRIBUTE_ENABLE_BITCODE NO
      CACHE BOOL "Disable bitcode" FORCE)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "iOS uses static libs" FORCE)
  set(BUILD_TESTING OFF CACHE BOOL "iOS disables tests" FORCE)
  set(BUILD_EXECUTABLES OFF CACHE BOOL "iOS disables executables" FORCE)

  set(IOS_DEPS_CACHE_DIR "${ASCIICHAT_DEPS_CACHE_DIR}"
      CACHE PATH "iOS deps cache" FORCE)
  file(MAKE_DIRECTORY "${IOS_DEPS_CACHE_DIR}")

  if(BUILD_IOS_SIM)
    set(CMAKE_OSX_SYSROOT "iphonesimulator")
    set(IOS_BUILD_VARIANT "sim")
    set(_ios_compiler_target
        "${CMAKE_OSX_ARCHITECTURES}-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET}-simulator"
    )
    message(STATUS "Platform: iOS Simulator (${CMAKE_OSX_ARCHITECTURES})")
  else()
    set(CMAKE_OSX_SYSROOT "iphoneos")
    set(IOS_BUILD_VARIANT "device")
    set(_ios_compiler_target
        "${CMAKE_OSX_ARCHITECTURES}-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET}")
    message(STATUS "Platform: iOS Device (arm64)")
  endif()
  set(CMAKE_C_COMPILER_TARGET "${_ios_compiler_target}"
      CACHE STRING "iOS C compiler target" FORCE)
  set(CMAKE_CXX_COMPILER_TARGET "${_ios_compiler_target}"
      CACHE STRING "iOS C++ compiler target" FORCE)

  if(NOT CMAKE_Swift_COMPILER AND NOT DEFINED ENV{SWIFTC})
    execute_process(
      COMMAND xcrun --sdk "${CMAKE_OSX_SYSROOT}" --find swiftc
      OUTPUT_VARIABLE CMAKE_Swift_COMPILER OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
  endif()
  # CMake propagates the native C optimization/warning interface to mixed
  # Swift targets. Use the iOS wrapper so those C-only flags are filtered
  # consistently for both Swift compilation and final linking.
  set(CMAKE_Swift_COMPILER
      "${CMAKE_SOURCE_DIR}/cmake/scripts/ios-swiftc-wrapper.sh"
      CACHE FILEPATH "iOS Swift compiler wrapper" FORCE)
  set(CMAKE_Swift_COMPILER_TARGET "${_ios_compiler_target}"
      CACHE STRING "iOS Swift compiler target")
  message(STATUS "iOS deps cache: ${IOS_DEPS_CACHE_DIR}")
endif()
