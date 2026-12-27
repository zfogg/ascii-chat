#
# OpenSSL dependency configuration
# Provides: OpenSSL::Crypto, OpenSSL::SSL, openssl-build (source builds)
#

include("${CMAKE_CURRENT_LIST_DIR}/../utils/ExternalDep.cmake")
include(CheckSymbolExists)
include(CMakePushCheckState)

set(ASCIICHAT_OPENSSL_RUNTIME_DIR ""
    CACHE INTERNAL "Runtime directory for selected shared OpenSSL" FORCE)
set(ASCIICHAT_OPENSSL_BUILD_REQUIRED FALSE
    CACHE
      INTERNAL "Whether OpenSSL must be built at build time before probes" FORCE
)
set(ASCIICHAT_OPENSSL_SOURCE_VERSION "4.1.1")
set(ASCIICHAT_OPENSSL_SOURCE_SHA256
    "cb6a1080edd2f71fd0cf785d57df479fe67998aa166151f407cb50e50db8fc62")
set(ASCIICHAT_OPENSSL_BUILD_JOBS 4
    CACHE STRING "Parallel jobs for source-built OpenSSL")
if(NOT ASCIICHAT_OPENSSL_BUILD_JOBS MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "ASCIICHAT_OPENSSL_BUILD_JOBS must be a positive integer")
endif()
option(ASCIICHAT_USE_SYSTEM_OPENSSL
       "Prefer a compatible system OpenSSL over building it from source" ON)

function(asciichat_openssl_has_quic_tls_api out_var)
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_INCLUDES "${OPENSSL_INCLUDE_DIR}")
  if(OPENSSL_SSL_LIBRARY)
    set(CMAKE_REQUIRED_LIBRARIES
        "${OPENSSL_SSL_LIBRARY};${OPENSSL_CRYPTO_LIBRARY}")
  endif()
  unset(ASCIICHAT_SYSTEM_OPENSSL_QUIC_TLS_API CACHE)
  check_symbol_exists(SSL_set_quic_tls_cbs "openssl/ssl.h"
                      ASCIICHAT_SYSTEM_OPENSSL_QUIC_TLS_API)
  cmake_pop_check_state()
  set(${out_var} "${ASCIICHAT_SYSTEM_OPENSSL_QUIC_TLS_API}" PARENT_SCOPE)
endfunction()

# Clear stale cached OpenSSL paths so system/source discovery can recover.
foreach(_var OPENSSL_ROOT_DIR OPENSSL_INCLUDE_DIR OPENSSL_CRYPTO_LIBRARY
        OPENSSL_SSL_LIBRARY)
  if(DEFINED ${_var} AND NOT EXISTS "${${_var}}")
    unset(${_var} CACHE)
    unset(${_var})
  endif()
endforeach()
unset(_var)

