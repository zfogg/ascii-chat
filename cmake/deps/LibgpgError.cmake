# =============================================================================
# libgpg-error Library Configuration
# =============================================================================
# Finds or builds libgpg-error (required by libassuan).
#
# Platform-specific dependency management:
#   - Windows: Built from official source tarball via CachedChildLibrary
#   - iOS / musl / Linux static Release: Built from official source tarball
#   - Linux/macOS (non-musl): Uses pkg-config / Homebrew
#
# Output:
#   - libgpg-error - canonical consumer target
# =============================================================================

include_guard(GLOBAL)

if(TARGET libgpg-error)
  return()
endif()

set(_libgpg_error_version "1.55")
set(_libgpg_error_url
    "https://gnupg.org/ftp/gcrypt/libgpg-error/libgpg-error-${_libgpg_error_version}.tar.bz2"
)
set(_libgpg_error_hash
    "SHA256=95b178148863f07d45df0cea67e880a79b9ef71f5d230baddc0071128516ef78")

if(WIN32)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")

  function(asciichat_build_libgpg_error_windows)
    asciichat_dependency_defaults()
    dependency_cache_declare(
      libgpg-error
      URL
      "${_libgpg_error_url}"
      URL_HASH
      "${_libgpg_error_hash}"
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE
      EXCLUDE_FROM_ALL)
    fetchcontent_getproperties(libgpg-error)
    if(NOT libgpg-error_POPULATED)
      dependency_cache_populate(libgpg-error)
    endif()
    set(ASCIICHAT_CACHED_CHILD_CONFIGURE_EARLY ON)
    set(ASCIICHAT_CACHED_LIBRARY_SHARED OFF)
    asciichat_cached_child_library(
      libgpg-error
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libgpg-error"
      "${libgpg-error_SOURCE_DIR}"
      LIBGPG_ERROR_SOURCE_DIR
      gpg-error
      libgpg-error
      gpg-error
      _libgpg_error_child_binary)
    target_include_directories(
      libgpg-error
      INTERFACE "${_libgpg_error_child_binary}/interface")
    target_link_libraries(libgpg-error INTERFACE ws2_32 advapi32)
    set(LIBGPG_ERROR_INCLUDE_DIR "${_libgpg_error_child_binary}/interface"
        PARENT_SCOPE)
  endfunction()

  asciichat_build_libgpg_error_windows()
  message(STATUS "${BoldGreen}✓${ColorReset} libgpg-error (Windows source)")
  return()
endif()

