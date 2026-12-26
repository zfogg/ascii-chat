# =============================================================================
# libassuan Library Configuration
# =============================================================================
# Finds or builds libassuan (GnuPG Assuan IPC protocol library).
# Requires LibgpgError.cmake to be included first.
#
# Platform-specific dependency management:
#   - Windows: Built from official source tarball via CachedChildLibrary
#   - iOS / musl / Linux static Release: Built from official source tarball
#   - Linux/macOS (non-musl): Uses pkg-config / Homebrew
#
# Output:
#   - libassuan - canonical consumer target (transitively links libgpg-error)
# =============================================================================

include_guard(GLOBAL)

if(TARGET libassuan)
  return()
endif()

if(NOT TARGET libgpg-error)
  include("${CMAKE_CURRENT_LIST_DIR}/LibgpgError.cmake")
endif()

set(_libassuan_version "3.0.2")
set(_libassuan_url
    "https://gnupg.org/ftp/gcrypt/libassuan/libassuan-${_libassuan_version}.tar.bz2"
)
set(_libassuan_hash
    "SHA256=d2931cdad266e633510f9970e1a2f346055e351bb19f9b78912475b8074c36f6")

if(WIN32)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")

  function(asciichat_build_libassuan_windows)
    asciichat_dependency_defaults()
    dependency_cache_declare(
      libassuan
      URL
      "${_libassuan_url}"
      URL_HASH
      "${_libassuan_hash}"
      DOWNLOAD_EXTRACT_TIMESTAMP
      TRUE
      EXCLUDE_FROM_ALL)
    fetchcontent_getproperties(libassuan)
    if(NOT libassuan_POPULATED)
      dependency_cache_populate(libassuan)
    endif()
    set(ASCIICHAT_CACHED_CHILD_CONFIGURE_EARLY ON)
    set(ASCIICHAT_CACHED_LIBRARY_SHARED OFF)
    asciichat_cached_child_library(
      libassuan
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libassuan"
      "${libassuan_SOURCE_DIR}"
      LIBASSUAN_SOURCE_DIR
      assuan
      libassuan
      assuan
      _libassuan_child_binary)
    add_dependencies(libassuan-build libgpg-error-build)
    target_include_directories(
      libassuan
      INTERFACE "${_libassuan_child_binary}/interface")
    target_link_libraries(libassuan INTERFACE libgpg-error ws2_32)
  endfunction()

  asciichat_build_libassuan_windows()
  message(STATUS "${BoldGreen}✓${ColorReset} libassuan (Windows source)")
  return()
endif()

