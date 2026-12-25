# =============================================================================
# libssh Library Configuration
# =============================================================================
# Finds or builds libssh for OpenSSH private/public key parsing and decryption.
#
# Platform-specific dependency management:
#   - Windows / iOS / musl / Linux static Release: Built from official source
#     tarball via CachedChildLibrary (static, OpenSSL backend)
#   - Linux/macOS (non-musl): Uses pkg-config / Homebrew
#
# Output:
#   - libssh - canonical consumer target
# =============================================================================

include_guard(GLOBAL)

if(TARGET libssh)
  return()
endif()

set(_libssh_version "0.11.4")
set(_libssh_url
    "https://www.libssh.org/files/0.11/libssh-${_libssh_version}.tar.xz")
set(_libssh_hash
    "SHA256=002ac320e3d66c9e100ec6576e3e84aa0c48949efde3bf5b40a2802992297701")

if(
  WIN32
  OR
  PLATFORM_IOS
  OR
  USE_MUSL
  OR
  (CMAKE_BUILD_TYPE STREQUAL "Release" AND UNIX AND NOT APPLE
       AND NOT BUILD_SHARED_LIBS))
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")

  function(asciichat_build_libssh_source)
    asciichat_dependency_defaults()
    dependency_cache_declare(
      libssh
      URL
      "${_libssh_url}"
      URL_HASH
      "${_libssh_hash}"
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE
      EXCLUDE_FROM_ALL)
    fetchcontent_getproperties(libssh)
    if(NOT libssh_POPULATED)
      dependency_cache_populate(libssh)
    endif()
    set(ASCIICHAT_CACHED_LIBRARY_SHARED OFF)
    asciichat_cached_child_library(
      libssh
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libssh"
      "${libssh_SOURCE_DIR}"
      LIBSSH_SOURCE_DIR
      libssh-ready
      libssh
      ssh
      _libssh_child_binary)
    if(TARGET openssl-musl)
      add_dependencies(libssh-build openssl-musl)
    endif()
    file(MAKE_DIRECTORY "${_libssh_child_binary}/interface")
    target_include_directories(
      libssh
      INTERFACE "${_libssh_child_binary}/interface")
    target_compile_definitions(libssh INTERFACE LIBSSH_STATIC=1)
    if(TARGET OpenSSL::Crypto)
      target_link_libraries(libssh INTERFACE OpenSSL::Crypto)
    endif()
    if(WIN32)
      target_link_libraries(libssh INTERFACE ws2_32 iphlpapi advapi32)
    endif()
  endfunction()

  asciichat_build_libssh_source()
  message(
    STATUS "${BoldGreen}✓${ColorReset} libssh (source ${_libssh_version})")
  return()
endif()

include(FindPkgConfig)
pkg_check_modules(LIBSSH_PKG REQUIRED IMPORTED_TARGET libssh)
add_library(libssh INTERFACE)
target_link_libraries(libssh INTERFACE PkgConfig::LIBSSH_PKG)
message(
  STATUS "${BoldGreen}✓${ColorReset} libssh (pkg-config ${LIBSSH_PKG_VERSION})")
