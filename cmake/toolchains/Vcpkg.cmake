# Keep vcpkg's installed packages in ascii-chat's persistent dependency cache.
if(NOT DEPENDENCY_CACHE_ROOT)
  get_filename_component(DEPENDENCY_CACHE_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
  set(DEPENDENCY_CACHE_DIR_NAME ".deps-cache")
  set(DEPENDENCY_CACHE_DEFER_TARGET_CONFIGURATION ON)
  include("${DEPENDENCY_CACHE_SOURCE_DIR}/deps/cmake-utils/DependencyCache.cmake")
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES DEPENDENCY_CACHE_ROOT)
list(REMOVE_DUPLICATES CMAKE_TRY_COMPILE_PLATFORM_VARIABLES)
if(NOT DEFINED ENV{VCPKG_ROOT})
  message(FATAL_ERROR "VCPKG_ROOT must be set to use the ascii-chat vcpkg toolchain")
endif()

# Consume an already restored triplet without invoking installation. If the
# selected triplet is absent, leave manifest installation enabled so vcpkg can
# populate the missing dependency tree.
if(VCPKG_TARGET_TRIPLET)
  set(_asciichat_vcpkg_triplet "${VCPKG_TARGET_TRIPLET}")
elseif(VCPKG_DEFAULT_TRIPLET)
  set(_asciichat_vcpkg_triplet "${VCPKG_DEFAULT_TRIPLET}")
