# =============================================================================
# Fontconfig Dependency
# =============================================================================
# Cross-platform configuration for fontconfig font resolution
#
# For iOS: fontconfig is built from source (with expat dependency)
# For musl builds: fontconfig is built from source
# For native builds: Uses system package manager
#
# Outputs (variables set by this file):
#   - _asciichat_fontconfig_pkg_LDFLAGS: Fontconfig libraries to link
#   - _asciichat_fontconfig_include_dirs: Fontconfig include directories
# =============================================================================

if(PLATFORM_IOS AND NOT BUILD_EXECUTABLES)
  return()
endif()
if(EMSCRIPTEN)
  message(STATUS "⚠ Fontconfig not needed for Emscripten web targets")
  return()
endif()
if(PLATFORM_IOS OR USE_MUSL)
  find_program(GPERF_EXECUTABLE NAMES gperf REQUIRED)
  include(${CMAKE_CURRENT_LIST_DIR}/Expat.cmake)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/ExternalDep.cmake")
  set(FONTCONFIG_PREFIX "${DEPENDENCY_CACHE_BUILD_DIR}/fontconfig/install")
  set(_asciichat_fontconfig_include_dirs "${FONTCONFIG_PREFIX}/include")
  file(MAKE_DIRECTORY "${_asciichat_fontconfig_include_dirs}")
  set(_expat_prefix "${ASCIICHAT_EXPAT_PREFIX}")
  set(FONTCACHE_BUILD "")
  set(_fc_extra_ldflags)
  if(APPLE AND TARGET freetype)
    # FreeType can use Apple's HVF library, but its installed pkg-config
    # file does not expose that private link requirement to Autotools.
    get_target_property(_fontconfig_freetype_link freetype
                        INTERFACE_LINK_LIBRARIES)
    foreach(_fontconfig_library IN LISTS _fontconfig_freetype_link)
      if(IS_ABSOLUTE "${_fontconfig_library}")
        list(APPEND _fc_extra_ldflags "${_fontconfig_library}")
      endif()
    endforeach()
  endif()
  set(_fc_ld_arg)
  if(_fc_extra_ldflags)
    set(_fc_ld_arg EXTRA_LDFLAGS ${_fc_extra_ldflags})
  endif()
  asciichat_external_prepare_env(
    _fc_env
    USE_WRAPPER
    SINGLE_ARCH
    INCLUDE_DIRS
    "${_expat_prefix}/include"
    "${ASCIICHAT_FREETYPE_PREFIX}/include/freetype2"
    LIB_DIRS
    "${_expat_prefix}/lib"
    "${ASCIICHAT_FREETYPE_PREFIX}/lib"
    EXTRA_CFLAGS
    -fPIC
    ${_fc_ld_arg})
  dependency_cache_declare(
    fontconfig
    URL
    https://www.freedesktop.org/software/fontconfig/release/fontconfig-2.14.2.tar.gz
    URL_HASH
    SHA256=3ba2dd92158718acec5caaf1a716043b5aa055c27b081d914af3ccb40dce8a55
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE)
  fetchcontent_getproperties(fontconfig)
  if(NOT fontconfig_POPULATED)
    dependency_cache_populate(fontconfig)
  endif()
  if(USE_MUSL)
    find_program(
      FONTCACHE_CC_FOR_BUILD
      NAMES cc gcc clang NO_CMAKE_FIND_ROOT_PATH
      REQUIRED)
    execute_process(
      COMMAND
        "${CMAKE_COMMAND}"
        -E
        env
        "CC_FOR_BUILD=${FONTCACHE_CC_FOR_BUILD}"
        --
        sh
        "${fontconfig_SOURCE_DIR}/config.guess"
      OUTPUT_VARIABLE _fontconfig_build OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
    set(FONTCACHE_BUILD "--build=${_fontconfig_build}")
  endif()
  set(FONTCACHE_PREFIX "${FONTCONFIG_PREFIX}")
  set(FONTCACHE_EXPAT_PREFIX "${_expat_prefix}")
  set(FONTCACHE_FREETYPE_PREFIX "${ASCIICHAT_FREETYPE_PREFIX}")
  set(FONTCACHE_CC "${_fc_env_CC}")
  set(FONTCACHE_CFLAGS "${_fc_env_CFLAGS}")
  set(FONTCACHE_LDFLAGS "${_fc_env_LDFLAGS}")
  set(FONTCACHE_GPERF "${GPERF_EXECUTABLE}")
  set(FONTCACHE_HOST "${_fc_env_HOST}")
  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" FONTCACHE_INTEGRATION_ID)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")
  asciichat_cached_child_library(
    fontconfig
    "${CMAKE_CURRENT_LIST_DIR}/fontconfig"
    "${fontconfig_SOURCE_DIR}"
    FONTCONFIG_SOURCE_DIR
    fontconfig-cache
    fontconfig-static
    fontconfig
    _fontconfig_child_binary)
  add_dependencies(fontconfig-build expat-stage freetype-stage)
  set_target_properties(
    fontconfig-static
    PROPERTIES
      INTERFACE_INCLUDE_DIRECTORIES "${_asciichat_fontconfig_include_dirs}"
      INTERFACE_LINK_LIBRARIES "expat;freetype")
  add_library(fontconfig INTERFACE)
  target_link_libraries(fontconfig INTERFACE fontconfig-static)
  set(_asciichat_fontconfig_pkg_LDFLAGS fontconfig-static)
  set(_asciichat_fontconfig_link_libraries fontconfig-static)
  return()
