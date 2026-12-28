# =============================================================================
# libgpg-error Library Configuration
# =============================================================================
# Finds or builds libgpg-error (required by libassuan).
#
# Platform-specific dependency management:
#   - Windows: Built from official source tarball via CachedChildLibrary
#   - iOS / musl / Linux static Release: Built from official source tarball
#   - Linux/macOS (non-musl): Uses pkg-config / Homebrew
#
# Output:
#   - libgpg-error - canonical consumer target
# =============================================================================

include_guard(GLOBAL)

if(TARGET libgpg-error)
  return()
endif()

set(_libgpg_error_version "1.55")
set(_libgpg_error_url
    "https://gnupg.org/ftp/gcrypt/libgpg-error/libgpg-error-${_libgpg_error_version}.tar.bz2"
)
set(_libgpg_error_hash
    "SHA256=95b178148863f07d45df0cea67e880a79b9ef71f5d230baddc0071128516ef78")

if(WIN32)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")

  function(asciichat_build_libgpg_error_windows)
    asciichat_dependency_defaults()
    dependency_cache_declare(
      libgpg-error
      URL
      "${_libgpg_error_url}"
      URL_HASH
      "${_libgpg_error_hash}"
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE
      EXCLUDE_FROM_ALL)
    fetchcontent_getproperties(libgpg-error)
    if(NOT libgpg-error_POPULATED)
      dependency_cache_populate(libgpg-error)
    endif()
    set(ASCIICHAT_CACHED_CHILD_CONFIGURE_EARLY ON)
    set(ASCIICHAT_CACHED_LIBRARY_SHARED OFF)
    asciichat_cached_child_library(
      libgpg-error
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libgpg-error"
      "${libgpg-error_SOURCE_DIR}"
      LIBGPG_ERROR_SOURCE_DIR
      gpg-error
      libgpg-error
      gpg-error
      _libgpg_error_child_binary)
    target_include_directories(
      libgpg-error
      INTERFACE "${_libgpg_error_child_binary}/interface")
    target_link_libraries(libgpg-error INTERFACE ws2_32 advapi32)
    set(LIBGPG_ERROR_INCLUDE_DIR "${_libgpg_error_child_binary}/interface"
        PARENT_SCOPE)
  endfunction()

  asciichat_build_libgpg_error_windows()
  message(STATUS "${BoldGreen}✓${ColorReset} libgpg-error (Windows source)")
  return()
endif()

if(
  PLATFORM_IOS OR USE_MUSL OR
  (CMAKE_BUILD_TYPE STREQUAL "Release"
       AND UNIX
       AND NOT APPLE
       AND NOT BUILD_SHARED_LIBS))
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/ExternalDep.cmake")
  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _libgpg_error_script_id)

  asciichat_external_autotools_project(
    libgpg-error
    IMPORTED_TARGET
    libgpg-error
    PASS_ENV_TO_BUILD
    URL
    "${_libgpg_error_url}"
    URL_HASH
    "${_libgpg_error_hash}"
    PREFIX_VAR
    LIBGPG_ERROR_PREFIX
    BUILD_DIR_VAR
    LIBGPG_ERROR_BUILD_DIR
    CACHE_INPUTS
    "${_libgpg_error_script_id}"
    CONFIGURE_ARGS
    --with-pic
    --disable-nls
    --disable-doc
    --disable-tests
    ARCHIVES
    libgpg-error.a
    READY_FILES
    include/gpg-error.h
    bin/gpgrt-config
    lib/pkgconfig/gpg-error.pc)

  set(LIBGPG_ERROR_BUILD_TARGET libgpg-error-build)
  return()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../utils/FindDependency.cmake")

find_dependency_library(
  NAME
  LIBGPG_ERROR
  VCPKG_NAMES
  gpg-error
  libgpg-error
  HEADER
  gpg-error.h
  PKG_CONFIG
  gpg-error
  HOMEBREW_PKG
  libgpg-error
  STATIC_LIB_NAME
  libgpg-error.a
  REQUIRED)

if(TARGET libgpg_error AND NOT TARGET libgpg-error)
  add_library(libgpg-error INTERFACE)
  target_link_libraries(libgpg-error INTERFACE libgpg_error)
endif()
