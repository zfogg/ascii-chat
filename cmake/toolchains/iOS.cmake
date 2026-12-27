# =============================================================================
# iOS CMake Toolchain
# =============================================================================
# This toolchain configures CMake for cross-compilation to iOS.
# It sets the necessary flags for arm64 iOS and iOS Simulator.
#
# Usage:
#   iOS device:
#     cmake --preset default -B build-ios -DBUILD_IOS=ON
#   iOS simulator:
#     cmake --preset default -B build-ios-sim -DBUILD_IOS_SIM=ON
#
# The iOS.cmake toolchain is NOT used directly. Instead, the
# BUILD_IOS/BUILD_IOS_SIM
# options in CMakeLists.txt configure cross-compilation settings directly.
# =============================================================================

set(CMAKE_SYSTEM_NAME iOS)
set(CMAKE_OSX_DEPLOYMENT_TARGET "17.0")
if(NOT CMAKE_OSX_ARCHITECTURES)
  if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i686)$")
    set(CMAKE_OSX_ARCHITECTURES "x86_64")
  else()
    set(CMAKE_OSX_ARCHITECTURES "arm64")
  endif()
endif()
set(CMAKE_CROSSCOMPILING TRUE)

# Use Clang (project default)
if(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
  if(NOT CMAKE_OSX_SYSROOT)
    set(CMAKE_OSX_SYSROOT "iphonesimulator")
  endif()
  set(CMAKE_C_COMPILER_TARGET x86_64-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET}-simulator)
else()
  set(CMAKE_C_COMPILER_TARGET arm64-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET})
endif()

# Bitcode is deprecated in Xcode 14+
set(CMAKE_XCODE_ATTRIBUTE_ENABLE_BITCODE NO)

# Framework search paths
set(CMAKE_FIND_FRAMEWORK FIRST)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
