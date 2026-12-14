# =============================================================================
# PCRE2 Library Configuration
# =============================================================================
# Finds and configures PCRE2 regular expression library
#
# PCRE2 is used for:
#   - URL validation using production-grade HTTP(S) URL regex
#   - Input validation and pattern matching
#
# Build strategy:
#   - For iOS: Built from source with iOS cross-compilation
#   - For musl: Built from source in MuslDependencies.cmake
#   - For vcpkg: Uses vcpkg-installed PCRE2
#   - Otherwise: Uses system-installed PCRE2 via pkg-config
#
# Prerequisites (must be set before including this file):
#   - PLATFORM_IOS: Whether building for iOS
#   - WIN32, UNIX, APPLE: Platform detection variables
#   - USE_MUSL: Whether using musl libc
#   - CMAKE_BUILD_TYPE: Build type
#   - VCPKG_ROOT, VCPKG_TARGET_TRIPLET: (Windows only) vcpkg configuration
#
# Output:
#   - asciichat-pcre2: canonical INTERFACE target for consumers
# =============================================================================

include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
if(EMSCRIPTEN OR PLATFORM_IOS OR USE_MUSL OR ASCIICHAT_BUILD_DEPS_FROM_SOURCE)
  function(asciichat_build_pcre2)
    asciichat_dependency_defaults()
    set(BUILD_STATIC_LIBS ON)
    if(BUILD_SHARED_LIBS)
      set(BUILD_STATIC_LIBS OFF)
    endif()
    set(PCRE2_BUILD_PCRE2_8 ON)
    set(PCRE2_BUILD_PCRE2_16 OFF)
    set(PCRE2_BUILD_PCRE2_32 OFF)
    set(PCRE2_BUILD_PCRE2GREP OFF)
    set(PCRE2_BUILD_TESTS OFF)
    set(PCRE2_STATIC_PIC ON)
    if(EMSCRIPTEN)
      set(PCRE2_SUPPORT_JIT OFF)
    endif()
    dependency_cache_declare(
      pcre2
      BINARY_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/pcre2"
      EXCLUDE_FROM_ALL
      URL
      https://github.com/PCRE2Project/pcre2/archive/refs/tags/pcre2-10.47.tar.gz
      URL_HASH
      SHA256=409c443549b13b216da40049850a32f3e6c57d4224ab11553ab5a786878a158e
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE)
    # Keep static source builds in a persistent child graph so new parent
    # build directories reuse both the archive and its generated headers.
    if(EMSCRIPTEN OR NOT BUILD_SHARED_LIBS)
      fetchcontent_getproperties(pcre2)
      if(NOT pcre2_POPULATED)
        cmake_policy(PUSH)
        if(POLICY CMP0169)
          cmake_policy(SET CMP0169 OLD)
        endif()
        dependency_cache_populate(pcre2)
        cmake_policy(POP)
      endif()
      include(
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
      asciichat_cached_child_library(
        pcre2
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/pcre2"
        "${pcre2_SOURCE_DIR}"
        PCRE2_SOURCE_DIR
        pcre2-8-static
        pcre2-8-static
        pcre2-8
        _pcre2_child_binary)
      set_target_properties(
        pcre2-8-static
        PROPERTIES INTERFACE_COMPILE_DEFINITIONS PCRE2_STATIC)
      set(pcre2_BINARY_DIR "${_pcre2_child_binary}/upstream")
      file(MAKE_DIRECTORY "${pcre2_BINARY_DIR}/interface")
      # Recast parses application sources before dependency build targets run.
      # Generate the public header at configure time using the same version
      # metadata as upstream, under the child build lock shared by all parents.
      file(LOCK "${_pcre2_child_binary}/.build.lock" GUARD FUNCTION TIMEOUT 1200)
      file(STRINGS "${pcre2_SOURCE_DIR}/configure.ac" _pcre2_version_lines
           LIMIT_COUNT 50)
      foreach(_pcre2_field major minor prerelease date)
        string(TOUPPER "${_pcre2_field}" _pcre2_field_upper)
        unset(PCRE2_${_pcre2_field_upper})
        foreach(_pcre2_line IN LISTS _pcre2_version_lines)
          if(_pcre2_line MATCHES "m4_define\\(pcre2_${_pcre2_field}, *\\[(.*)\\]")
            set(PCRE2_${_pcre2_field_upper} "${CMAKE_MATCH_1}")
            break()
          endif()
        endforeach()
        if(NOT DEFINED PCRE2_${_pcre2_field_upper})
          message(FATAL_ERROR "Unable to read PCRE2 ${_pcre2_field} from configure.ac")
        endif()
      endforeach()
      configure_file("${pcre2_SOURCE_DIR}/src/pcre2.h.in"
                     "${pcre2_BINARY_DIR}/interface/pcre2.h" @ONLY)
    else()
      dependency_cache_makeavailable(pcre2)
    endif()
    if(BUILD_SHARED_LIBS)
      set(_target pcre2-8-shared)
    else()
      set(_target pcre2-8-static)
    endif()
    if(NOT TARGET asciichat-pcre2)
      add_library(asciichat-pcre2 INTERFACE)
      target_link_libraries(asciichat-pcre2 INTERFACE "${_target}")
      target_include_directories(
        asciichat-pcre2
        INTERFACE "${pcre2_BINARY_DIR}/interface")
    endif()
  endfunction()
  asciichat_build_pcre2()
  return()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/../utils/FindDependency.cmake)
if(APPLE AND NOT USE_MUSL)
  if(HOMEBREW_PREFIX
     AND EXISTS "${HOMEBREW_PREFIX}/opt/pcre2/lib/pkgconfig/libpcre2-8.pc")
    set(ENV{PKG_CONFIG_PATH}
        "${HOMEBREW_PREFIX}/opt/pcre2/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
  endif()
endif()

find_dependency_library(
  NAME
  PCRE2
  VCPKG_NAMES
  pcre2-8
  pcre2
  pcre2-8d
  pcre2d
  HEADER
  pcre2.h
  PKG_CONFIG
  libpcre2-8
  HOMEBREW_PKG
  pcre2
  STATIC_LIB_NAME
  libpcre2-8.a
  STATIC_DEFINE
  PCRE2_STATIC
  REQUIRED)
