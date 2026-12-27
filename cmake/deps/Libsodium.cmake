# =============================================================================
# libsodium Cryptography Library Configuration
# =============================================================================
# Finds and configures libsodium cryptography library.
#
# Platform-specific dependency management:
#   - iOS, WASM/Emscripten, musl, Release static Linux: Built from source via
#     ExternalDep.cmake (canonical target: libsodium-build)
#   - Windows: Uses vcpkg
#   - Linux/macOS (non-source builds): Uses pkg-config / Homebrew
#
# Prerequisites (must be set before including this file):
#   - WIN32, UNIX, APPLE, PLATFORM_IOS, EMSCRIPTEN: Platform detection variables
#   - USE_MUSL: Whether using musl libc
#   - CMAKE_BUILD_TYPE, BUILD_SHARED_LIBS: Build configuration
#   - DEPENDENCY_CACHE_SRC_DIR, DEPENDENCY_CACHE_BUILD_DIR: Cache paths
#   - VCPKG_ROOT, VCPKG_TARGET_TRIPLET: (Windows only) vcpkg configuration
#
# Outputs (variables set by this file):
#   - _asciichat_libsodium_link: Libraries to link against
#   - _asciichat_libsodium_include: Include directories
#   - _asciichat_libsodium_found: Whether libsodium was found
#   - LIBSODIUM_BUILD_TARGET: Source-build target (when built from source)
# =============================================================================

if(
  PLATFORM_IOS
  OR
  DEFINED
  EMSCRIPTEN
  OR
  USE_MUSL
  OR
  (CMAKE_BUILD_TYPE STREQUAL "Release"
       AND UNIX
       AND NOT APPLE
       AND NOT BUILD_SHARED_LIBS))
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/ExternalDep.cmake")

  message(STATUS "Configuring ${BoldBlue}libsodium${ColorReset} from source...")

  set(_libsodium_configure_args --with-pic)
  set(_libsodium_extra_args)
  if(PLATFORM_IOS)
    list(APPEND _libsodium_extra_args EXTRA_ENV LD=ld)
  elseif(DEFINED EMSCRIPTEN)
    list(APPEND _libsodium_configure_args --disable-asm
         --disable-soname-versions ac_cv_func_memset_s=no)
    list(
      APPEND
      _libsodium_extra_args
      EXTRA_CFLAGS
      -O2
      -fPIC
      EXTRA_LDFLAGS
      --no-entry)
  endif()

  asciichat_external_autotools_project(
    libsodium
    IMPORTED_TARGET
    libsodium
    URL
    https://github.com/jedisct1/libsodium/releases/download/1.0.20-RELEASE/libsodium-1.0.20.tar.gz
    URL_HASH
    SHA256=ebb65ef6ca439333c2bb41a0c1990587288da07f6c7fd07cb3a18cc18d30ce19
    PREFIX_VAR
    LIBSODIUM_PREFIX
    BUILD_DIR_VAR
    LIBSODIUM_BUILD_DIR
    ARCHIVES
    libsodium.a
    READY_FILES
    include/sodium.h
    USE_WRAPPER
    PASS_ENV_TO_BUILD
    AUTOCONF_HOST_ARM
    arm
    CONFIGURE_ARGS
    ${_libsodium_configure_args}
    ${_libsodium_extra_args})

  set(_asciichat_libsodium_found TRUE)
  set(_asciichat_libsodium_link libsodium)
  set(_asciichat_libsodium_include "${LIBSODIUM_PREFIX}/include")
  set(LIBSODIUM_BUILD_TARGET libsodium-build)
  return()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/../utils/FindDependency.cmake)

find_dependency_library(
  NAME
  LIBSODIUM
  VCPKG_NAMES
  libsodium
  sodium
  HEADER
  sodium.h
  PKG_CONFIG
  libsodium
  HOMEBREW_PKG
  libsodium
  STATIC_LIB_NAME
  libsodium.a
  STATIC_DEFINE
  SODIUM_STATIC
  REQUIRED)
