# =============================================================================
# libsodium-bcrypt-pbkdf Configuration Module
# =============================================================================
# This module handles libsodium-bcrypt-pbkdf dependency patching and setup.
#
# Note: Windows sys/param.h fix is now in the forked submodule
#       (zfogg/libsodium-bcrypt-pbkdf, fix-windows-sys-param branch)
#
# Prerequisites:
#   - cmake/utils/Patching.cmake must be included
#
# Outputs:
#   - Applies libsodium-bcrypt-pbkdf-0-fix-ubsan.patch if needed
#   - LIBSODIUM_BCRYPT_PBKDF_LIBRARY: Built library for iOS (if applicable)
#   - LIBSODIUM_BCRYPT_PBKDF_INCLUDE_DIR: Include directory
# =============================================================================

include(${CMAKE_SOURCE_DIR}/cmake/utils/Patching.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/utils/CachedSource.cmake)
asciichat_cached_source_copy(
  LIBSODIUM_BCRYPT_PBKDF_SOURCE_DIR
  "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/libsodium-bcrypt-pbkdf"
  libsodium-bcrypt-pbkdf PATCHES
  "${CMAKE_SOURCE_DIR}/cmake/deps/patches/libsodium-bcrypt-pbkdf-upgrade-checked-add.patch"
  "${CMAKE_SOURCE_DIR}/cmake/deps/patches/libsodium-bcrypt-pbkdf-0-fix-ubsan.patch"
)