# =============================================================================
# System OpenSSL discovery (when compatible with ngtcp2 QUIC TLS API)
# =============================================================================
if(ASCIICHAT_USE_SYSTEM_OPENSSL
   AND NOT PLATFORM_IOS AND NOT USE_MUSL AND NOT WIN32 AND NOT EMSCRIPTEN)
  # Prefer the newest locally installed /usr/local/openssl-* before distro
  # pkg-config directories.
  file(GLOB _local_pc_dirs LIST_DIRECTORIES true
       "/usr/local/openssl-*/lib*/pkgconfig")
  list(SORT _local_pc_dirs COMPARE NATURAL ORDER DESCENDING)
  foreach(_pc_dir IN LISTS _local_pc_dirs)
    if(EXISTS "${_pc_dir}/openssl.pc")
      if(DEFINED ENV{PKG_CONFIG_PATH}
         AND NOT "$ENV{PKG_CONFIG_PATH}" STREQUAL "")
        set(ENV{PKG_CONFIG_PATH} "${_pc_dir}:$ENV{PKG_CONFIG_PATH}")
      else()
        set(ENV{PKG_CONFIG_PATH} "${_pc_dir}")
      endif()
      break()
    endif()
  endforeach()
  unset(_pc_dir)
  unset(_local_pc_dirs)

  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(ASCIICHAT_SYSTEM_OPENSSL QUIET openssl>=3.6)
  endif()

  # System mode must not inherit paths to a previous source-built OpenSSL.
  unset(OPENSSL_ROOT_DIR CACHE)
  unset(OPENSSL_INCLUDE_DIR CACHE)
  unset(OPENSSL_CRYPTO_LIBRARY CACHE)
  unset(OPENSSL_SSL_LIBRARY CACHE)
  if(ASCIICHAT_SYSTEM_OPENSSL_FOUND)
    unset(ASCIICHAT_SYSTEM_OPENSSL_SSL_LIBRARY CACHE)
    unset(ASCIICHAT_SYSTEM_OPENSSL_CRYPTO_LIBRARY CACHE)
    if(ASCIICHAT_MACOS_STATIC_SDK)
      find_library(
        ASCIICHAT_SYSTEM_OPENSSL_SSL_LIBRARY
        NAMES libssl.a
        PATHS ${ASCIICHAT_SYSTEM_OPENSSL_LIBRARY_DIRS} NO_DEFAULT_PATH
        REQUIRED)
      find_library(
        ASCIICHAT_SYSTEM_OPENSSL_CRYPTO_LIBRARY
        NAMES libcrypto.a
        PATHS ${ASCIICHAT_SYSTEM_OPENSSL_LIBRARY_DIRS} NO_DEFAULT_PATH
        REQUIRED)
    elseif(EXISTS "${ASCIICHAT_SYSTEM_OPENSSL_LIBDIR}/libssl.so")
      set(ASCIICHAT_SYSTEM_OPENSSL_SSL_LIBRARY
          "${ASCIICHAT_SYSTEM_OPENSSL_LIBDIR}/libssl.so")
      set(ASCIICHAT_SYSTEM_OPENSSL_CRYPTO_LIBRARY
          "${ASCIICHAT_SYSTEM_OPENSSL_LIBDIR}/libcrypto.so")
    else()
      find_file(
        ASCIICHAT_SYSTEM_OPENSSL_SSL_LIBRARY
        NAMES libssl.so libssl.dylib libssl.dll.a
        HINTS ${ASCIICHAT_SYSTEM_OPENSSL_LIBRARY_DIRS}
        REQUIRED)
      find_file(
        ASCIICHAT_SYSTEM_OPENSSL_CRYPTO_LIBRARY
        NAMES libcrypto.so libcrypto.dylib libcrypto.dll.a
        HINTS ${ASCIICHAT_SYSTEM_OPENSSL_LIBRARY_DIRS}
        REQUIRED)
    endif()
    set(OPENSSL_INCLUDE_DIR "${ASCIICHAT_SYSTEM_OPENSSL_INCLUDE_DIRS}"
        CACHE
          PATH "OpenSSL include directory discovered through pkg-config" FORCE)
    set(OPENSSL_SSL_LIBRARY "${ASCIICHAT_SYSTEM_OPENSSL_SSL_LIBRARY}"
        CACHE FILEPATH "OpenSSL SSL library discovered through pkg-config" FORCE
    )
    set(OPENSSL_CRYPTO_LIBRARY "${ASCIICHAT_SYSTEM_OPENSSL_CRYPTO_LIBRARY}"
        CACHE
          FILEPATH "OpenSSL Crypto library discovered through pkg-config" FORCE)
    if(NOT TARGET OpenSSL::Crypto)
      add_library(OpenSSL::Crypto UNKNOWN IMPORTED GLOBAL)
      set_target_properties(
        OpenSSL::Crypto
        PROPERTIES
          IMPORTED_LOCATION "${OPENSSL_CRYPTO_LIBRARY}"
          INTERFACE_INCLUDE_DIRECTORIES "${OPENSSL_INCLUDE_DIR}")
    endif()
    if(NOT TARGET OpenSSL::SSL)
      add_library(OpenSSL::SSL UNKNOWN IMPORTED GLOBAL)
      set_target_properties(
        OpenSSL::SSL
        PROPERTIES
          IMPORTED_LOCATION "${OPENSSL_SSL_LIBRARY}"
          INTERFACE_INCLUDE_DIRECTORIES "${OPENSSL_INCLUDE_DIR}"
          INTERFACE_LINK_LIBRARIES OpenSSL::Crypto)
    endif()
    set(OPENSSL_VERSION "${ASCIICHAT_SYSTEM_OPENSSL_VERSION}")
    asciichat_openssl_has_quic_tls_api(_quic_ok)
    if(_quic_ok)
      set(OPENSSL_FOUND TRUE)
      message(STATUS "Using system OpenSSL ${OPENSSL_VERSION} (pkg-config)")
      return()
    endif()
    message(
      FATAL_ERROR
        "System OpenSSL ${OPENSSL_VERSION} lacks SSL_set_quic_tls_cbs. "
        "Upgrade the system OpenSSL to 3.6.0 or newer before configuring ascii-chat."
    )
  endif()
  if(ASCIICHAT_MACOS_STATIC_SDK)
    set(OPENSSL_USE_STATIC_LIBS TRUE)
  endif()
  # Systems without openssl.pc can still provide a compatible library.
  find_package(OpenSSL 3.6 QUIET COMPONENTS SSL Crypto)
  if(OpenSSL_FOUND)
    asciichat_openssl_has_quic_tls_api(_quic_ok)
    if(NOT _quic_ok)
      message(
        FATAL_ERROR
          "System OpenSSL ${OPENSSL_VERSION} lacks SSL_set_quic_tls_cbs.")
    endif()
    message(STATUS "Using system OpenSSL ${OPENSSL_VERSION} (CMake discovery)")
    return()
  endif()
  message(
    STATUS
      "System OpenSSL 3.6 or newer was not found. Using the pinned source build."
  )
