# =============================================================================
# libassuan Library Configuration
# =============================================================================
# Finds or builds libassuan (GnuPG Assuan IPC protocol library).
# Requires LibgpgError.cmake to be included first.
#
# Platform-specific dependency management:
#   - Windows: Built from official source tarball via CachedChildLibrary
#   - iOS / musl / Linux static Release: Built from official source tarball
#   - Linux/macOS (non-musl): Uses pkg-config / Homebrew
#
# Output:
#   - libassuan - canonical consumer target (transitively links libgpg-error)
# =============================================================================

include_guard(GLOBAL)

if(TARGET libassuan)
  return()
endif()

if(NOT TARGET libgpg-error)
  include("${CMAKE_CURRENT_LIST_DIR}/LibgpgError.cmake")
endif()

set(_libassuan_version "3.0.2")
set(_libassuan_url
    "https://gnupg.org/ftp/gcrypt/libassuan/libassuan-${_libassuan_version}.tar.bz2"
)
set(_libassuan_hash
    "SHA256=d2931cdad266e633510f9970e1a2f346055e351bb19f9b78912475b8074c36f6")

if(WIN32)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")

  function(asciichat_build_libassuan_windows)
    asciichat_dependency_defaults()
    dependency_cache_declare(
      libassuan
      URL
      "${_libassuan_url}"
      URL_HASH
      "${_libassuan_hash}"
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE
      EXCLUDE_FROM_ALL)
    fetchcontent_getproperties(libassuan)
    if(NOT libassuan_POPULATED)
      dependency_cache_populate(libassuan)
    endif()
    set(ASCIICHAT_CACHED_CHILD_CONFIGURE_EARLY ON)
    set(ASCIICHAT_CACHED_LIBRARY_SHARED OFF)
    asciichat_cached_child_library(
      libassuan
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libassuan"
      "${libassuan_SOURCE_DIR}"
      LIBASSUAN_SOURCE_DIR
      assuan
      libassuan
      assuan
      _libassuan_child_binary)
    add_dependencies(libassuan-build libgpg-error-build)
    target_include_directories(
      libassuan
      INTERFACE "${_libassuan_child_binary}/interface")
    target_link_libraries(libassuan INTERFACE libgpg-error ws2_32)
  endfunction()

  asciichat_build_libassuan_windows()
  message(STATUS "${BoldGreen}✓${ColorReset} libassuan (Windows source)")
  return()
endif()

if(
  PLATFORM_IOS OR USE_MUSL OR
  (CMAKE_BUILD_TYPE STREQUAL "Release"
       AND UNIX
       AND NOT APPLE
       AND NOT BUILD_SHARED_LIBS))
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/ExternalDep.cmake")
  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _libassuan_script_id)

  set(_libassuan_depends)
  if(LIBGPG_ERROR_BUILD_TARGET)
    set(_libassuan_depends DEPENDS ${LIBGPG_ERROR_BUILD_TARGET})
  elseif(TARGET libgpg-error-build)
    set(_libassuan_depends DEPENDS libgpg-error-build)
  endif()

  set(_libassuan_ios_make_args)
  if(PLATFORM_IOS)
    # Skip tests/doc subdirectories when cross-compiling for iOS.
    set(_libassuan_ios_make_args BUILD_ARGS SUBDIRS=src INSTALL_ARGS install
                                 SUBDIRS=src)
  endif()

  asciichat_external_autotools_project(
    libassuan
    IMPORTED_TARGET
    libassuan
    IMPORTED_LINK_LIBRARIES
    libgpg-error
    PASS_ENV_TO_BUILD
    URL
    "${_libassuan_url}"
    URL_HASH
    "${_libassuan_hash}"
    PREFIX_VAR
    LIBASSUAN_PREFIX
    BUILD_DIR_VAR
    LIBASSUAN_BUILD_DIR
    INCLUDE_DIRS
    "${LIBGPG_ERROR_PREFIX}/include"
    LIB_DIRS
    "${LIBGPG_ERROR_PREFIX}/lib"
    PKG_CONFIG_DIRS
    "${LIBGPG_ERROR_PREFIX}/lib/pkgconfig"
    EXTRA_ENV
    "GPGRT_CONFIG=${LIBGPG_ERROR_PREFIX}/bin/gpgrt-config"
    ${_libassuan_depends}
    CACHE_INPUTS
    "${_libassuan_script_id}"
    "${LIBGPG_ERROR_PREFIX}"
    CONFIGURE_ARGS
    --with-pic
    --disable-doc
    "--with-libgpg-error-prefix=${LIBGPG_ERROR_PREFIX}"
    ${_libassuan_ios_make_args}
    ARCHIVES
    libassuan.a
    READY_FILES
    include/assuan.h)
  return()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../utils/FindDependency.cmake")

find_dependency_library(
  NAME
  LIBASSUAN
  VCPKG_NAMES
  assuan
  libassuan
  HEADER
  assuan.h
  PKG_CONFIG
  libassuan
  HOMEBREW_PKG
  libassuan
  STATIC_LIB_NAME
  libassuan.a
  REQUIRED)

if(TARGET libassuan)
  target_link_libraries(libassuan INTERFACE libgpg-error)
endif()