if(PLATFORM_IOS)
  include(ExternalProject)

  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _libassuan_script_id)
  string(
    SHA256 _libassuan_musl_id
    "${_libassuan_script_id}|${LIBGPG_ERROR_PREFIX}|${ASCIICHAT_CLANG_EXECUTABLE}|${MUSL_TARGET}|${MUSL_KERNEL_CFLAGS}|${CMAKE_BUILD_TYPE}"
  )
  string(SUBSTRING "${_libassuan_musl_id}" 0 16 _libassuan_musl_id)
  set(LIBASSUAN_PREFIX
      "${DEPENDENCY_CACHE_BUILD_DIR}/libassuan/${_libassuan_musl_id}/install")
  set(LIBASSUAN_BUILD_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/libassuan/${_libassuan_musl_id}/build")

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

  if(NOT EXISTS "${LIBASSUAN_PREFIX}/lib/libassuan.a")
    externalproject_add(
      libassuan-ios
      DEPENDS ${LIBGPG_ERROR_BUILD_TARGET}
      URL "${_libassuan_url}"
      URL_HASH "${_libassuan_hash}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libassuan"
      PREFIX "${LIBASSUAN_BUILD_DIR}"
      STAMP_DIR "${LIBASSUAN_BUILD_DIR}/stamps"
      UPDATE_DISCONNECTED 1
      BUILD_ALWAYS 0
      CONFIGURE_COMMAND
        <SOURCE_DIR>/configure
        --prefix=${LIBASSUAN_PREFIX}
        --enable-static
        --disable-shared
        --with-pic
        --disable-doc
        --with-libgpg-error-prefix=${LIBGPG_ERROR_PREFIX}
        "--host=${_ios_autoconf_host}"
        "CC=${CMAKE_C_COMPILER}"
        "CFLAGS=-isysroot ${_ios_sdk_path}${_ios_arch_flags} ${_ios_deploy_flag}"
        "LDFLAGS=-isysroot ${_ios_sdk_path}${_ios_arch_flags} ${_ios_deploy_flag}"
      BUILD_COMMAND make -j SUBDIRS=src
      INSTALL_COMMAND make install SUBDIRS=src
      BUILD_BYPRODUCTS "${LIBASSUAN_PREFIX}/lib/libassuan.a"
      LOG_DOWNLOAD TRUE
      LOG_CONFIGURE TRUE
      LOG_BUILD TRUE
      LOG_INSTALL TRUE
      LOG_OUTPUT_ON_FAILURE TRUE)
  else()
    add_custom_target(libassuan-ios)
  endif()

  file(MAKE_DIRECTORY "${LIBASSUAN_PREFIX}/include")
  add_library(libassuan STATIC IMPORTED GLOBAL)
  set_target_properties(
    libassuan
    PROPERTIES
      IMPORTED_LOCATION "${LIBASSUAN_PREFIX}/lib/libassuan.a"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBASSUAN_PREFIX}/include")
  target_link_libraries(libassuan INTERFACE libgpg-error)
  add_dependencies(libassuan libassuan-ios)
  return()
endif()

if(USE_MUSL)
  include(ExternalProject)

  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _libassuan_script_id)
  string(
    SHA256 _libassuan_musl_id
    "${_libassuan_script_id}|${LIBGPG_ERROR_PREFIX}|${ASCIICHAT_CLANG_EXECUTABLE}|${MUSL_TARGET}|${MUSL_KERNEL_CFLAGS}|${CMAKE_BUILD_TYPE}"
  )
  string(SUBSTRING "${_libassuan_musl_id}" 0 16 _libassuan_musl_id)
  set(LIBASSUAN_PREFIX
      "${DEPENDENCY_CACHE_BUILD_DIR}/libassuan/${_libassuan_musl_id}/install")
  set(LIBASSUAN_BUILD_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/libassuan/${_libassuan_musl_id}/build")

  externalproject_add(
    libassuan-musl
    DEPENDS ${LIBGPG_ERROR_BUILD_TARGET}
    URL "${_libassuan_url}"
    URL_HASH "${_libassuan_hash}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libassuan"
    PREFIX "${LIBASSUAN_BUILD_DIR}"
    STAMP_DIR "${LIBASSUAN_BUILD_DIR}/stamps"
    UPDATE_DISCONNECTED 1
    BUILD_ALWAYS 0
    CONFIGURE_COMMAND
      ${CMAKE_COMMAND}
      -E
      env
      "CC=${ASCIICHAT_CLANG_EXECUTABLE}"
      "CFLAGS=${MUSL_KERNEL_CFLAGS} ${ASCIICHAT_MUSL_TARGET_FLAG} -fPIC -I${LIBGPG_ERROR_PREFIX}/include"
      "LDFLAGS=${MUSL_DEP_LDFLAGS} -L${LIBGPG_ERROR_PREFIX}/lib"
      "LIBS=-Wl,--start-group -lc -lm ${MUSL_COMPILER_RT_PATH} -Wl,--end-group"
      "PKG_CONFIG_PATH=${LIBGPG_ERROR_PREFIX}/lib/pkgconfig"
      <SOURCE_DIR>/configure
      --host=${MUSL_TARGET}
      --prefix=${LIBASSUAN_PREFIX}
      --enable-static
      --disable-shared
      --with-pic
      --disable-doc
      --with-libgpg-error-prefix=${LIBGPG_ERROR_PREFIX}
    BUILD_COMMAND
      ${CMAKE_COMMAND}
      -E
      env
      "CC=${ASCIICHAT_CLANG_EXECUTABLE}"
      "CFLAGS=${MUSL_KERNEL_CFLAGS} ${ASCIICHAT_MUSL_TARGET_FLAG} -fPIC -I${LIBGPG_ERROR_PREFIX}/include"
      "LDFLAGS=${MUSL_DEP_LDFLAGS} -L${LIBGPG_ERROR_PREFIX}/lib"
      make
      -j
    INSTALL_COMMAND make install
    BUILD_BYPRODUCTS "${LIBASSUAN_PREFIX}/lib/libassuan.a"
    LOG_DOWNLOAD TRUE
    LOG_CONFIGURE TRUE
    LOG_BUILD TRUE
    LOG_INSTALL TRUE
    LOG_OUTPUT_ON_FAILURE TRUE)

  file(MAKE_DIRECTORY "${LIBASSUAN_PREFIX}/include")
  add_library(libassuan STATIC IMPORTED GLOBAL)
  set_target_properties(
    libassuan
    PROPERTIES
      IMPORTED_LOCATION "${LIBASSUAN_PREFIX}/lib/libassuan.a"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBASSUAN_PREFIX}/include")
  target_link_libraries(libassuan INTERFACE libgpg-error)
  add_dependencies(libassuan libassuan-musl)
  return()
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Release"
   AND UNIX AND NOT APPLE AND NOT USE_MUSL AND NOT BUILD_SHARED_LIBS)
  include(ExternalProject)

  file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" _libassuan_script_id)
  string(
    SHA256 _libassuan_musl_id
    "${_libassuan_script_id}|${LIBGPG_ERROR_PREFIX}|${ASCIICHAT_CLANG_EXECUTABLE}|${MUSL_TARGET}|${MUSL_KERNEL_CFLAGS}|${CMAKE_BUILD_TYPE}"
  )
  string(SUBSTRING "${_libassuan_musl_id}" 0 16 _libassuan_musl_id)
  set(LIBASSUAN_PREFIX
      "${DEPENDENCY_CACHE_BUILD_DIR}/libassuan/${_libassuan_musl_id}/install")
  set(LIBASSUAN_BUILD_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/libassuan/${_libassuan_musl_id}/build")

  if(NOT EXISTS "${LIBASSUAN_PREFIX}/lib/libassuan.a")
    externalproject_add(
      libassuan-linux
      DEPENDS ${LIBGPG_ERROR_BUILD_TARGET}
      URL "${_libassuan_url}"
      URL_HASH "${_libassuan_hash}"
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libassuan"
      PREFIX "${LIBASSUAN_BUILD_DIR}"
      STAMP_DIR "${LIBASSUAN_BUILD_DIR}/stamps"
      UPDATE_DISCONNECTED 1
      BUILD_ALWAYS 0
      CONFIGURE_COMMAND
        ${CMAKE_COMMAND}
        -E
        env
        "PKG_CONFIG_PATH=${LIBGPG_ERROR_PREFIX}/lib/pkgconfig"
        <SOURCE_DIR>/configure
        --prefix=${LIBASSUAN_PREFIX}
        --enable-static
        --disable-shared
        --with-pic
        --disable-doc
        --with-libgpg-error-prefix=${LIBGPG_ERROR_PREFIX}
      BUILD_COMMAND make -j
      INSTALL_COMMAND make install
      BUILD_BYPRODUCTS "${LIBASSUAN_PREFIX}/lib/libassuan.a"
      LOG_DOWNLOAD TRUE
      LOG_CONFIGURE TRUE
      LOG_BUILD TRUE
      LOG_INSTALL TRUE
      LOG_OUTPUT_ON_FAILURE TRUE)
  else()
    add_custom_target(libassuan-linux)
  endif()

  file(MAKE_DIRECTORY "${LIBASSUAN_PREFIX}/include")
  add_library(libassuan STATIC IMPORTED GLOBAL)
  set_target_properties(
    libassuan
    PROPERTIES
      IMPORTED_LOCATION "${LIBASSUAN_PREFIX}/lib/libassuan.a"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBASSUAN_PREFIX}/include")
  target_link_libraries(libassuan INTERFACE libgpg-error)
  add_dependencies(libassuan libassuan-linux)
  return()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../utils/FindDependency.cmake")

find_dependency_library(
  NAME
  LIBASSUAN
  VCPKG_NAMES
  assuan
  libassuan
  HEADER
  assuan.h
  PKG_CONFIG
  libassuan
  HOMEBREW_PKG
  libassuan
  STATIC_LIB_NAME
  libassuan.a
  REQUIRED)

if(TARGET libassuan)
  target_link_libraries(libassuan INTERFACE libgpg-error)
endif()
