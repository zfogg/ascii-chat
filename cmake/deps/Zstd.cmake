# =============================================================================
# zstd Compression Library Configuration
# =============================================================================
# Finds and configures zstd compression library using CMake's find_package()
#
# Platform-specific dependency management:
#   - WASM/Emscripten: Built from source with CMake
#   - iOS: Built from source with iOS cross-compilation
#   - musl: Built from source with musl toolchain
#   - Linux/macOS (non-musl): Uses pkg-config for system packages
#   - Windows: Uses vcpkg
#
# Output: the `zstd` interface target.
# =============================================================================

include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)

if(EMSCRIPTEN OR PLATFORM_IOS OR USE_MUSL OR ASCIICHAT_BUILD_DEPS_FROM_SOURCE)
  function(asciichat_build_zstd)
    asciichat_dependency_defaults()
    set(ZSTD_BUILD_SHARED ${BUILD_SHARED_LIBS})
    set(ZSTD_BUILD_STATIC ON)
    if(BUILD_SHARED_LIBS)
      set(ZSTD_BUILD_STATIC OFF)
    endif()
    set(ZSTD_BUILD_PROGRAMS OFF)
    set(ZSTD_BUILD_TESTS OFF)
    if(EMSCRIPTEN)
      set(ZSTD_MULTITHREAD_SUPPORT OFF)
    endif()
    dependency_cache_declare(
      zstd
      BINARY_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/zstd"
      EXCLUDE_FROM_ALL
      URL
      https://github.com/meta/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz
      URL_HASH
      SHA256=eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3
      SOURCE_SUBDIR
      build/cmake
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE)
    fetchcontent_getproperties(zstd)
    if(NOT zstd_POPULATED)
      cmake_policy(PUSH)
      if(POLICY CMP0169)
        cmake_policy(SET CMP0169 OLD)
      endif()
      dependency_cache_populate(zstd)
      cmake_policy(POP)
    endif()
    include(
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
    set(ZSTD_CACHE_SHARED "${BUILD_SHARED_LIBS}")
    if(EMSCRIPTEN)
      set(ZSTD_CACHE_SHARED OFF)
    endif()
    set(ASCIICHAT_CACHED_LIBRARY_SHARED "${ZSTD_CACHE_SHARED}")
    if(ZSTD_CACHE_SHARED)
      set(_target libzstd_shared)
    else()
      set(_target libzstd_static)
    endif()
    asciichat_cached_child_library(
      zstd
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/zstd"
      "${zstd_SOURCE_DIR}"
      ZSTD_SOURCE_DIR
      ${_target}
      ${_target}
      zstd
      _zstd_child_binary)
    unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
    target_include_directories(${_target} INTERFACE "${zstd_SOURCE_DIR}/lib")
    if(WIN32 AND ZSTD_CACHE_SHARED)
      target_compile_definitions(${_target} INTERFACE ZSTD_DLL_IMPORT=1)
    endif()
    if(UNIX AND NOT EMSCRIPTEN)
      find_package(Threads REQUIRED)
      target_link_libraries(${_target} INTERFACE Threads::Threads)
    endif()
    add_library(zstd::libzstd ALIAS ${_target})
    if(NOT TARGET zstd)
      add_library(zstd INTERFACE)
      target_link_libraries(zstd INTERFACE "${_target}")
      target_include_directories(
        zstd
        INTERFACE "$<BUILD_INTERFACE:${zstd_SOURCE_DIR}/lib>")
    endif()
  endfunction()
  asciichat_build_zstd()
  return()
endif()

# macOS Release: Prefer Homebrew's static archive to avoid a runtime dependency
# on the build machine's zstd dylib version.
if(APPLE AND CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT BUILD_SHARED_LIBS)
  include(FindPkgConfig)
  pkg_check_modules(ZSTD_PKG REQUIRED libzstd)
  find_library(
    ZSTD_STATIC_LIBRARY
    NAMES libzstd.a
    PATHS ${ZSTD_PKG_LIBRARY_DIRS} NO_DEFAULT_PATH)
  if(NOT ZSTD_STATIC_LIBRARY)
    message(FATAL_ERROR "Static zstd is required for macOS Release builds")
  endif()
  if(NOT TARGET zstd::libzstd)
    add_library(zstd::libzstd STATIC IMPORTED GLOBAL)
    set_target_properties(
      zstd::libzstd
      PROPERTIES
        IMPORTED_LOCATION "${ZSTD_STATIC_LIBRARY}" INTERFACE_INCLUDE_DIRECTORIES
        "${ZSTD_PKG_INCLUDE_DIRS}")
  endif()
  message(
    STATUS "${BoldGreen}✓${ColorReset} zstd (static): ${ZSTD_STATIC_LIBRARY}")
  return()
endif()

if(WIN32)
  find_path(
    _asciichat_zstd_include
    NAMES zstd.h
    PATHS "${VCPKG_INCLUDE_PATH}"
    REQUIRED)
  set(_zstd_lib_search_paths "${VCPKG_LIB_PATH}")
  if(VCPKG_LIB_SEARCH_PATHS)
    set(_zstd_lib_search_paths ${VCPKG_LIB_SEARCH_PATHS})
  endif()
  find_library(
    _asciichat_zstd_library
    NAMES zstd
    PATHS ${_zstd_lib_search_paths} NO_DEFAULT_PATH
    REQUIRED)
  add_library(zstd-system UNKNOWN IMPORTED GLOBAL)
  set_target_properties(
    zstd-system
    PROPERTIES
      IMPORTED_LOCATION "${_asciichat_zstd_library}"
      INTERFACE_INCLUDE_DIRECTORIES "${_asciichat_zstd_include}")
  add_library(zstd INTERFACE)
  target_link_libraries(zstd INTERFACE zstd-system)
  if(NOT TARGET zstd::libzstd)
    add_library(zstd::libzstd ALIAS zstd)
  endif()
  if(NOT TARGET zstd::zstd)
    add_library(zstd::zstd ALIAS zstd)
  endif()
  message(
    STATUS "${BoldGreen}✓${ColorReset} zstd (vcpkg): ${_asciichat_zstd_library}"
  )
  return()
endif()

# =============================================================================
# Non-musl: Use system package or pkg-config
# =============================================================================

# Try to find zstd via CMake config first, then fall back to pkg-config
find_package(zstd QUIET CONFIG)

if(zstd_FOUND)
  if(NOT TARGET zstd::libzstd)
    if(BUILD_SHARED_LIBS AND TARGET zstd::libzstd_shared)
      add_library(zstd::libzstd INTERFACE IMPORTED GLOBAL)
      target_link_libraries(zstd::libzstd INTERFACE zstd::libzstd_shared)
    elseif(TARGET zstd::libzstd_static)
      add_library(zstd::libzstd INTERFACE IMPORTED GLOBAL)
      target_link_libraries(zstd::libzstd INTERFACE zstd::libzstd_static)
    elseif(TARGET zstd::libzstd_shared)
      add_library(zstd::libzstd INTERFACE IMPORTED GLOBAL)
      target_link_libraries(zstd::libzstd INTERFACE zstd::libzstd_shared)
    endif()
  endif()
  if(NOT TARGET zstd)
    add_library(zstd INTERFACE)
    target_link_libraries(zstd INTERFACE zstd::libzstd)
  endif()
else()
  # Fall back to pkg-config if CMake config not found
  include(FindPkgConfig)
  pkg_check_modules(ZSTD_PKG REQUIRED libzstd)
  pkg_get_variable(_zstd_pkg_libdir libzstd libdir)
  find_library(
    _asciichat_zstd_library
    NAMES zstd
    HINTS
      ${ZSTD_PKG_LIBRARY_DIRS}
      ${_zstd_pkg_libdir}
      /usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}
      /usr/lib/x86_64-linux-gnu
      /usr/lib/aarch64-linux-gnu
      /usr/lib
      /usr/local/lib
    REQUIRED)
  if(NOT TARGET zstd-system)
    add_library(zstd-system UNKNOWN IMPORTED GLOBAL)
    set_target_properties(
      zstd-system
      PROPERTIES
        IMPORTED_LOCATION "${_asciichat_zstd_library}"
        INTERFACE_INCLUDE_DIRECTORIES "${ZSTD_PKG_INCLUDE_DIRS}")
  endif()
  if(NOT TARGET zstd)
    add_library(zstd INTERFACE)
    target_link_libraries(zstd INTERFACE zstd-system)
  endif()
  if(NOT TARGET zstd::libzstd)
    add_library(zstd::libzstd ALIAS zstd)
  endif()
  if(NOT TARGET zstd::zstd)
    add_library(zstd::zstd ALIAS zstd)
  endif()
endif()

message(STATUS "${BoldGreen}✓${ColorReset} zstd found")
