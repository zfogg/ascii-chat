# Keep vcpkg's installed packages in ascii-chat's persistent dependency cache.
if(NOT DEPENDENCY_CACHE_ROOT)
  get_filename_component(
    DEPENDENCY_CACHE_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../.."
    ABSOLUTE)
  set(DEPENDENCY_CACHE_DIR_NAME ".deps-cache")
  set(DEPENDENCY_CACHE_DEFER_TARGET_CONFIGURATION ON)
  include(
    "${DEPENDENCY_CACHE_SOURCE_DIR}/deps/cmake-utils/DependencyCache.cmake")
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES DEPENDENCY_CACHE_ROOT)
list(REMOVE_DUPLICATES CMAKE_TRY_COMPILE_PLATFORM_VARIABLES)
if(NOT DEFINED ENV{VCPKG_ROOT})
  message(
    FATAL_ERROR "VCPKG_ROOT must be set to use the ascii-chat vcpkg toolchain")
endif()

# Consume an already restored triplet without invoking installation. If the
# selected triplet is absent, leave manifest installation enabled so vcpkg can
# populate the missing dependency tree.
if(VCPKG_TARGET_TRIPLET)
  set(_asciichat_vcpkg_triplet "${VCPKG_TARGET_TRIPLET}")
elseif(VCPKG_DEFAULT_TRIPLET)
  set(_asciichat_vcpkg_triplet "${VCPKG_DEFAULT_TRIPLET}")