endif()

# Non-musl builds: Use system package manager
if(UNIX AND NOT APPLE)
  # Linux/BSD: Use system package managers
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(_asciichat_fontconfig_pkg fontconfig REQUIRED)

  # pkg_check_modules already sets _asciichat_fontconfig_pkg_LDFLAGS to proper
  # linker flags
  # (-L/path/to/lib -lfontconfig), so use it as-is
  set(_asciichat_fontconfig_link_libraries ${_asciichat_fontconfig_pkg_LDFLAGS})

  message(
    STATUS
      "${BoldGreen}✓${ColorReset} Fontconfig: ${_asciichat_fontconfig_pkg_LDFLAGS}"
  )

elseif(APPLE)
  # macOS: Use homebrew or macports
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(_asciichat_fontconfig_pkg fontconfig REQUIRED)

  if(CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT BUILD_SHARED_LIBS)
    # Use archives so a release executable does not depend on the
    # developer's Homebrew versions of Fontconfig and its libraries.
    set(_fontconfig_static_paths)
    foreach(_dependency fontconfig expat freetype intl png16)
      if(_dependency STREQUAL "freetype")
        # Share the renderer's selected FreeType, including pinned HVF builds.
        list(APPEND _fontconfig_static_paths freetype)
        continue()
      endif()
      set(_brew_package "${_dependency}")
      if(_dependency STREQUAL "intl")
        set(_brew_package gettext)
      elseif(_dependency STREQUAL "png16")
        set(_brew_package libpng)
      endif()
      find_file(
        _${_dependency}_static_archive
        NAMES "lib${_dependency}.a"
        PATHS
          "${HOMEBREW_PREFIX}/opt/${_brew_package}/lib"
          "/usr/local/opt/${_brew_package}/lib"
          "/opt/homebrew/opt/${_brew_package}/lib" NO_DEFAULT_PATH)
      if(NOT _${_dependency}_static_archive)
        message(
          FATAL_ERROR
            "macOS Release requires the static ${_dependency} archive (lib${_dependency}.a)"
        )
      endif()
      list(APPEND _fontconfig_static_paths "${_${_dependency}_static_archive}")
    endforeach()
    # fontconfig's static pkg-config closure also uses the system math,
    # compression, zlib, and iconv (for libintl) libraries on macOS.
    list(APPEND _fontconfig_static_paths bz2 z m iconv)
    set(_asciichat_fontconfig_link_libraries ${_fontconfig_static_paths})
  else()
    # pkg_check_modules supplies the normal system linker flags.
    set(_asciichat_fontconfig_link_libraries
        ${_asciichat_fontconfig_pkg_LDFLAGS})
  endif()

  message(
    STATUS
      "${BoldGreen}✓${ColorReset} Fontconfig: ${_asciichat_fontconfig_pkg_LDFLAGS}"
  )

elseif(WIN32)
  # Windows: fontconfig is not typically available or needed (Windows uses GDI
  # for fonts)
  # Set empty variables so the build can proceed without fontconfig
  set(_asciichat_fontconfig_link_libraries "")
  set(_asciichat_fontconfig_pkg_LDFLAGS "")
  set(_asciichat_fontconfig_include_dirs "")
  message(
    STATUS "⚠ Fontconfig not needed on Windows (using GDI for font resolution)")

else()
  message(FATAL_ERROR "Unsupported platform for Fontconfig")
endif()

# Keep the dependency target contract identical for system and source-built
# fontconfig. CoreTargets consumes this stable target name on Unix platforms.
if((UNIX OR APPLE) AND NOT TARGET fontconfig)
  add_library(fontconfig INTERFACE)
  target_link_libraries(
    fontconfig
    INTERFACE ${_asciichat_fontconfig_link_libraries})
  if(_asciichat_fontconfig_include_dirs)
    target_include_directories(
      fontconfig
      INTERFACE ${_asciichat_fontconfig_include_dirs})
  endif()
endif()