endif()

if(TARGET OpenSSL::Crypto)
  message(STATUS "  ${BoldBlue}OpenSSL${ColorReset} already configured")
  return()
endif()

# =============================================================================
# Source-build helpers
# =============================================================================
function(_asciichat_openssl_fetch_source source_dir version sha256)
  if(EXISTS "${source_dir}/Configure")
    return()
  endif()
  set(_src_root "${DEPENDENCY_CACHE_SRC_DIR}/openssl")
  set(_tarball "${_src_root}/.downloads/openssl-${version}.tar.gz")
  file(MAKE_DIRECTORY "${_src_root}/.downloads")
  file(LOCK "${_src_root}/.source.lock" GUARD FUNCTION TIMEOUT 1200)
  if(EXISTS "${source_dir}/Configure")
    return()
  endif()
  if(NOT EXISTS "${_tarball}")
    message(STATUS "  Downloading OpenSSL ${version}...")
    file(
      DOWNLOAD
      "https://www.openssl.org/source/openssl-${version}.tar.gz"
      "${_tarball}"
      EXPECTED_HASH
      "SHA256=${sha256}"
      STATUS
      _dl_status
      SHOW_PROGRESS)
    list(GET _dl_status 0 _dl_code)
    if(NOT _dl_code EQUAL 0)
      file(REMOVE "${_tarball}")
      list(GET _dl_status 1 _dl_err)
      message(FATAL_ERROR "Failed to download OpenSSL ${version}: ${_dl_err}")
    endif()
  endif()
  message(STATUS "  Extracting OpenSSL ${version}...")
  set(_extract_tmp "${_src_root}/.extract-${version}")
  file(REMOVE_RECURSE "${_extract_tmp}" "${source_dir}")
  get_filename_component(_source_parent "${source_dir}" DIRECTORY)
  file(MAKE_DIRECTORY "${_extract_tmp}" "${_source_parent}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar xzf "${_tarball}"
    WORKING_DIRECTORY "${_extract_tmp}"
    RESULT_VARIABLE _extract_res)
  if(NOT _extract_res EQUAL 0)
    file(REMOVE_RECURSE "${_extract_tmp}")
    message(FATAL_ERROR "Failed to extract OpenSSL ${version} tarball")
  endif()
  file(RENAME "${_extract_tmp}/openssl-${version}" "${source_dir}")
  file(REMOVE_RECURSE "${_extract_tmp}")