function(configure_libsodium_bcrypt_pbkdf)
  set(DEP_DIR "${LIBSODIUM_BCRYPT_PBKDF_SOURCE_DIR}")
  set(PATCHES_DIR "${CMAKE_SOURCE_DIR}/cmake/deps/patches")

  # The zfogg fork now carries this fix in its source. Keep the patch for
  # older checkout states, but do not try to reapply it when the fork has
  # already integrated the BLOWFISH_FUNC marker.
  file(READ "${DEP_DIR}/src/openbsd-compat/blowfish.c" _blowfish_source)
  string(FIND "${_blowfish_source}" "BLOWFISH_FUNC" _blowfish_fix_offset)
  if(_blowfish_fix_offset EQUAL -1)
    apply_patch(
      TARGET_DIR
      "${DEP_DIR}"
      PATCH_FILE
      "${PATCHES_DIR}/libsodium-bcrypt-pbkdf-0-fix-ubsan.patch"
      UPGRADE_FILE
      "${PATCHES_DIR}/libsodium-bcrypt-pbkdf-upgrade-checked-add.patch"
      PATCH_NUM
      0
      DESCRIPTION
      "Use checked arithmetic for Blowfish modular addition"
      ASSUME_UNCHANGED
      src/openbsd-compat/blowfish.c
      src/openbsd-compat/bcrypt_pbkdf.c)
  else()
    message(STATUS "libsodium-bcrypt-pbkdf UBSAN fix already present in source")
  endif()

  # Verify the source files exist
  if(NOT EXISTS "${DEP_DIR}/src/openbsd-compat/blowfish.c")
    message(FATAL_ERROR "libsodium-bcrypt-pbkdf source file not found")
  endif()
  if(NOT EMSCRIPTEN AND NOT PLATFORM_IOS)
    include("${CMAKE_SOURCE_DIR}/cmake/utils/CachedChildLibrary.cmake")
    get_target_property(BCRYPT_SODIUM_INCLUDE_DIRS libsodium
                        INTERFACE_INCLUDE_DIRECTORIES)
    if(NOT BCRYPT_SODIUM_INCLUDE_DIRS
       OR BCRYPT_SODIUM_INCLUDE_DIRS MATCHES "-NOTFOUND$")
      # System-package wrappers can expose the include path through the
      # package variables instead of directly on the interface target.
      if(_asciichat_libsodium_include)
        set(BCRYPT_SODIUM_INCLUDE_DIRS "${_asciichat_libsodium_include}")
      else()
        find_path(
          _bcrypt_sodium_include sodium.h
          HINTS ${LIBSODIUM_INCLUDE_DIRS} ${LIBSODIUM_INCLUDE_DIR})
        if(_bcrypt_sodium_include)
          set(BCRYPT_SODIUM_INCLUDE_DIRS "${_bcrypt_sodium_include}")
        endif()
      endif()
    endif()
    string(CONCAT _bcrypt_genex_prefix "$" "<")
    string(FIND "${BCRYPT_SODIUM_INCLUDE_DIRS}" "${_bcrypt_genex_prefix}"
           _bcrypt_genex_offset)
    if(
      NOT
      BCRYPT_SODIUM_INCLUDE_DIRS
      OR
      BCRYPT_SODIUM_INCLUDE_DIRS
      MATCHES
      "-NOTFOUND$"
      OR
      NOT
      _bcrypt_genex_offset
      EQUAL
      -1)
      if(WIN32)
        message(FATAL_ERROR "The cached bcrypt build needs libsodium headers")
      endif()
      message(
        STATUS
          "Using the parent bcrypt build: libsodium headers are not available to a child build"
      )
      return()
    endif()
    set(BCRYPT_COMPAT_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/include/compat")
    set(BCRYPT_SANITIZER_COMPILE_FLAGS "${ASCIICHAT_SANITIZER_COMPILE_FLAGS}")
    asciichat_cached_child_library(
      libsodium-bcrypt-pbkdf
      "${CMAKE_SOURCE_DIR}/cmake/deps/libsodium-bcrypt-pbkdf"
      "${DEP_DIR}"
      BCRYPT_SOURCE_DIR
      libsodium-bcrypt-pbkdf
      libsodium-bcrypt-pbkdf
      libsodium-bcrypt-pbkdf
      _bcrypt_binary)
    if(LIBSODIUM_BUILD_TARGET AND TARGET "${LIBSODIUM_BUILD_TARGET}")
      add_dependencies(libsodium-bcrypt-pbkdf-build "${LIBSODIUM_BUILD_TARGET}")
    endif()
  endif()
endfunction()

# iOS: Build libsodium-bcrypt-pbkdf as static library
if(PLATFORM_IOS)
  message(
    STATUS
      "Configuring ${BoldBlue}libsodium-bcrypt-pbkdf${ColorReset} from source (iOS cross-compile)..."
  )
  include(ExternalProject)

  set(LIBSODIUM_BCRYPT_PBKDF_PREFIX
      "${IOS_DEPS_CACHE_DIR}/libsodium-bcrypt-pbkdf")
  set(LIBSODIUM_BCRYPT_PBKDF_LIBRARY
      "${LIBSODIUM_BCRYPT_PBKDF_PREFIX}/lib/libsodium-bcrypt-pbkdf.a")
  set(LIBSODIUM_BCRYPT_PBKDF_INCLUDE_DIR
      "${LIBSODIUM_BCRYPT_PBKDF_PREFIX}/include")
  file(MAKE_DIRECTORY "${LIBSODIUM_BCRYPT_PBKDF_INCLUDE_DIR}")

  if(NOT EXISTS "${LIBSODIUM_BCRYPT_PBKDF_LIBRARY}")
    message(
      STATUS
        "  libsodium-bcrypt-pbkdf library not found in cache, will build from source"
    )

    # Get iOS SDK path
    if(BUILD_IOS_SIM)
      execute_process(
        COMMAND xcrun --sdk iphonesimulator --show-sdk-path
        OUTPUT_VARIABLE IOS_SDK_PATH OUTPUT_STRIP_TRAILING_WHITESPACE)
    else()
      execute_process(
        COMMAND xcrun --sdk iphoneos --show-sdk-path
        OUTPUT_VARIABLE IOS_SDK_PATH OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()

    set(DEP_DIR "${LIBSODIUM_BCRYPT_PBKDF_SOURCE_DIR}")

    externalproject_add(
      libsodium-bcrypt-pbkdf-ios
      SOURCE_DIR "${DEP_DIR}"
      BUILD_IN_SOURCE TRUE
      CONFIGURE_COMMAND ""
      BUILD_COMMAND
        ${CMAKE_COMMAND}
        -E
        env
        "CC=clang"
        "AR=ar"
        "OBJCOPY=/usr/local/opt/llvm/bin/llvm-objcopy"
        "CFLAGS=-fPIC -isysroot ${IOS_SDK_PATH} -arch ${IOS_ARCH} ${IOS_MIN_VERSION_FLAG}"
        HAVE_EXPLICIT_BZERO=0
        make
        clean
        lib
        "NO_REDEFINE_SYM=1"
        "CC=clang -isysroot ${IOS_SDK_PATH} -arch ${IOS_ARCH} ${IOS_MIN_VERSION_FLAG}"
        "OBJCOPY=/usr/local/opt/llvm/bin/llvm-objcopy"
      INSTALL_COMMAND
        ${CMAKE_COMMAND} -E make_directory
        "${LIBSODIUM_BCRYPT_PBKDF_PREFIX}/lib"
        "${LIBSODIUM_BCRYPT_PBKDF_INCLUDE_DIR}"
      COMMAND
        ${CMAKE_COMMAND} -E copy "${DEP_DIR}/src/libsodium-bcrypt-pbkdf.a"
        "${LIBSODIUM_BCRYPT_PBKDF_LIBRARY}"
      COMMAND
        ${CMAKE_COMMAND} -E copy_directory "${DEP_DIR}/include"
        "${LIBSODIUM_BCRYPT_PBKDF_INCLUDE_DIR}"
      BUILD_BYPRODUCTS "${LIBSODIUM_BCRYPT_PBKDF_LIBRARY}"
      LOG_BUILD TRUE
      LOG_INSTALL TRUE
      LOG_OUTPUT_ON_FAILURE TRUE)
  else()
    message(
      STATUS
        "  ${BoldBlue}libsodium-bcrypt-pbkdf${ColorReset} library found in iOS cache: ${BoldMagenta}${LIBSODIUM_BCRYPT_PBKDF_LIBRARY}${ColorReset}"
    )
  endif()

  # Create imported target for iOS
  if(NOT TARGET libsodium-bcrypt-pbkdf)
    add_library(libsodium-bcrypt-pbkdf STATIC IMPORTED GLOBAL)
    set_target_properties(
      libsodium-bcrypt-pbkdf
      PROPERTIES
        IMPORTED_LOCATION "${LIBSODIUM_BCRYPT_PBKDF_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${LIBSODIUM_BCRYPT_PBKDF_INCLUDE_DIR}")
  endif()
  if(NOT TARGET asciichat::libsodium-bcrypt-pbkdf)
    add_library(asciichat::libsodium-bcrypt-pbkdf ALIAS libsodium-bcrypt-pbkdf)
  endif()
  if(TARGET libsodium-bcrypt-pbkdf-ios)
    add_dependencies(libsodium-bcrypt-pbkdf libsodium-bcrypt-pbkdf-ios)
  endif()

  message(
    STATUS
      "${BoldGreen}✓${ColorReset} libsodium-bcrypt-pbkdf (iOS): ${LIBSODIUM_BCRYPT_PBKDF_LIBRARY}"
  )
  return()
endif()
