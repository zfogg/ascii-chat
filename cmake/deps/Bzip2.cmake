# =============================================================================
# bzip2 Compression Library Configuration
# =============================================================================
# Finds and configures bzip2 compression library (needed by freetype subproject)
#
# Platform-specific dependency management:
#   - musl: Built from source in this file with USE_MUSL check
#   - Linux/macOS (non-musl): Uses pkg-config for system packages
#   - Windows: Uses vcpkg
#
# Output:
#   - asciichat-bzip2 / asciichat::bzip2 - canonical consumer targets
# =============================================================================

# Source builds use a standalone child graph so object files stay in build/.
if(PLATFORM_IOS OR USE_MUSL)
  include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
  function(asciichat_build_bzip2)
    asciichat_dependency_defaults()
    dependency_cache_declare(
      bzip2
      URL
      https://www.sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz
      URL_HASH
      SHA256=ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE)
    fetchcontent_getproperties(bzip2)
    if(NOT bzip2_POPULATED)
      dependency_cache_populate(bzip2)
    endif()
    include(
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
    asciichat_cached_child_library(
      bzip2
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/bzip2"
      "${bzip2_SOURCE_DIR}"
      BZIP2_SOURCE_DIR
      bzip2
      asciichat-bzip2-cached
      bz2
      _bzip2_child_binary)
    target_include_directories(
      asciichat-bzip2-cached
      INTERFACE "${bzip2_SOURCE_DIR}")
    get_target_property(_bzip2_archive asciichat-bzip2-cached IMPORTED_LOCATION)
    set(BZIP2_LIBRARY "${_bzip2_archive}" PARENT_SCOPE)
    set(BZIP2_LIBRARIES "${_bzip2_archive}" PARENT_SCOPE)
    set(BZIP2_INCLUDE_DIR "${bzip2_SOURCE_DIR}" PARENT_SCOPE)
    set(BZIP2_INCLUDE_DIRS "${bzip2_SOURCE_DIR}" PARENT_SCOPE)
    set(BZIP2_FOUND TRUE PARENT_SCOPE)
  endfunction()
  asciichat_build_bzip2()
  if(NOT TARGET BZip2::BZip2)
    add_library(BZip2::BZip2 ALIAS asciichat-bzip2-cached)
  endif()
  if(NOT TARGET asciichat-bzip2)
    add_library(asciichat-bzip2 INTERFACE)
    target_link_libraries(asciichat-bzip2 INTERFACE BZip2::BZip2)
  endif()
  if(NOT TARGET asciichat::bzip2)
    add_library(asciichat::bzip2 ALIAS asciichat-bzip2)
  endif()
  return()
endif()

# =============================================================================
# Non-musl: Use system package or pkg-config
# =============================================================================

# Windows vcpkg provides the authoritative static package.  Use CMake's
# module finder against that staged triplet; Strawberry Perl's pkg-config is
# not a usable fallback on the Windows runners.
if(WIN32)
  set(_asciichat_bzip2_vcpkg_root
      "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
  if(NOT EXISTS "${_asciichat_bzip2_vcpkg_root}")
    set(_asciichat_bzip2_vcpkg_root
        "${_VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
  endif()
  if(NOT EXISTS "${_asciichat_bzip2_vcpkg_root}/include/bzlib.h")
    message(
      FATAL_ERROR
        "Windows BZip2 vcpkg triplet is missing bzlib.h: ${_asciichat_bzip2_vcpkg_root}"
    )
  endif()
  list(PREPEND CMAKE_PREFIX_PATH "${_asciichat_bzip2_vcpkg_root}")
  find_package(BZip2 MODULE REQUIRED)
  if(NOT TARGET BZip2::BZip2)
    message(FATAL_ERROR "Windows BZip2 module did not provide BZip2::BZip2")
  endif()
  string(FIND "${BZIP2_INCLUDE_DIR}" "${_asciichat_bzip2_vcpkg_root}"
         _asciichat_bzip2_include_match)
  if(_asciichat_bzip2_include_match LESS 0)
    message(
      FATAL_ERROR
        "Windows BZip2 resolved outside the staged vcpkg triplet: ${BZIP2_INCLUDE_DIR}"
    )
  endif()
else()
  # Debian and Ubuntu ship headers and the library without a bzip2.pc file.
  # Prefer CMake's module finder after an upstream config package.
  find_package(BZip2 QUIET CONFIG)
  if(NOT TARGET BZip2::BZip2)
    find_package(BZip2 QUIET MODULE)
  endif()
  # Clang's compiler ABI probe does not always populate the Debian multiarch
  # suffix. Ask the host packaging tools when the normal search missed it.
  if(NOT TARGET BZip2::BZip2
     AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
    find_program(_dpkg_architecture dpkg-architecture)
    if(_dpkg_architecture)
      execute_process(
        COMMAND "${_dpkg_architecture}" -qDEB_HOST_MULTIARCH
        OUTPUT_VARIABLE _bzip2_arch OUTPUT_STRIP_TRAILING_WHITESPACE)
      find_library(
        BZIP2_LIBRARY_RELEASE
        NAMES bz2
        HINTS "/usr/lib/${_bzip2_arch}")
      find_path(BZIP2_INCLUDE_DIR bzlib.h HINTS /usr/include)
      if(BZIP2_LIBRARY_RELEASE AND BZIP2_INCLUDE_DIR)
        find_package(BZip2 REQUIRED MODULE)
      endif()
    endif()
  endif()

  if(NOT TARGET BZip2::BZip2)
    # Bypass package redirects installed by dependency subprojects.
    include("${CMAKE_ROOT}/Modules/FindBZip2.cmake")
  endif()

  if(NOT TARGET BZip2::BZip2)
    include(FindPkgConfig)
    pkg_check_modules(_asciichat_bzip2 REQUIRED IMPORTED_TARGET bzip2)
    add_library(BZip2::BZip2 INTERFACE IMPORTED)
    target_link_libraries(BZip2::BZip2 INTERFACE PkgConfig::_asciichat_bzip2)
  endif()

endif()

# Some distro BZip2 config files report success without publishing the
# conventional target.  Normalize both discovery paths to one target.
if(NOT TARGET asciichat-bzip2)
  add_library(asciichat-bzip2 INTERFACE)
  target_link_libraries(asciichat-bzip2 INTERFACE BZip2::BZip2)
endif()
if(NOT TARGET asciichat::bzip2)
  add_library(asciichat::bzip2 ALIAS asciichat-bzip2)
endif()

message(STATUS "${BoldGreen}✓${ColorReset} bzip2 found")