endfunction()

function(
  _asciichat_openssl_check_cache
  lock_file
  stamp_file
  signature
  work_dir
  install_root
  expected_ssl
  expected_crypto
  out_cached)
  get_filename_component(_lock_dir "${lock_file}" DIRECTORY)
  file(MAKE_DIRECTORY "${_lock_dir}")
  file(LOCK "${lock_file}" GUARD FUNCTION TIMEOUT 1200 RESULT_VARIABLE _res)
  if(NOT _res STREQUAL "0")
    message(FATAL_ERROR "Cannot lock OpenSSL build cache: ${_res}")
  endif()
  set(_sig_match FALSE)
  if(EXISTS "${stamp_file}")
    file(READ "${stamp_file}" _cached_sig)
    string(STRIP "${_cached_sig}" _cached_sig)
    if("${_cached_sig}" STREQUAL "${signature}")
      set(_sig_match TRUE)
    else()
      message(STATUS "  OpenSSL configuration changed; forcing clean rebuild")
    endif()
  endif()
  if(NOT _sig_match)
    file(REMOVE_RECURSE "${work_dir}" "${install_root}")
    set(${out_cached} FALSE PARENT_SCOPE)
  elseif(EXISTS "${expected_ssl}" AND EXISTS "${expected_crypto}")
    set(${out_cached} TRUE PARENT_SCOPE)
  else()
    set(${out_cached} FALSE PARENT_SCOPE)
  endif()
endfunction()

