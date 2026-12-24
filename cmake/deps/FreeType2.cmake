# =============================================================================
# FreeType2 Dependency
# =============================================================================
# Cross-platform configuration for FreeType2 font rasterization
#
# For musl builds: Built from source
# For iOS builds: Built from source with iOS cross-compilation
# For native builds: Uses system package manager unless HVF is required
#
# Contract:
#   - asciichat-freetype: canonical target carrying all usage requirements
# =============================================================================

include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
option(ASCIICHAT_REQUIRE_HVF
       "Build FreeType from source and require Apple HVF support" OFF)
if(ASCIICHAT_REQUIRE_HVF AND NOT APPLE)
  message(FATAL_ERROR "ASCIICHAT_REQUIRE_HVF requires an Apple platform")
endif()
function(asciichat_check_freetype_hvf)
  include(CheckCSourceCompiles)
  set(CMAKE_REQUIRED_INCLUDES ${ARGN})
  # Recheck after package/SDK upgrades without requiring a fresh build tree.
  unset(ASCIICHAT_FREETYPE_HAS_HVF CACHE)
  check_c_source_compiles(
    "#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_CONFIG_OPTIONS_H
#if FREETYPE_MAJOR < 2 || (FREETYPE_MAJOR == 2 && FREETYPE_MINOR < 15)
#error FreeType 2.15 or newer is required
#endif
#ifndef FT_CONFIG_OPTION_HVF
#error FreeType was built without Apple HVF support
#endif
int main(void) { return 0; }"
    ASCIICHAT_FREETYPE_HAS_HVF)
  if(ASCIICHAT_FREETYPE_HAS_HVF)
    message(STATUS "Apple HVF fonts: available with a supported OS at runtime")
  else()
    if(ASCIICHAT_REQUIRE_HVF)
      message(
        FATAL_ERROR
          "This build requires HVF support; use an Apple SDK that provides the HVF headers and library"
      )
    endif()
    message(
      STATUS
        "Apple HVF fonts: unavailable with this FreeType/SDK; standard fonts remain supported"
    )
  endif()
endfunction()

