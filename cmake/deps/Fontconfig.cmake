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
  set(FONTCONFIG_PREFIX "${DEPENDENCY_CACHE_BUILD_DIR}/fontconfig/install")
  set(_asciichat_fontconfig_include_dirs "${FONTCONFIG_PREFIX}/include")
  file(MAKE_DIRECTORY "${_asciichat_fontconfig_include_dirs}")
  set(_expat_prefix "${ASCIICHAT_EXPAT_PREFIX}")
  set(_fontconfig_cflags
      "-fPIC -I${_expat_prefix}/include -I${ASCIICHAT_FREETYPE_PREFIX}/include/freetype2"
  )
  set(_fontconfig_host)
  set(FONTCACHE_BUILD "")
  if(PLATFORM_IOS)
    set(_fontconfig_cc "${CMAKE_C_COMPILER}")
    string(TOLOWER "${CMAKE_OSX_SYSROOT}" _fontconfig_sysroot)
    if(BUILD_IOS_SIM OR _fontconfig_sysroot MATCHES "iphonesimulator")
      set(_fontconfig_sdk iphonesimulator)
      set(_fontconfig_min_flag -mios-simulator-version-min)
    else()
      set(_fontconfig_sdk iphoneos)
      set(_fontconfig_min_flag -miphoneos-version-min)
    endif()
    execute_process(
      COMMAND xcrun --sdk "${_fontconfig_sdk}" --show-sdk-path
      OUTPUT_VARIABLE _fontconfig_sdk_path OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
    set(_fontconfig_arch "${CMAKE_OSX_ARCHITECTURES}")
    if(NOT _fontconfig_arch)
      set(_fontconfig_arch arm64)
    endif()
    list(LENGTH _fontconfig_arch _fontconfig_arch_count)
    if(NOT _fontconfig_arch_count EQUAL 1)
      message(
        FATAL_ERROR "iOS fontconfig requires one target architecture per cache")
    endif()
    if(CMAKE_OSX_DEPLOYMENT_TARGET)
      set(_fontconfig_min_version "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    else()
      set(_fontconfig_min_version 16.0)
    endif()
    string(
      APPEND _fontconfig_cflags
      " -isysroot ${_fontconfig_sdk_path} -arch ${_fontconfig_arch} ${_fontconfig_min_flag}=${_fontconfig_min_version}"
    )
    if(_fontconfig_arch STREQUAL "arm64")
      set(_fontconfig_host --host=aarch64-apple-darwin)
    else()
      set(_fontconfig_host "--host=${_fontconfig_arch}-apple-darwin")
    endif()
  else()
    set(_fontconfig_host "--host=${MUSL_TARGET}")
    set(_fontconfig_cc "${ASCIICHAT_CLANG_EXECUTABLE}")
    string(APPEND _fontconfig_cflags
           " ${MUSL_KERNEL_CFLAGS} ${ASCIICHAT_MUSL_TARGET_FLAG}")
  endif()
  set(_fontconfig_ldflags
      "-L${_expat_prefix}/lib -L${ASCIICHAT_FREETYPE_PREFIX}/lib")
  if(APPLE AND TARGET freetype)
    # FreeType can use Apple's HVF library, but its installed pkg-config
    # file does not expose that private link requirement to Autotools.
    get_target_property(_fontconfig_freetype_link freetype
                        INTERFACE_LINK_LIBRARIES)
    foreach(_fontconfig_library IN LISTS _fontconfig_freetype_link)
      if(IS_ABSOLUTE "${_fontconfig_library}")
        string(APPEND _fontconfig_ldflags " ${_fontconfig_library}")
      endif()
    endforeach()
  endif()
  if(USE_MUSL)
    # Autoconf puts LDFLAGS before conftest.c. LLD can resolve backward
    # references to musl and compiler-rt even from later static archives.
    string(APPEND _fontconfig_ldflags " -fuse-ld=lld ${MUSL_DEP_LDFLAGS}")
  endif()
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
  set(FONTCACHE_CC "${_fontconfig_cc}")
  set(FONTCACHE_CFLAGS "${_fontconfig_cflags}")
  set(FONTCACHE_LDFLAGS "${_fontconfig_ldflags}")
  set(FONTCACHE_GPERF "${GPERF_EXECUTABLE}")
  set(FONTCACHE_HOST "${_fontconfig_host}")
  set(FONTCACHE_MUSL "${USE_MUSL}")
  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" FONTCACHE_INTEGRATION_ID)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")
  asciichat_cached_child_library(
    fontconfig
    "${CMAKE_CURRENT_LIST_DIR}/fontconfig"
    "${fontconfig_SOURCE_DIR}"
    FONTCONFIG_SOURCE_DIR
    fontconfig-cache
    asciichat-fontconfig-static
    fontconfig
    _fontconfig_child_binary)
  add_dependencies(asciichat-fontconfig-build asciichat-expat-stage
                   asciichat-freetype-stage)
  set_target_properties(
    asciichat-fontconfig-static
    PROPERTIES
      INTERFACE_INCLUDE_DIRECTORIES "${_asciichat_fontconfig_include_dirs}"
      INTERFACE_LINK_LIBRARIES "asciichat-expat;asciichat-freetype")
  add_library(asciichat-fontconfig INTERFACE)
  target_link_libraries(
    asciichat-fontconfig
    INTERFACE asciichat-fontconfig-static)
  set(_asciichat_fontconfig_pkg_LDFLAGS asciichat-fontconfig-static)
  set(_asciichat_fontconfig_link_libraries asciichat-fontconfig-static)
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
        list(APPEND _fontconfig_static_paths asciichat-freetype)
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
    # compression, and zlib libraries on macOS.
    list(APPEND _fontconfig_static_paths bz2 z m)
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
if((UNIX OR APPLE) AND NOT TARGET asciichat-fontconfig)
  add_library(asciichat-fontconfig INTERFACE)
  target_link_libraries(
    asciichat-fontconfig
    INTERFACE ${_asciichat_fontconfig_link_libraries})
  if(_asciichat_fontconfig_include_dirs)
    target_include_directories(
      asciichat-fontconfig
      INTERFACE ${_asciichat_fontconfig_include_dirs})
  endif()
endif()
