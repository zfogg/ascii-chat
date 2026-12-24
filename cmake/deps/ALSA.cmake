# =============================================================================
# ALSA (Advanced Linux Sound Architecture) Dependency
# =============================================================================
# Cross-platform configuration for ALSA sound support
#
# For musl builds: Built from source
# For native builds: Uses system package manager
#
# Output:
#   - asciichat-alsa: canonical interface target
# =============================================================================

# Keep ALSA's Autotools graph and installation in the platform cache.
if(USE_MUSL)
  include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
  set(ALSA_PREFIX "${DEPENDENCY_CACHE_BUILD_DIR}/alsa-lib/install")
  file(MAKE_DIRECTORY "${ALSA_PREFIX}/include")
  dependency_cache_declare(
    alsa-lib
    URL
    https://www.alsa-project.org/files/pub/lib/alsa-lib-1.2.12.tar.bz2
    URL_HASH
    SHA256=4868cd908627279da5a634f468701625be8cc251d84262c7e5b6a218391ad0d2
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE)
  fetchcontent_getproperties(alsa-lib)
  if(NOT alsa-lib_POPULATED)
    dependency_cache_populate(alsa-lib)
  endif()
  string(REPLACE ";" " " _alsa_standard_libraries
         "${CMAKE_C_STANDARD_LIBRARIES}")
  string(REPLACE "\\\"" "" _alsa_standard_libraries
         "${_alsa_standard_libraries}")
  set(ALSACACHE_PREFIX "${ALSA_PREFIX}")
  set(ALSACACHE_CC "${ASCIICHAT_CLANG_EXECUTABLE}")
  set(ALSACACHE_CFLAGS
      "-fPIC -isystem ${MUSL_INCLUDE_DIR} ${MUSL_KERNEL_CFLAGS}")
  if(ALSACACHE_CC MATCHES "clang" OR CMAKE_C_COMPILER_ID MATCHES "Clang")
    string(PREPEND ALSACACHE_CFLAGS "-nostdlibinc ")
    string(APPEND ALSACACHE_CFLAGS " ${ASCIICHAT_MUSL_TARGET_FLAG}")
  endif()
  set(ALSACACHE_LDFLAGS "${CMAKE_EXE_LINKER_FLAGS} ${_alsa_standard_libraries}")
  set(ALSACACHE_HOST "${MUSL_TARGET}")
  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" ALSACACHE_INTEGRATION_ID)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")
  asciichat_cached_child_library(
    alsa-lib
    "${CMAKE_CURRENT_LIST_DIR}/alsa-lib"
    "${alsa-lib_SOURCE_DIR}"
    ALSA_SOURCE_DIR
    alsa-cache
    asciichat-alsa-cached
    asound
    _alsa_child_binary)
  target_include_directories(
    asciichat-alsa-cached
    INTERFACE "${ALSA_PREFIX}/include")
  find_package(Threads REQUIRED)
  target_link_libraries(
    asciichat-alsa-cached
    INTERFACE Threads::Threads ${CMAKE_DL_LIBS} rt m)
  add_custom_target(asciichat-alsa-musl)
  add_dependencies(asciichat-alsa-musl asciichat-alsa-lib-build)
  set(_asciichat_alsa_libraries "${ALSA_PREFIX}/lib/libasound.a")
  set(_asciichat_alsa_include_dirs "${ALSA_PREFIX}/include")
  if(NOT TARGET asciichat-alsa)
    add_library(asciichat-alsa INTERFACE)
    target_link_libraries(asciichat-alsa INTERFACE asciichat-alsa-cached)
  endif()
  return()
endif()

# Non-musl builds: Use system package manager
if(UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
  # Linux/BSD: Use system package managers
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(_asciichat_alsa alsa REQUIRED)

  if(NOT TARGET asciichat-alsa)
    add_library(asciichat-alsa INTERFACE)
    target_link_libraries(asciichat-alsa INTERFACE ${_asciichat_alsa_LDFLAGS})
    target_include_directories(
      asciichat-alsa
      INTERFACE ${_asciichat_alsa_INCLUDE_DIRS})
  endif()

  message(STATUS "${BoldGreen}✓${ColorReset} ALSA: ${_asciichat_alsa_LDFLAGS}")

elseif(APPLE OR EMSCRIPTEN)
  # ALSA is Linux-only and is not used by the browser audio path.
  message(
    STATUS
      "${BoldYellow}⚠${ColorReset} ALSA is Linux-only, skipping for this platform"
  )

elseif(WIN32)
  message(
    STATUS
      "${BoldYellow}⚠${ColorReset} ALSA is Linux/macOS only, skipping for Windows"
  )

else()
  message(FATAL_ERROR "Unsupported platform for ALSA")
endif()