if(PLATFORM_IOS)
  include(ExternalProject)

  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _libgpg_error_script_id)
  string(
    SHA256 _libgpg_error_musl_id
    "${_libgpg_error_script_id}|${ASCIICHAT_CLANG_EXECUTABLE}|${MUSL_TARGET}|${MUSL_KERNEL_CFLAGS}|${CMAKE_BUILD_TYPE}"
  )
  string(SUBSTRING "${_libgpg_error_musl_id}" 0 16 _libgpg_error_musl_id)
  set(LIBGPG_ERROR_PREFIX
      "${DEPENDENCY_CACHE_BUILD_DIR}/libgpg-error/${_libgpg_error_musl_id}/install"
  )
  set(LIBGPG_ERROR_BUILD_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/libgpg-error/${_libgpg_error_musl_id}/build"
  )

  string(TOLOWER "${CMAKE_OSX_SYSROOT}" _ios_sysroot_lower)
  if(BUILD_IOS_SIM OR _ios_sysroot_lower MATCHES "iphonesimulator")
    set(_ios_sdk_name "iphonesimulator")
    set(_ios_deploy_flag "-mios-simulator-version-min=16.0")
  else()
    set(_ios_sdk_name "iphoneos")
    set(_ios_deploy_flag "-miphoneos-version-min=16.0")
  endif()
  execute_process(
    COMMAND xcrun --sdk "${_ios_sdk_name}" --show-sdk-path
    OUTPUT_VARIABLE _ios_sdk_path OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
  set(_ios_architectures "${CMAKE_OSX_ARCHITECTURES}")
  if(NOT _ios_architectures)
    set(_ios_architectures arm64)
  endif()
  set(_ios_arch_flags "")
  foreach(_ios_arch IN LISTS _ios_architectures)
    string(APPEND _ios_arch_flags " -arch ${_ios_arch}")
  endforeach()
  list(GET _ios_architectures 0 _ios_host_arch)
  if(_ios_host_arch STREQUAL "x86_64")
    set(_ios_autoconf_host x86_64-apple-darwin)
  else()
    set(_ios_autoconf_host aarch64-apple-darwin)
  endif()

  if(NOT EXISTS "${LIBGPG_ERROR_PREFIX}/lib/libgpg-error.a")
    externalproject_add(
      libgpg-error-ios
      URL "${_libgpg_error_url}"
      URL_HASH "${_libgpg_error_hash}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libgpg-error"
      PREFIX "${LIBGPG_ERROR_BUILD_DIR}"
      STAMP_DIR "${LIBGPG_ERROR_BUILD_DIR}/stamps"
      UPDATE_DISCONNECTED 1
      BUILD_ALWAYS 0
      CONFIGURE_COMMAND
        <SOURCE_DIR>/configure
        --prefix=${LIBGPG_ERROR_PREFIX}
        --enable-static
        --disable-shared
        --with-pic
        --disable-nls
        --disable-doc
        --disable-tests
        "--host=${_ios_autoconf_host}"
        "CC=${CMAKE_C_COMPILER}"
        "CFLAGS=-isysroot ${_ios_sdk_path}${_ios_arch_flags} ${_ios_deploy_flag}"
        "LDFLAGS=-isysroot ${_ios_sdk_path}${_ios_arch_flags} ${_ios_deploy_flag}"
      BUILD_COMMAND make -j
      INSTALL_COMMAND make install
      BUILD_BYPRODUCTS "${LIBGPG_ERROR_PREFIX}/lib/libgpg-error.a"
      LOG_DOWNLOAD TRUE
      LOG_CONFIGURE TRUE
      LOG_BUILD TRUE
      LOG_INSTALL TRUE
      LOG_OUTPUT_ON_FAILURE TRUE)
  else()
    add_custom_target(libgpg-error-ios)
  endif()

  set(LIBGPG_ERROR_BUILD_TARGET libgpg-error-ios)
  file(MAKE_DIRECTORY "${LIBGPG_ERROR_PREFIX}/include")
  add_library(libgpg-error STATIC IMPORTED GLOBAL)
  set_target_properties(
    libgpg-error
    PROPERTIES
      IMPORTED_LOCATION "${LIBGPG_ERROR_PREFIX}/lib/libgpg-error.a"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBGPG_ERROR_PREFIX}/include")
  add_dependencies(libgpg-error libgpg-error-ios)
  return()
endif()

if(USE_MUSL)
  include(ExternalProject)

  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _libgpg_error_script_id)
  string(
    SHA256 _libgpg_error_musl_id
    "${_libgpg_error_script_id}|${ASCIICHAT_CLANG_EXECUTABLE}|${MUSL_TARGET}|${MUSL_KERNEL_CFLAGS}|${CMAKE_BUILD_TYPE}"
  )
  string(SUBSTRING "${_libgpg_error_musl_id}" 0 16 _libgpg_error_musl_id)
  set(LIBGPG_ERROR_PREFIX
      "${DEPENDENCY_CACHE_BUILD_DIR}/libgpg-error/${_libgpg_error_musl_id}/install"
  )
  set(LIBGPG_ERROR_BUILD_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/libgpg-error/${_libgpg_error_musl_id}/build"
  )
  set(_libgpg_error_cc_wrapper "${LIBGPG_ERROR_BUILD_DIR}/musl-cc.sh")
  file(MAKE_DIRECTORY "${LIBGPG_ERROR_BUILD_DIR}")
  file(
    WRITE "${_libgpg_error_cc_wrapper}"
    "#!/bin/sh
case \" \$* \" in
  *\" -c \"*|*\" -E \"*|*\" -S \"*|*\" -M \"*|*\" -MM \"*|*\" --version \"*|*\" -v \"*)
    exec \"${ASCIICHAT_CLANG_EXECUTABLE}\" \"\$@\"
    ;;
  *)
    exec \"${ASCIICHAT_CLANG_EXECUTABLE}\" \"\$@\" -Wl,--start-group -lc -lm \"${MUSL_COMPILER_RT_PATH}\" -Wl,--end-group
    ;;