function(asciichat_configure_freetype)

  if(PLATFORM_IOS
     OR USE_MUSL OR ASCIICHAT_BUILD_DEPS_FROM_SOURCE OR ASCIICHAT_REQUIRE_HVF)
    function(asciichat_build_freetype)
      asciichat_dependency_defaults()
      if(BUILD_SHARED_LIBS)
        set(_freetype_linkage shared)
      else()
        set(_freetype_linkage static)
      endif()
      set(_prefix
          "${DEPENDENCY_CACHE_BUILD_DIR}/freetype/install/${_freetype_linkage}")
      set(CMAKE_INSTALL_PREFIX "${_prefix}")
      set(FT_DISABLE_PNG ON)
      set(FT_DISABLE_ZLIB ON)
      set(FT_DISABLE_BZIP2 ON)
      set(FT_DISABLE_HARFBUZZ ON)
      set(FT_DISABLE_BROTLI ON)
      if(APPLE)
        set(FT_DISABLE_HVF OFF)
        set(_freetype_url
            https://github.com/freetype/freetype/archive/refs/tags/VER-2-15-0.tar.gz
        )
        set(_freetype_hash
            87c7f1f8699b91e89f773f7dcfa505b044e1dae67f62a55d4e29c3afdcac4fb8)
      else()
        set(_freetype_url
            https://github.com/freetype/freetype/archive/refs/tags/VER-2-13-2.tar.gz
        )
        set(_freetype_hash
            427201f5d5151670d05c1f5b45bef5dda1f2e7dd971ef54f0feaaa7ffd2ab90c)
      endif()
      set(ZLIB_FOUND FALSE)
      set(BZIP2_FOUND FALSE)
      set(PNG_FOUND FALSE)
      set(HARFBUZZ_FOUND FALSE)
      set(BROTLIDEC_FOUND FALSE)
      dependency_cache_declare(
        freetype
        BINARY_DIR
        "${DEPENDENCY_CACHE_BUILD_DIR}/freetype"
        EXCLUDE_FROM_ALL
        URL
        ${_freetype_url}
        URL_HASH
        SHA256=${_freetype_hash}
        DOWNLOAD_EXTRACT_TIMESTAMP
        TRUE)
      fetchcontent_getproperties(freetype)
      if(NOT freetype_POPULATED)
        dependency_cache_populate(freetype)
      endif()
      include(
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
      # FreeType generates public configuration headers during configure.
      set(ASCIICHAT_CACHED_CHILD_CONFIGURE_EARLY ON)
      set(FREETYPE_CACHE_SHARED "${BUILD_SHARED_LIBS}")
      set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
      asciichat_cached_child_library(
        freetype
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/freetype"
        "${freetype_SOURCE_DIR}"
        FREETYPE_SOURCE_DIR
        freetype
        freetype
        freetype
        _freetype_child_binary)
      unset(ASCIICHAT_CACHED_CHILD_CONFIGURE_EARLY)
      unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
      set(freetype_BINARY_DIR "${_freetype_child_binary}/upstream")
      include("${_freetype_child_binary}/freetype-link-libraries.cmake")
      if(ASCIICHAT_FREETYPE_LINK_LIBRARIES)
        target_link_libraries(
          freetype
          INTERFACE ${ASCIICHAT_FREETYPE_LINK_LIBRARIES})
      endif()
      set(_asciichat_freetype_source "${freetype_SOURCE_DIR}" PARENT_SCOPE)
      set(_asciichat_freetype_binary "${freetype_BINARY_DIR}" PARENT_SCOPE)
      if(APPLE)
        asciichat_check_freetype_hvf("${freetype_BINARY_DIR}/include"
                                     "${freetype_SOURCE_DIR}/include")
      endif()
      # Fontconfig's Autotools build consumes an installation, not CMake
      # targets.
      if(BUILD_SHARED_LIBS)
        add_custom_target(
          asciichat-freetype-stage
          COMMAND
            "${CMAKE_COMMAND}" --install "${freetype_BINARY_DIR}" --prefix
            "${_prefix}"
          DEPENDS freetype
          VERBATIM)
      else()
        add_custom_target(
          asciichat-freetype-stage
          COMMAND
            "${CMAKE_COMMAND}"
            "-DINSTALL_BUILD=${freetype_BINARY_DIR}"
            "-DINSTALL_PREFIX=${_prefix}"
            "-DINPUT_ARCHIVE=$<TARGET_FILE:freetype>"
            "-DSTAGED_ARCHIVE=${_prefix}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}freetype${CMAKE_STATIC_LIBRARY_SUFFIX}"
            "-DSTAGED_HEADER=${_prefix}/include/freetype2/ft2build.h"
            -P
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/StageCachedInstall.cmake"
          DEPENDS freetype
          VERBATIM)
      endif()
      set(ASCIICHAT_FREETYPE_PREFIX "${_prefix}"
          CACHE PATH "Private staged FreeType prefix" FORCE)
    endfunction()
    asciichat_build_freetype()
    if(NOT TARGET asciichat-freetype)
      add_library(asciichat-freetype INTERFACE)
      target_link_libraries(asciichat-freetype INTERFACE freetype)
      target_include_directories(
        asciichat-freetype
        INTERFACE
          "${_asciichat_freetype_binary}/include"
          "${_asciichat_freetype_source}/include")
    endif()
    return()
  endif()

  # Non-musl builds: Use system package manager
  if(UNIX AND NOT APPLE)
    # Linux/BSD: Try pkg-config first, then fall back to CMake FindFreetype
    find_package(PkgConfig QUIET)
    set(_asciichat_freetype_target "")
    if(PkgConfig_FOUND)
      pkg_check_modules(FREETYPE IMPORTED_TARGET freetype2)
      if(FREETYPE_FOUND AND TARGET PkgConfig::FREETYPE)
        set(_asciichat_freetype_target PkgConfig::FREETYPE)
      endif()
    endif()

    # If pkg-config didn't work, try CMake's FindFreetype
    if(NOT _asciichat_freetype_target)
      find_package(Freetype REQUIRED)
      set(_asciichat_freetype_target Freetype::Freetype)
    endif()
    add_library(asciichat-freetype INTERFACE)
    target_link_libraries(
      asciichat-freetype
      INTERFACE "${_asciichat_freetype_target}")
    message(
      STATUS
        "${BoldGreen}✓${ColorReset} FreeType2: ${_asciichat_freetype_target}")

  elseif(APPLE)
    find_package(Freetype REQUIRED)
    # macOS: Try pkg-config first, then fall back to CMake FindFreetype
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(FREETYPE freetype2)
    endif()

    # If pkg-config didn't work, try CMake's FindFreetype
    if(NOT FREETYPE_FOUND)
      find_package(Freetype REQUIRED)
    endif()
    asciichat_check_freetype_hvf(${FREETYPE_INCLUDE_DIRS})

    # Homebrew's dylib is versioned to the installed formula and is not a
    # suitable runtime dependency for a portable Release executable.
    if(CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT BUILD_SHARED_LIBS)
      find_file(
        FREETYPE_STATIC_ARCHIVE
        NAMES libfreetype.a
        PATHS
          "${HOMEBREW_PREFIX}/opt/freetype/lib" /usr/local/opt/freetype/lib
          /opt/homebrew/opt/freetype/lib NO_DEFAULT_PATH)
      if(NOT FREETYPE_STATIC_ARCHIVE)
        message(
          FATAL_ERROR
            "macOS Release requires the static Homebrew FreeType archive (libfreetype.a)"
        )
      endif()
      set(FREETYPE_LIBRARIES "${FREETYPE_STATIC_ARCHIVE}")
      if(NOT PkgConfig_FOUND OR NOT FREETYPE_STATIC_LIBRARIES)
        message(
          FATAL_ERROR
            "macOS static FreeType requires its pkg-config dependency metadata")
      endif()
      # Homebrew can enable optional codecs such as Brotli. Link the static
      # closure advertised by the installed formula rather than a fixed list.
      foreach(_dependency IN LISTS FREETYPE_STATIC_LIBRARIES)
        if(_dependency STREQUAL "freetype")
          continue()
        elseif(_dependency MATCHES "^(bz2|z|m|iconv|hvf)$")
          # Apple system libraries are supplied by the SDK as .tbd stubs,
          # not Homebrew static archives (including FreeType's HVF driver).
          list(APPEND FREETYPE_LIBRARIES "${_dependency}")
        else()
          find_file(
            _freetype_${_dependency}_archive
            NAMES "lib${_dependency}.a"
            PATHS ${FREETYPE_STATIC_LIBRARY_DIRS} NO_DEFAULT_PATH
            REQUIRED)
          list(APPEND FREETYPE_LIBRARIES "${_freetype_${_dependency}_archive}")
        endif()
      endforeach()
    endif()

    add_library(asciichat-freetype INTERFACE)
    target_include_directories(
      asciichat-freetype
      INTERFACE ${FREETYPE_INCLUDE_DIRS})
    if(ASCIICHAT_MACOS_STATIC_SDK)
      target_link_libraries(asciichat-freetype INTERFACE ${FREETYPE_LIBRARIES})
    else()
      target_link_libraries(asciichat-freetype INTERFACE Freetype::Freetype)
    endif()
    message(
      STATUS "${BoldGreen}✓${ColorReset} FreeType2: ${FREETYPE_LIBRARIES}")

  elseif(WIN32)
    # The vcpkg FreeType port may not expose its config through the staged
    # prefix. Discover the archive and headers directly and publish one target.
    find_path(
      _asciichat_freetype_include
      NAMES ft2build.h
      PATHS "${VCPKG_INCLUDE_PATH}"
      REQUIRED)
    find_library(
      _asciichat_freetype_library
      NAMES freetype
      PATHS "${VCPKG_LIB_PATH}"
      REQUIRED)
    if(CMAKE_BUILD_TYPE MATCHES "^(Debug|Dev)$")
      find_library(
        _asciichat_freetype_debug_library
        NAMES freetyped
        PATHS "${VCPKG_LIB_PATH}/../debug/lib" NO_DEFAULT_PATH)
      if(_asciichat_freetype_debug_library)
        # Windows runtime staging uses the Debug port's DLLs in these builds.
        set(_asciichat_freetype_library "${_asciichat_freetype_debug_library}")
      endif()
    endif()
    find_library(
      _asciichat_png_library
      NAMES png16 libpng16
      PATHS "${VCPKG_LIB_PATH}"
      REQUIRED)
    find_library(
      _asciichat_brotli_decode_library
      NAMES brotlidec
      PATHS "${VCPKG_LIB_PATH}"
      REQUIRED)
    find_library(
      _asciichat_brotli_common_library
      NAMES brotlicommon
      PATHS "${VCPKG_LIB_PATH}"
      REQUIRED)
    find_library(
      _asciichat_bzip2_library
      NAMES bz2 bzip2
      PATHS "${VCPKG_LIB_PATH}"
      REQUIRED)
    if(NOT TARGET asciichat-freetype)
      add_library(asciichat-freetype UNKNOWN IMPORTED GLOBAL)
      set_target_properties(
        asciichat-freetype
        PROPERTIES
          IMPORTED_LOCATION "${_asciichat_freetype_library}"
          INTERFACE_INCLUDE_DIRECTORIES "${_asciichat_freetype_include}"
          INTERFACE_LINK_LIBRARIES
          "${_asciichat_png_library};${_asciichat_brotli_decode_library};${_asciichat_brotli_common_library};${_asciichat_bzip2_library}"
      )
    endif()

    message(STATUS "${BoldGreen}✓${ColorReset} FreeType2: vcpkg")

  else()
    message(FATAL_ERROR "Unsupported platform for FreeType2")
  endif()

endfunction()

asciichat_configure_freetype()