elseif(WIN32)
  if(CMAKE_GENERATOR_PLATFORM MATCHES "^(ARM64|arm64)$"
     OR CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$")
    set(_asciichat_vcpkg_triplet "arm64-windows")
  elseif(CMAKE_GENERATOR_PLATFORM MATCHES "^(ARM|arm)$"
         OR CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(ARM|arm)$")
    set(_asciichat_vcpkg_triplet "arm-windows")
  elseif(CMAKE_GENERATOR_PLATFORM MATCHES "^(Win32|x86)$"
         OR CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86|i[3-6]86)$")
    set(_asciichat_vcpkg_triplet "x86-windows")
  elseif(CMAKE_GENERATOR_PLATFORM MATCHES "^(x64|AMD64|amd64)$"
         OR CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$")
    set(_asciichat_vcpkg_triplet "x64-windows")
  endif()
endif()

# Windows Clang ASan uses the release DLL CRT. Select release-only vcpkg
# packages before project() loads the toolchain so dependencies do not
# introduce a second, debug CRT into the instrumented process.
get_filename_component(_asciichat_vcpkg_compiler "${CMAKE_C_COMPILER}" NAME_WE)
if(
  CMAKE_HOST_WIN32
  AND
  CMAKE_BUILD_TYPE
  STREQUAL
  "Debug"
  AND
  (NOT DEFINED ASCIICHAT_ENABLE_SANITIZERS OR ASCIICHAT_ENABLE_SANITIZERS)
  AND
  NOT
  _asciichat_vcpkg_compiler
  STREQUAL
  "cl"
  AND
  _asciichat_vcpkg_triplet
  MATCHES
  "^(x64|x86|arm64)-windows$")
  string(APPEND _asciichat_vcpkg_triplet "-release")
  set(VCPKG_TARGET_TRIPLET "${_asciichat_vcpkg_triplet}"
      CACHE STRING "vcpkg target triplet" FORCE)
endif()
set(_asciichat_vcpkg_installed_dir "${DEPENDENCY_CACHE_ROOT}/vcpkg")
if(_asciichat_vcpkg_triplet MATCHES "-windows-release$")
  # A manifest install can remove packages from the previous triplet.
  # Keep the ASan-compatible dependencies separate from the regular Windows
  # cache.
  set(_asciichat_vcpkg_installed_dir
      "${DEPENDENCY_CACHE_ROOT}/vcpkg-windows-asan")
  # Reuse previously populated caches until they are moved to the new path.
  if(NOT IS_DIRECTORY "${_asciichat_vcpkg_installed_dir}"
     AND IS_DIRECTORY "${DEPENDENCY_CACHE_ROOT}/vcpkg-windows-release")
    set(_asciichat_vcpkg_installed_dir
        "${DEPENDENCY_CACHE_ROOT}/vcpkg-windows-release")
  endif()
  if(
    NOT
    EXISTS
    "$ENV{VCPKG_ROOT}/triplets/${_asciichat_vcpkg_triplet}.cmake"
    AND
    NOT
    EXISTS
    "$ENV{VCPKG_ROOT}/triplets/community/${_asciichat_vcpkg_triplet}.cmake")
    list(APPEND VCPKG_OVERLAY_TRIPLETS
         "${CMAKE_CURRENT_LIST_DIR}/../../vcpkg-triplets")
    list(REMOVE_DUPLICATES VCPKG_OVERLAY_TRIPLETS)
  endif()
  set(VCPKG_BUILD_TYPE "release"
      CACHE STRING "vcpkg dependency configuration to build" FORCE)
elseif(CMAKE_BUILD_TYPE MATCHES "^(Debug|Dev)$")
  set(VCPKG_BUILD_TYPE "debug"
      CACHE STRING "vcpkg dependency configuration to build" FORCE)
elseif(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
  set(VCPKG_BUILD_TYPE "release"
      CACHE STRING "vcpkg dependency configuration to build" FORCE)
endif()
set(VCPKG_INSTALLED_DIR "${_asciichat_vcpkg_installed_dir}"
    CACHE PATH "Persistent vcpkg installed dependency tree" FORCE)
message(
  STATUS
    "vcpkg: selecting ${VCPKG_BUILD_TYPE} dependencies for ${_asciichat_vcpkg_triplet}"
)

# A restored dependency cache can contain a complete triplet without vcpkg's
# global manifest status file.  Disable manifest installation only when the
# selected triplet contains the packages this project actually requires.
# Checking libuv's config file is important: an empty or partially restored
# triplet directory must still be allowed to install missing dependencies.
set(_asciichat_vcpkg_triplet_root
    "${VCPKG_INSTALLED_DIR}/${_asciichat_vcpkg_triplet}")
set(_asciichat_cached_ffmpeg_version "")
set(_asciichat_ffmpeg_version_header
    "${_asciichat_vcpkg_triplet_root}/include/libavutil/ffversion.h")
if(EXISTS "${_asciichat_ffmpeg_version_header}")
  file(
    STRINGS "${_asciichat_ffmpeg_version_header}" _asciichat_ffmpeg_version_line
    REGEX "^#define FFMPEG_VERSION "
  )
  if(_asciichat_ffmpeg_version_line MATCHES "\"n?([0-9]+\\.[0-9]+(\\.[0-9]+)?)")
    set(_asciichat_cached_ffmpeg_version "${CMAKE_MATCH_1}")
  endif()
endif()
if(
  _asciichat_vcpkg_triplet
  AND
  NOT
  ASCIICHAT_VCPKG_REFRESH
  AND
  _asciichat_cached_ffmpeg_version
  VERSION_GREATER_EQUAL
  "7.1.2"
  AND
  EXISTS
  "${_asciichat_vcpkg_triplet_root}"
  AND
  EXISTS
  "${_asciichat_vcpkg_triplet_root}/share/libuv/libuvConfig.cmake"
  AND
  EXISTS
  "${_asciichat_vcpkg_triplet_root}/share/x264/copyright"
  AND
  EXISTS
  "${_asciichat_vcpkg_triplet_root}/share/x265/copyright"
  AND
  (NOT _asciichat_vcpkg_triplet MATCHES "-windows-release$" OR
   EXISTS "${_asciichat_vcpkg_triplet_root}/lib/avcodec.lib"))
  if(
    CMAKE_BUILD_TYPE
    STREQUAL
    "Release"
    AND
    NOT
    BUILD_SHARED_LIBS
    AND
    EXISTS
    "${_asciichat_vcpkg_triplet_root}/lib/avcodec.lib"
    AND
    EXISTS
    "${_asciichat_vcpkg_triplet_root}/lib/avformat.lib"
    AND
    EXISTS
    "${_asciichat_vcpkg_triplet_root}/lib/avutil.lib")
    message(
      STATUS
        "vcpkg: using complete cached static triplet ${_asciichat_vcpkg_triplet}"
    )
  else()
    message(STATUS "vcpkg: using restored triplet ${_asciichat_vcpkg_triplet}")
  endif()
  set(VCPKG_MANIFEST_INSTALL OFF
      CACHE
        BOOL "Do not install an existing vcpkg triplet during CMake configure"
        FORCE)
elseif(_asciichat_vcpkg_triplet OR ASCIICHAT_VCPKG_REFRESH)
  set(VCPKG_MANIFEST_INSTALL ON
      CACHE
        BOOL "Install incomplete or explicitly refreshed vcpkg dependencies"
        FORCE)
endif()

include("$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