# =============================================================================
# Unified source build (iOS, musl, native Linux/macOS, Emscripten)
# =============================================================================
if(
  PLATFORM_IOS OR USE_MUSL OR
  (NOT WIN32
       AND CMAKE_BUILD_TYPE MATCHES "^(Debug|Dev|Release|RelWithDebInfo)$"))
  set(OPENSSL_VERSION "${ASCIICHAT_OPENSSL_SOURCE_VERSION}")
  set(OPENSSL_SOURCE_DIR
      "${DEPENDENCY_CACHE_SRC_DIR}/openssl/${OPENSSL_VERSION}/pristine")
  set(OPENSSL_LIBDIR "lib")
  set(OPENSSL_BUILD_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/openssl")
  set(OPENSSL_BUILD_SHARED OFF)
  set(_openssl_defer_build FALSE)
  set(OPENSSL_CC "${CMAKE_C_COMPILER}")
  set(OPENSSL_CFLAGS "")
  set(OPENSSL_LDFLAGS "")
  set(OPENSSL_AR "")
  set(OPENSSL_RANLIB "")
  set(OPENSSL_INSTALL_ARGS)

  # Default target architecture (APPLE/iOS override below).
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    set(OPENSSL_TARGET "linux-aarch64")
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
    set(OPENSSL_TARGET "linux-x86_64")
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "i386|i686")
    set(OPENSSL_TARGET "linux-x86")
  else()
    set(OPENSSL_TARGET "linux-generic64")
  endif()

  if(PLATFORM_IOS)
    set(_openssl_label "iOS")
    asciichat_ios_prepare_env(_ios)
    message(STATUS "  iOS SDK path: ${_ios_SDK_PATH}")
    if(_ios_ARCH STREQUAL "x86_64")
      set(OPENSSL_TARGET "darwin64-x86_64-cc")
    else()
      set(OPENSSL_TARGET "darwin64-arm64-cc")
    endif()
    set(OPENSSL_BUILD_DIR
        "${DEPENDENCY_CACHE_BUILD_DIR}/openssl/${_ios_VARIANT}")
    set(OPENSSL_CFLAGS "${_ios_FLAGS} -fPIC")
    set(OPENSSL_LDFLAGS "${_ios_FLAGS} -fPIC")
    set(_openssl_extra_args no-shared no-tests)
    set(_openssl_platform_sig
        "ios|${_ios_VARIANT}|${_ios_SDK_PATH}|${_ios_ARCHES}|${_ios_MIN_VERSION}"
    )
  elseif(USE_MUSL)
    set(_openssl_label "musl")
    set(_openssl_defer_build TRUE)
    asciichat_external_prepare_env(
      _env CACHE_INPUTS "target=${OPENSSL_TARGET}" "version=${OPENSSL_VERSION}"
      "musl-static-quic-v3")
    set(OPENSSL_CC "${_env_CC}")
    set(OPENSSL_CFLAGS "${_env_CFLAGS}")
    set(OPENSSL_LDFLAGS "${_env_LDFLAGS}")
    set(OPENSSL_AR "${_env_AR}")
    set(OPENSSL_RANLIB "${_env_RANLIB}")
    # Disable shared modules, apps, zlib, and async so static musl builds stay
    # self-contained without host glibc or ZLIB::ZLIB dependencies.
    set(_openssl_extra_args
        no-shared
        no-module
        no-apps
        enable-quic
        no-zlib
        no-async
        no-tests
        no-ui-console
        -fPIC)
    set(_openssl_platform_sig "musl|${_env_CACHE_KEY}")
  else()
    set(_openssl_label "native")
    set(_no_asm OFF)
    if(EMSCRIPTEN)
      set(_no_asm ON)
    endif()
    if(NOT BUILD_SHARED_LIBS
       AND CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
      set(OPENSSL_BUILD_SHARED OFF)
    else()
      set(OPENSSL_BUILD_SHARED ON)
    endif()
    if(EMSCRIPTEN OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
      set(OPENSSL_BUILD_SHARED OFF)
    endif()
    if(APPLE)
      if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
        set(OPENSSL_TARGET "darwin64-arm64-cc")
      else()
        set(OPENSSL_TARGET "darwin64-x86_64-cc")
      endif()
      set(_no_asm ON)
    endif()
    set(_openssl_extra_args --openssldir=/etc/ssl no-tests -fPIC)
    if(_no_asm)
      list(APPEND _openssl_extra_args no-asm)
    endif()
    if(EMSCRIPTEN OR CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
      list(APPEND _openssl_extra_args no-afalgeng)
    endif()
    if(OPENSSL_BUILD_SHARED)
      list(APPEND _openssl_extra_args shared)
    else()
      list(APPEND _openssl_extra_args no-shared)
    endif()
    set(_openssl_platform_sig
        "native|${CMAKE_SYSTEM_NAME}|${CMAKE_SYSTEM_PROCESSOR}|no_asm=${_no_asm}"
    )
  endif()

  set(OPENSSL_WORK_DIR "${OPENSSL_BUILD_DIR}/build/${OPENSSL_VERSION}")
  set(OPENSSL_INSTALL_ROOT "${OPENSSL_BUILD_DIR}/install/${OPENSSL_VERSION}")
  set(OPENSSL_PREFIX "${OPENSSL_INSTALL_ROOT}")
  set(OPENSSL_CONFIGURE_PREFIX "${OPENSSL_PREFIX}")
  if(NOT PLATFORM_IOS AND NOT USE_MUSL AND NOT OPENSSL_BUILD_SHARED)
    # Stage the conventional prefix under the dependency cache using DESTDIR.
    set(OPENSSL_CONFIGURE_PREFIX "/usr/local")
    set(OPENSSL_PREFIX "${OPENSSL_INSTALL_ROOT}/usr/local")
    set(OPENSSL_INSTALL_ARGS "DESTDIR=${OPENSSL_INSTALL_ROOT}")
  endif()

  set(OPENSSL_CONFIGURE_ARGS
      "${OPENSSL_TARGET}" "--prefix=${OPENSSL_CONFIGURE_PREFIX}" --libdir=lib
      ${_openssl_extra_args})

  if(OPENSSL_BUILD_SHARED)
    set(_lib_suffix "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    set(_imported_type SHARED)
  else()
    set(_lib_suffix ".a")
    set(_imported_type STATIC)
  endif()
  set(OPENSSL_EXPECTED_SSL
      "${OPENSSL_PREFIX}/${OPENSSL_LIBDIR}/libssl${_lib_suffix}")
  set(OPENSSL_EXPECTED_CRYPTO
      "${OPENSSL_PREFIX}/${OPENSSL_LIBDIR}/libcrypto${_lib_suffix}")

  string(
    SHA256 OPENSSL_CONFIG_SIGNATURE
    "${_openssl_platform_sig}|${OPENSSL_VERSION}|${ASCIICHAT_OPENSSL_SOURCE_SHA256}|${OPENSSL_TARGET}|${OPENSSL_BUILD_SHARED}|${OPENSSL_CONFIGURE_PREFIX}|${OPENSSL_CONFIGURE_ARGS}|${OPENSSL_INSTALL_ARGS}|${OPENSSL_CC}|${CMAKE_C_COMPILER_VERSION}|${OPENSSL_CFLAGS}|${OPENSSL_LDFLAGS}|${OPENSSL_AR}|${OPENSSL_RANLIB}|layout=unified-v1"
  )
  string(SUBSTRING "${OPENSSL_CONFIG_SIGNATURE}" 0 16 OPENSSL_CONFIG_SIGNATURE)

  set(OPENSSL_LOCK_FILE "${OPENSSL_BUILD_DIR}/.build.lock")
  set(OPENSSL_CONFIG_STAMP "${OPENSSL_BUILD_DIR}/.config-signature")
  set(OPENSSL_CONFIG_FILE "${OPENSSL_BUILD_DIR}/build-config.cmake")

  message(
    STATUS
      "Configuring ${BoldBlue}OpenSSL ${OPENSSL_VERSION}${ColorReset} from source (${_openssl_label})..."
  )

  _asciichat_openssl_check_cache(
    "${OPENSSL_LOCK_FILE}"
    "${OPENSSL_CONFIG_STAMP}"
    "${OPENSSL_CONFIG_SIGNATURE}"
    "${OPENSSL_WORK_DIR}"
    "${OPENSSL_INSTALL_ROOT}"
    "${OPENSSL_EXPECTED_SSL}"
    "${OPENSSL_EXPECTED_CRYPTO}"
    _openssl_cached)

  if(NOT _openssl_cached)
    _asciichat_openssl_fetch_source("${OPENSSL_SOURCE_DIR}" "${OPENSSL_VERSION}"
                                    "${ASCIICHAT_OPENSSL_SOURCE_SHA256}")

    set(OPENSSL_JOBS "${ASCIICHAT_OPENSSL_BUILD_JOBS}")
    set(OPENSSL_SIGNATURE "${OPENSSL_CONFIG_SIGNATURE}")
    set(_cfg "")
    foreach(
      _v
      IN
      ITEMS
      OPENSSL_SOURCE_DIR
      OPENSSL_WORK_DIR
      OPENSSL_LOCK_FILE
      OPENSSL_PREFIX
      OPENSSL_INSTALL_ROOT
      OPENSSL_CC
      OPENSSL_CFLAGS
      OPENSSL_LDFLAGS
      OPENSSL_AR
      OPENSSL_RANLIB
      OPENSSL_JOBS
      OPENSSL_EXPECTED_SSL
      OPENSSL_EXPECTED_CRYPTO
      OPENSSL_CONFIG_STAMP
      OPENSSL_SIGNATURE)
      string(APPEND _cfg "set(${_v} [==[${${_v}}]==])\n")
    endforeach()
    foreach(_lv IN ITEMS OPENSSL_CONFIGURE_ARGS OPENSSL_INSTALL_ARGS)
      string(APPEND _cfg "set(${_lv}")
      foreach(_item IN LISTS ${_lv})
        string(APPEND _cfg " [==[${_item}]==]")
      endforeach()
      string(APPEND _cfg ")\n")
    endforeach()
    file(WRITE "${OPENSSL_CONFIG_FILE}.tmp" "${_cfg}")
    file(RENAME "${OPENSSL_CONFIG_FILE}.tmp" "${OPENSSL_CONFIG_FILE}")

    if(_openssl_defer_build)
      set(ASCIICHAT_OPENSSL_BUILD_REQUIRED TRUE
          CACHE
            INTERNAL "Whether OpenSSL must be built at build time before probes"
            FORCE)
      externalproject_add(
        openssl-build
        SOURCE_DIR "${OPENSSL_SOURCE_DIR}"
        CONFIGURE_COMMAND ""
        BUILD_COMMAND
          "${CMAKE_COMMAND}"
          "-DOPENSSL_CONFIG_FILE:FILEPATH=${OPENSSL_CONFIG_FILE}" -P
          "${CMAKE_CURRENT_LIST_DIR}/BuildOpenSSL.cmake"
        INSTALL_COMMAND ""
        BUILD_BYPRODUCTS "${OPENSSL_EXPECTED_SSL}" "${OPENSSL_EXPECTED_CRYPTO}"
        LOG_BUILD TRUE
        LOG_OUTPUT_ON_FAILURE TRUE)
      message(
        STATUS
          "  ${BoldGreen}OpenSSL${ColorReset} build scheduled through ExternalProject"
      )
    else()
      message(
        STATUS
          "  Building OpenSSL ${OPENSSL_VERSION} for ${OPENSSL_TARGET} (this may take a few minutes)..."
      )
      execute_process(
        COMMAND
          "${CMAKE_COMMAND}" "-DOPENSSL_CONFIG_FILE=${OPENSSL_CONFIG_FILE}" -P
          "${CMAKE_CURRENT_LIST_DIR}/BuildOpenSSL.cmake"
        RESULT_VARIABLE _build_res)
      if(NOT _build_res EQUAL 0)
        message(FATAL_ERROR "Failed to build OpenSSL ${OPENSSL_VERSION}")
      endif()
      add_custom_target(openssl-build)
      message(
        STATUS
          "  ${BoldGreen}OpenSSL ${OPENSSL_VERSION}${ColorReset} built and cached successfully"
      )
    endif()
  else()
    add_custom_target(openssl-build)
    message(
      STATUS
        "  ${BoldBlue}OpenSSL ${OPENSSL_VERSION}${ColorReset} found in cache: ${BoldMagenta}${OPENSSL_PREFIX}/${OPENSSL_LIBDIR}${ColorReset}"
    )
  endif()

  set(OPENSSL_SSL_LIBRARY "${OPENSSL_EXPECTED_SSL}")
  set(OPENSSL_CRYPTO_LIBRARY "${OPENSSL_EXPECTED_CRYPTO}")
  if(NOT _openssl_defer_build)
    if(OPENSSL_BUILD_SHARED)
      foreach(_pair IN ITEMS "SSL:libssl" "CRYPTO:libcrypto")
        string(REPLACE ":" ";" _p "${_pair}")
        list(GET _p 0 _k)
        list(GET _p 1 _b)
        if(NOT EXISTS "${OPENSSL_${_k}_LIBRARY}")
          file(
            GLOB _c
            "${OPENSSL_PREFIX}/${OPENSSL_LIBDIR}/${_b}*${CMAKE_SHARED_LIBRARY_SUFFIX}"
          )
          list(SORT _c)
          if(_c)
            list(GET _c 0 OPENSSL_${_k}_LIBRARY)
          endif()
        endif()
      endforeach()
    endif()
    if(NOT EXISTS "${OPENSSL_SSL_LIBRARY}"
       OR NOT EXISTS "${OPENSSL_CRYPTO_LIBRARY}")
      message(
        FATAL_ERROR
          "OpenSSL build succeeded but libraries were not found in ${OPENSSL_PREFIX}/${OPENSSL_LIBDIR}"
      )
    endif()
  endif()

  if(OPENSSL_BUILD_SHARED)
    set(OPENSSL_USE_STATIC_LIBS FALSE)
    set(ASCIICHAT_OPENSSL_RUNTIME_DIR "${OPENSSL_PREFIX}/${OPENSSL_LIBDIR}"
        CACHE INTERNAL "Runtime directory for selected shared OpenSSL" FORCE)
    list(PREPEND CMAKE_BUILD_RPATH "${ASCIICHAT_OPENSSL_RUNTIME_DIR}")
    list(REMOVE_DUPLICATES CMAKE_BUILD_RPATH)
  else()
    set(OPENSSL_USE_STATIC_LIBS TRUE)
  endif()

  set(OPENSSL_ROOT_DIR "${OPENSSL_PREFIX}"
      CACHE PATH "OpenSSL root directory" FORCE)
  set(OPENSSL_INCLUDE_DIR "${OPENSSL_PREFIX}/include"
      CACHE PATH "OpenSSL include directory" FORCE)
  set(OPENSSL_SSL_LIBRARY "${OPENSSL_SSL_LIBRARY}"
      CACHE FILEPATH "OpenSSL SSL library" FORCE)
  set(OPENSSL_CRYPTO_LIBRARY "${OPENSSL_CRYPTO_LIBRARY}"
      CACHE FILEPATH "OpenSSL Crypto library" FORCE)

  # Deferred builds populate headers at build time; CMake validates imported
  # target include directories during generation.
  file(MAKE_DIRECTORY "${OPENSSL_PREFIX}/include")

  if(NOT TARGET OpenSSL::Crypto)
    add_library(OpenSSL::Crypto ${_imported_type} IMPORTED GLOBAL)
    set_target_properties(
      OpenSSL::Crypto
      PROPERTIES
        IMPORTED_LOCATION "${OPENSSL_CRYPTO_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${OPENSSL_PREFIX}/include")
  endif()
  if(NOT TARGET OpenSSL::SSL)
    add_library(OpenSSL::SSL ${_imported_type} IMPORTED GLOBAL)
    set_target_properties(
      OpenSSL::SSL
      PROPERTIES
        IMPORTED_LOCATION "${OPENSSL_SSL_LIBRARY}" INTERFACE_INCLUDE_DIRECTORIES
        "${OPENSSL_PREFIX}/include" INTERFACE_LINK_LIBRARIES OpenSSL::Crypto)
  endif()
  add_dependencies(OpenSSL::Crypto openssl-build)
  add_dependencies(OpenSSL::SSL openssl-build)

  set(OPENSSL_FOUND TRUE)
  set(OpenSSL_FOUND TRUE)
  return()
endif()

# =============================================================================
# Fallback: Use find_package (Windows / non-standard build types)
# =============================================================================
if(WIN32 AND CMAKE_BUILD_TYPE MATCHES "^(Debug|Dev)$")
  set(OPENSSL_USE_STATIC_LIBS FALSE)
endif()
# Restored CMake caches can refer to dependency files absent on this runner.
foreach(_path OPENSSL_ROOT_DIR OPENSSL_INCLUDE_DIR OPENSSL_SSL_LIBRARY
        OPENSSL_CRYPTO_LIBRARY)
  set(_probe "${${_path}}")
  if(_path STREQUAL "OPENSSL_INCLUDE_DIR")
    string(APPEND _probe "/openssl/ssl.h")
  endif()
  if(DEFINED ${_path}
     AND NOT "${${_path}}" STREQUAL "" AND NOT EXISTS "${_probe}")
    unset(${_path} CACHE)
    unset(${_path})
  endif()
endforeach()
find_package(OpenSSL REQUIRED COMPONENTS SSL Crypto)

if(OpenSSL_FOUND)
  message(
    STATUS
      "  ${BoldBlue}OpenSSL${ColorReset} ${BoldGreen}found${ColorReset}: ${OPENSSL_VERSION}"
  )
else()
  message(
    FATAL_ERROR
      "OpenSSL not found. Please install OpenSSL development libraries.")
endif()