esac
")
  file(
    CHMOD
    "${_libgpg_error_cc_wrapper}"
    PERMISSIONS
    OWNER_READ
    OWNER_WRITE
    OWNER_EXECUTE
    GROUP_READ
    GROUP_EXECUTE
    WORLD_READ
    WORLD_EXECUTE)

  externalproject_add(
    libgpg-error-musl
    URL "${_libgpg_error_url}"
    URL_HASH "${_libgpg_error_hash}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libgpg-error"
    PREFIX "${LIBGPG_ERROR_BUILD_DIR}"
    STAMP_DIR "${LIBGPG_ERROR_BUILD_DIR}/stamps"
    UPDATE_DISCONNECTED 1
    BUILD_ALWAYS 0
    CONFIGURE_COMMAND
      ${CMAKE_COMMAND}
      -E
      env
      "CC=${_libgpg_error_cc_wrapper}"
      "CFLAGS=${MUSL_KERNEL_CFLAGS} ${ASCIICHAT_MUSL_TARGET_FLAG} -fPIC"
      "LDFLAGS=${MUSL_DEP_LDFLAGS}"
      "LIBS=-Wl,--start-group -lc -lm ${MUSL_COMPILER_RT_PATH} -Wl,--end-group"
      <SOURCE_DIR>/configure
      --host=${MUSL_TARGET}
      --prefix=${LIBGPG_ERROR_PREFIX}
      --enable-static
      --disable-shared
      --with-pic
      --disable-nls
      --disable-doc
      --disable-tests
    BUILD_COMMAND
      ${CMAKE_COMMAND}
      -E
      env
      "CC=${_libgpg_error_cc_wrapper}"
      "CFLAGS=${MUSL_KERNEL_CFLAGS} ${ASCIICHAT_MUSL_TARGET_FLAG} -fPIC"
      "LDFLAGS=${MUSL_DEP_LDFLAGS}"
      make
      -j
      "CC=${_libgpg_error_cc_wrapper}"
    INSTALL_COMMAND make install
    BUILD_BYPRODUCTS "${LIBGPG_ERROR_PREFIX}/lib/libgpg-error.a"
    LOG_DOWNLOAD TRUE
    LOG_CONFIGURE TRUE
    LOG_BUILD TRUE
    LOG_INSTALL TRUE
    LOG_OUTPUT_ON_FAILURE TRUE)

  set(LIBGPG_ERROR_BUILD_TARGET libgpg-error-musl)
  file(MAKE_DIRECTORY "${LIBGPG_ERROR_PREFIX}/include")
  add_library(libgpg-error STATIC IMPORTED GLOBAL)
  set_target_properties(
    libgpg-error
    PROPERTIES
      IMPORTED_LOCATION "${LIBGPG_ERROR_PREFIX}/lib/libgpg-error.a"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBGPG_ERROR_PREFIX}/include")
  add_dependencies(libgpg-error libgpg-error-musl)
  return()
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Release"
   AND UNIX AND NOT APPLE AND NOT USE_MUSL AND NOT BUILD_SHARED_LIBS)
  include(ExternalProject)

  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _libgpg_error_script_id)
  string(
    SHA256 _libgpg_error_musl_id
    "${_libgpg_error_script_id}|${ASCIICHAT_CLANG_EXECUTABLE}|${MUSL_TARGET}|${MUSL_KERNEL_CFLAGS}|${CMAKE_BUILD_TYPE}"
  )
  string(SUBSTRING "${_libgpg_error_musl_id}" 0 16 _libgpg_error_musl_id)
  set(LIBGPG_ERROR_PREFIX
      "${DEPENDENCY_CACHE_BUILD_DIR}/libgpg-error/${_libgpg_error_musl_id}/install"
  )
  set(LIBGPG_ERROR_BUILD_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/libgpg-error/${_libgpg_error_musl_id}/build"
  )

  if(NOT EXISTS "${LIBGPG_ERROR_PREFIX}/lib/libgpg-error.a")
    externalproject_add(
      libgpg-error-linux
      URL "${_libgpg_error_url}"
      URL_HASH "${_libgpg_error_hash}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libgpg-error"
      PREFIX "${LIBGPG_ERROR_BUILD_DIR}"
      STAMP_DIR "${LIBGPG_ERROR_BUILD_DIR}/stamps"
      UPDATE_DISCONNECTED 1
      BUILD_ALWAYS 0
      CONFIGURE_COMMAND
        <SOURCE_DIR>/configure
        --prefix=${LIBGPG_ERROR_PREFIX}
        --enable-static
        --disable-shared
        --with-pic
        --disable-nls
        --disable-doc
        --disable-tests
      BUILD_COMMAND make -j
      INSTALL_COMMAND make install
      BUILD_BYPRODUCTS "${LIBGPG_ERROR_PREFIX}/lib/libgpg-error.a"
      LOG_DOWNLOAD TRUE
      LOG_CONFIGURE TRUE
      LOG_BUILD TRUE
      LOG_INSTALL TRUE
      LOG_OUTPUT_ON_FAILURE TRUE)
  else()
    add_custom_target(libgpg-error-linux)
  endif()

  set(LIBGPG_ERROR_BUILD_TARGET libgpg-error-linux)
  file(MAKE_DIRECTORY "${LIBGPG_ERROR_PREFIX}/include")
  add_library(libgpg-error STATIC IMPORTED GLOBAL)
  set_target_properties(
    libgpg-error
    PROPERTIES
      IMPORTED_LOCATION "${LIBGPG_ERROR_PREFIX}/lib/libgpg-error.a"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBGPG_ERROR_PREFIX}/include")
  add_dependencies(libgpg-error libgpg-error-linux)
  return()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../utils/FindDependency.cmake")

find_dependency_library(
  NAME
  LIBGPG_ERROR
  VCPKG_NAMES
  gpg-error
  libgpg-error
  HEADER
  gpg-error.h
  PKG_CONFIG
  gpg-error
  HOMEBREW_PKG
  libgpg-error
  STATIC_LIB_NAME
  libgpg-error.a
  REQUIRED)

if(TARGET libgpg_error AND NOT TARGET libgpg-error)
  add_library(libgpg-error INTERFACE)
  target_link_libraries(libgpg-error INTERFACE libgpg_error)
endif()