elseif(WIN32)
  if(CMAKE_GENERATOR_PLATFORM MATCHES "^(ARM64|arm64)$" OR CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(ARM64|aarch64)$")
    set(_asciichat_vcpkg_triplet "arm64-windows")
  elseif(CMAKE_GENERATOR_PLATFORM MATCHES "^(ARM|arm)$" OR CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(ARM|arm)$")
    set(_asciichat_vcpkg_triplet "arm-windows")
  elseif(CMAKE_GENERATOR_PLATFORM MATCHES "^(Win32|x86)$" OR CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86|i[3-6]86)$")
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
  CMAKE_HOST_WIN32 AND CMAKE_BUILD_TYPE STREQUAL "Debug" AND
  (NOT DEFINED ASCIICHAT_ENABLE_SANITIZERS OR ASCIICHAT_ENABLE_SANITIZERS) AND NOT _asciichat_vcpkg_compiler STREQUAL
  "cl" AND _asciichat_vcpkg_triplet MATCHES "^(x64|x86|arm64)-windows$")
  string(APPEND _asciichat_vcpkg_triplet "-release")
  set(VCPKG_TARGET_TRIPLET "${_asciichat_vcpkg_triplet}" CACHE STRING "vcpkg target triplet" FORCE)
endif()
set(_asciichat_vcpkg_installed_dir "${DEPENDENCY_CACHE_ROOT}/vcpkg")
if(_asciichat_vcpkg_triplet MATCHES "-windows-release$")
  # A manifest install can remove packages from the previous triplet.
  # Keep the ASan-compatible dependencies separate from the regular Windows
  # cache.
  set(_asciichat_vcpkg_installed_dir "${DEPENDENCY_CACHE_ROOT}/vcpkg-windows-asan")
  # Reuse previously populated caches until they are moved to the new path.
  if(NOT IS_DIRECTORY "${_asciichat_vcpkg_installed_dir}"
     AND IS_DIRECTORY "${DEPENDENCY_CACHE_ROOT}/vcpkg-windows-release")
    set(_asciichat_vcpkg_installed_dir "${DEPENDENCY_CACHE_ROOT}/vcpkg-windows-release")
  endif()
  if(NOT EXISTS "$ENV{VCPKG_ROOT}/triplets/${_asciichat_vcpkg_triplet}.cmake"
     AND NOT EXISTS "$ENV{VCPKG_ROOT}/triplets/community/${_asciichat_vcpkg_triplet}.cmake")
    list(APPEND VCPKG_OVERLAY_TRIPLETS "${CMAKE_CURRENT_LIST_DIR}/../../vcpkg-triplets")
    list(REMOVE_DUPLICATES VCPKG_OVERLAY_TRIPLETS)
  endif()
  set(VCPKG_BUILD_TYPE "release" CACHE STRING "vcpkg dependency configuration to build" FORCE)
elseif(CMAKE_BUILD_TYPE MATCHES "^(Debug|Dev)$")
  set(VCPKG_BUILD_TYPE "debug" CACHE STRING "vcpkg dependency configuration to build" FORCE)
elseif(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
  set(VCPKG_BUILD_TYPE "release" CACHE STRING "vcpkg dependency configuration to build" FORCE)
endif()
set(VCPKG_INSTALLED_DIR "${_asciichat_vcpkg_installed_dir}"
    CACHE PATH "Persistent vcpkg installed dependency tree" FORCE)
message(STATUS "vcpkg: selecting ${VCPKG_BUILD_TYPE} dependencies for ${_asciichat_vcpkg_triplet}")

# Skip vcpkg's manifest install when the restored triplet carries a manifest
# fingerprint stamp matching the current vcpkg.json, configuration, overlay
# ports, triplet definition, and build type. Any missing stamp (including
# partial or legacy caches) or input change leaves manifest installation
# enabled so vcpkg reconciles the triplet and refreshes the stamp.
get_property(_asciichat_in_try_compile GLOBAL PROPERTY IN_TRY_COMPILE)
get_filename_component(_asciichat_vcpkg_source_dir "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(_asciichat_vcpkg_triplet_root "${VCPKG_INSTALLED_DIR}/${_asciichat_vcpkg_triplet}")
set(_asciichat_vcpkg_stamp_file "${_asciichat_vcpkg_triplet_root}/.vcpkg-manifest-stamp")
set(_asciichat_vcpkg_fingerprint "")

if(_asciichat_vcpkg_triplet AND NOT _asciichat_in_try_compile)
  set(_asciichat_vcpkg_fp_inputs "triplet=${_asciichat_vcpkg_triplet}\n" "build_type=${VCPKG_BUILD_TYPE}\n"
      "features=${VCPKG_MANIFEST_FEATURES}\n" "no_default_features=${VCPKG_MANIFEST_NO_DEFAULT_FEATURES}\n")

  foreach(_manifest_file IN ITEMS "vcpkg.json" "vcpkg-configuration.json")
    set(_manifest_path "${_asciichat_vcpkg_source_dir}/${_manifest_file}")
    if(EXISTS "${_manifest_path}")
      file(SHA256 "${_manifest_path}" _manifest_sha)
      list(APPEND _asciichat_vcpkg_fp_inputs "${_manifest_file}=${_manifest_sha}\n")
    endif()
  endforeach()

  set(_asciichat_triplet_search_dirs ${VCPKG_OVERLAY_TRIPLETS})
  if(DEFINED ENV{VCPKG_OVERLAY_TRIPLETS} AND NOT "$ENV{VCPKG_OVERLAY_TRIPLETS}" STREQUAL "")
    list(APPEND _asciichat_triplet_search_dirs "$ENV{VCPKG_OVERLAY_TRIPLETS}")
  endif()
  list(APPEND _asciichat_triplet_search_dirs "$ENV{VCPKG_ROOT}/triplets" "$ENV{VCPKG_ROOT}/triplets/community")
  foreach(_triplet_dir IN LISTS _asciichat_triplet_search_dirs)
    set(_triplet_file "${_triplet_dir}/${_asciichat_vcpkg_triplet}.cmake")
    if(EXISTS "${_triplet_file}")
      file(SHA256 "${_triplet_file}" _triplet_sha)
      list(APPEND _asciichat_vcpkg_fp_inputs "triplet_file=${_asciichat_vcpkg_triplet}.cmake:${_triplet_sha}\n")
      break()
    endif()
  endforeach()

  set(_asciichat_overlay_dir "${_asciichat_vcpkg_source_dir}/vcpkg-overlay")
  if(IS_DIRECTORY "${_asciichat_overlay_dir}")
    file(GLOB_RECURSE _asciichat_overlay_files RELATIVE "${_asciichat_overlay_dir}" "${_asciichat_overlay_dir}/*")
    list(SORT _asciichat_overlay_files)
    foreach(_overlay_rel IN LISTS _asciichat_overlay_files)
      set(_overlay_abs "${_asciichat_overlay_dir}/${_overlay_rel}")
      if(NOT IS_DIRECTORY "${_overlay_abs}")
        file(SHA256 "${_overlay_abs}" _overlay_sha)
        list(APPEND _asciichat_vcpkg_fp_inputs "overlay:${_overlay_rel}=${_overlay_sha}\n")
      endif()
    endforeach()
  endif()

  string(CONCAT _asciichat_vcpkg_fp_payload ${_asciichat_vcpkg_fp_inputs})
  string(SHA256 _asciichat_vcpkg_fingerprint "${_asciichat_vcpkg_fp_payload}")
  string(SUBSTRING "${_asciichat_vcpkg_fingerprint}" 0 12 _asciichat_vcpkg_fp_short)

  # Respect an explicit caller -DVCPKG_MANIFEST_INSTALL=... unless we own the
  # cache entry or ASCIICHAT_VCPKG_REFRESH was requested.
  set(_asciichat_manage_manifest_install FALSE)
  if(ASCIICHAT_VCPKG_REFRESH OR NOT DEFINED VCPKG_MANIFEST_INSTALL OR _ASCIICHAT_VCPKG_MANAGED_MANIFEST_INSTALL)
    set(_asciichat_manage_manifest_install TRUE)
    set(_ASCIICHAT_VCPKG_MANAGED_MANIFEST_INSTALL TRUE
        CACHE INTERNAL "Whether Vcpkg.cmake manages VCPKG_MANIFEST_INSTALL")
  endif()

  get_property(_asciichat_vcpkg_refreshed GLOBAL PROPERTY _ASCIICHAT_VCPKG_REFRESHED)
  set(_asciichat_vcpkg_refresh_needed FALSE)
  if(ASCIICHAT_VCPKG_REFRESH AND NOT _asciichat_vcpkg_refreshed)
    set(_asciichat_vcpkg_refresh_needed TRUE)
  endif()

  if(_asciichat_manage_manifest_install)
    set(_asciichat_vcpkg_stamp_value "")
    if(EXISTS "${_asciichat_vcpkg_stamp_file}")
      file(READ "${_asciichat_vcpkg_stamp_file}" _asciichat_vcpkg_stamp_value)
      string(STRIP "${_asciichat_vcpkg_stamp_value}" _asciichat_vcpkg_stamp_value)
    endif()

    if(NOT _asciichat_vcpkg_refresh_needed AND _asciichat_vcpkg_stamp_value STREQUAL _asciichat_vcpkg_fingerprint)
      message(STATUS "vcpkg: using stamped triplet ${_asciichat_vcpkg_triplet} (${_asciichat_vcpkg_fp_short})")
      set(VCPKG_MANIFEST_INSTALL OFF CACHE BOOL "Skip manifest install when stamped vcpkg triplet matches" FORCE)
    else()
      if(_asciichat_vcpkg_refresh_needed)
        message(STATUS "vcpkg: refreshing triplet ${_asciichat_vcpkg_triplet} (ASCIICHAT_VCPKG_REFRESH=ON)")
      elseif(EXISTS "${_asciichat_vcpkg_stamp_file}")
        message(
          STATUS
            "vcpkg: manifest inputs changed for ${_asciichat_vcpkg_triplet} (${_asciichat_vcpkg_fp_short}); running manifest install"
        )
      elseif(IS_DIRECTORY "${_asciichat_vcpkg_triplet_root}")
        message(
          STATUS "vcpkg: restored triplet ${_asciichat_vcpkg_triplet} has no manifest stamp; running manifest install")
      endif()
      # Clear any stale stamp before installing so a failed or interrupted
      # manifest install can never leave the triplet looking up to date.
      file(REMOVE "${_asciichat_vcpkg_stamp_file}")
      set(VCPKG_MANIFEST_INSTALL ON CACHE BOOL "Install missing or updated vcpkg dependencies" FORCE)
    endif()
  endif()
endif()

include("$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")

if(
  _asciichat_vcpkg_fingerprint AND NOT _asciichat_in_try_compile AND VCPKG_MANIFEST_MODE AND VCPKG_MANIFEST_INSTALL AND
  NOT Z_VCPKG_HAS_FATAL_ERROR AND DEFINED Z_VCPKG_MANIFEST_INSTALL_RESULT AND Z_VCPKG_MANIFEST_INSTALL_RESULT EQUAL "0"
  AND IS_DIRECTORY "${_asciichat_vcpkg_triplet_root}")
  file(WRITE "${_asciichat_vcpkg_stamp_file}" "${_asciichat_vcpkg_fingerprint}\n")
  set_property(GLOBAL PROPERTY _ASCIICHAT_VCPKG_REFRESHED TRUE)
endif()
