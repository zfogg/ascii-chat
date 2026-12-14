# =============================================================================
# libsodium Cryptography Library Configuration
# =============================================================================
# Finds and configures libsodium cryptography library
#
# Platform-specific dependency management:
#   - Windows: Uses vcpkg
#   - iOS: Built from source with iOS cross-compilation
#   - Linux/macOS (non-musl): Uses pkg-config for system packages
#   - Linux (musl): Dependencies built from source (see MuslDependencies.cmake)
#
# Prerequisites (must be set before including this file):
#   - WIN32, UNIX, APPLE: Platform detection variables
#   - USE_MUSL: Whether using musl libc
#   - CMAKE_BUILD_TYPE: Build type
#   - VCPKG_ROOT, VCPKG_TARGET_TRIPLET: (Windows only) vcpkg configuration
#
# Outputs (variables set by this file):
#   - _asciichat_libsodium_link: Libraries to link against
#   - _asciichat_libsodium_include: Include directories
#   - _asciichat_libsodium_found: Whether libsodium was found
# =============================================================================

# Handle iOS builds - libsodium is built from source
if(PLATFORM_IOS)
  message(
    STATUS
      "Configuring ${BoldBlue}libsodium${ColorReset} from source (iOS cross-compile)..."
  )

  include(ExternalProject)

  set(LIBSODIUM_PREFIX "${DEPENDENCY_CACHE_BUILD_DIR}/libsodium/install")
  set(LIBSODIUM_BUILD_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/libsodium/build")

  # Determine iOS SDK path
  if(BUILD_IOS_SIM)
    execute_process(
      COMMAND xcrun --sdk iphonesimulator --show-sdk-path
      OUTPUT_VARIABLE IOS_SDK_PATH OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
    set(IOS_SDK_NAME "iphonesimulator")
    set(_ios_platform "simulator")
  else()
    execute_process(
      COMMAND xcrun --sdk iphoneos --show-sdk-path
      OUTPUT_VARIABLE IOS_SDK_PATH OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
    set(IOS_SDK_NAME "iphoneos")
    set(_ios_platform "device")
  endif()

  if(CMAKE_OSX_ARCHITECTURES)
    set(_ios_arch "${CMAKE_OSX_ARCHITECTURES}")
  elseif(_ios_platform STREQUAL "simulator")
    set(_ios_arch "arm64")
  else()
    set(_ios_arch "arm64")
  endif()
  set(_ios_compiler_target "${_ios_arch}-apple-ios16.0")
  if(_ios_platform STREQUAL "simulator")
    string(APPEND _ios_compiler_target "-simulator")
    set(_ios_min_flag "-mios-simulator-version-min=16.0")
  else()
    set(_ios_min_flag "-miphoneos-version-min=16.0")
  endif()

  if(NOT EXISTS "${LIBSODIUM_PREFIX}/lib/libsodium.a")
    message(
      STATUS "  libsodium library not found in cache, will build from source")

    externalproject_add(
      asciichat-libsodium-ios
      URL
        https://github.com/jedisct1/libsodium/releases/download/1.0.20-RELEASE/libsodium-1.0.20.tar.gz
      URL_HASH
        SHA256=ebb65ef6ca439333c2bb41a0c1990587288da07f6c7fd07cb3a18cc18d30ce19
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libsodium"
      PREFIX ${LIBSODIUM_BUILD_DIR}
      STAMP_DIR ${LIBSODIUM_BUILD_DIR}/stamps
      UPDATE_DISCONNECTED 1
      BUILD_ALWAYS 0
      CONFIGURE_COMMAND
        ${CMAKE_COMMAND} -E env
        "CC=${CMAKE_C_COMPILER}"
        "CFLAGS=-isysroot ${IOS_SDK_PATH} -target ${_ios_compiler_target} ${_ios_min_flag}"
        "LDFLAGS=-isysroot ${IOS_SDK_PATH} -target ${_ios_compiler_target}"
        <SOURCE_DIR>/configure
        --prefix=${LIBSODIUM_PREFIX}
        --enable-static
        --disable-shared
        --with-pic
        --host=${_ios_arch}-apple-darwin
      BUILD_COMMAND make -j
      INSTALL_COMMAND make install
      BUILD_BYPRODUCTS ${LIBSODIUM_PREFIX}/lib/libsodium.a
      LOG_DOWNLOAD TRUE
      LOG_CONFIGURE TRUE
      LOG_BUILD TRUE
      LOG_INSTALL TRUE
      LOG_OUTPUT_ON_FAILURE TRUE)
  else()
    message(
      STATUS
        "  ${BoldBlue}libsodium${ColorReset} library found in cache: ${BoldMagenta}${LIBSODIUM_PREFIX}/lib/libsodium.a${ColorReset}"
    )
    add_custom_target(asciichat-libsodium-ios)
  endif()

  set(_asciichat_libsodium_link "${LIBSODIUM_PREFIX}/lib/libsodium.a")
  set(_asciichat_libsodium_include "${LIBSODIUM_PREFIX}/include")
  set(LIBSODIUM_BUILD_TARGET asciichat-libsodium-ios)
  file(MAKE_DIRECTORY "${_asciichat_libsodium_include}")
  add_library(asciichat-libsodium STATIC IMPORTED GLOBAL)
  set_target_properties(
    asciichat-libsodium
    PROPERTIES
      IMPORTED_LOCATION "${_asciichat_libsodium_link}"
      INTERFACE_INCLUDE_DIRECTORIES "${_asciichat_libsodium_include}")
  add_dependencies(asciichat-libsodium asciichat-libsodium-ios)
  set(_asciichat_libsodium_found TRUE)
  return()
endif()

# Handle WASM/Emscripten builds - libsodium is built from source
if(DEFINED EMSCRIPTEN)
  set(LIBSODIUM_PREFIX "${DEPENDENCY_CACHE_BUILD_DIR}/libsodium/install")
  file(MAKE_DIRECTORY "${LIBSODIUM_PREFIX}/include")
  add_library(asciichat-libsodium STATIC IMPORTED GLOBAL)
  set_target_properties(
    asciichat-libsodium
    PROPERTIES
      IMPORTED_LOCATION "${LIBSODIUM_PREFIX}/lib/libsodium.a"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBSODIUM_PREFIX}/include")
  set(_asciichat_libsodium_found TRUE)
  set(_asciichat_libsodium_link asciichat-libsodium)
  set(_asciichat_libsodium_include "${LIBSODIUM_PREFIX}/include")

  if(
    EXISTS
    "${LIBSODIUM_PREFIX}/lib/libsodium.a"
    AND
    EXISTS
    "${LIBSODIUM_PREFIX}/include/sodium.h"
    AND
    EXISTS
    "${LIBSODIUM_PREFIX}/include/sodium/version.h")
    file(
      STRINGS "${LIBSODIUM_PREFIX}/include/sodium/version.h" _libsodium_version
      REGEX "^#define SODIUM_VERSION_STRING "
    )
    if(_libsodium_version STREQUAL "#define SODIUM_VERSION_STRING \"1.0.20\"")
      message(STATUS "Using cached WASM libsodium at ${LIBSODIUM_PREFIX}")
      return()
    endif()
  endif()

  message(
    STATUS "Configuring ${BoldBlue}libsodium${ColorReset} from source (WASM)..."
  )

  get_filename_component(_emscripten_bin "${CMAKE_C_COMPILER}" DIRECTORY)
  set(_libsodium_environment "${CMAKE_COMMAND}" -E env --modify
      "PATH=path_list_prepend:${_emscripten_bin}")
  if(CMAKE_HOST_WIN32)
    include(${CMAKE_CURRENT_LIST_DIR}/../platform/MSYS2.cmake)
    # Use one MSYS2 runtime and the selected SDK's compiler and archive tools.
    list(APPEND _libsodium_environment --modify
         "PATH=path_list_prepend:${ASCIICHAT_MSYS2_ROOT}/usr/bin" --)
    set(LIBSODIUM_WASM_BUILD_COMMAND ${_libsodium_environment}
        "${MSYS2_MAKE_EXECUTABLE}" -j)
    set(LIBSODIUM_WASM_INSTALL_COMMAND ${_libsodium_environment}
        "${MSYS2_MAKE_EXECUTABLE}" install)
    if(EXISTS "${_emscripten_bin}/emcc.exe")
      set(_libsodium_tool_suffix .exe)
    else()
      set(_libsodium_tool_suffix .bat)
    endif()
  else()
    list(APPEND _libsodium_environment --)
    set(LIBSODIUM_CONFIGURE_COMMAND ${_libsodium_environment}
        <SOURCE_DIR>/configure)
    set(LIBSODIUM_WASM_BUILD_COMMAND ${_libsodium_environment} make -j)
    set(LIBSODIUM_WASM_INSTALL_COMMAND ${_libsodium_environment} make install)
    set(_libsodium_tool_suffix "")
  endif()
  set(LIBSODIUM_WASM_TOOLCHAIN
      CC=emcc${_libsodium_tool_suffix} AR=emar${_libsodium_tool_suffix}
      RANLIB=emranlib${_libsodium_tool_suffix} NM=emnm${_libsodium_tool_suffix}
      LD=emcc${_libsodium_tool_suffix})

  include(ExternalProject)
  include(FetchContent)
  # A cancelled FetchContent download can leave the shared cache with an
  # empty source directory.  CMake then treats that directory as an
  # explicit SOURCE_DIR and refuses to use the URL declared below.  Remove
  # only that known-empty cache entry so the next configure can repopulate it.
  set(_libsodium_source_dir "${DEPENDENCY_CACHE_SRC_DIR}/libsodium")
  if(IS_DIRECTORY "${_libsodium_source_dir}")
    file(GLOB _libsodium_source_entries "${_libsodium_source_dir}/*")
    if(NOT _libsodium_source_entries)
      file(REMOVE_RECURSE "${_libsodium_source_dir}")
    endif()
  endif()
  dependency_cache_declare(
    libsodium
    URL
    https://github.com/jedisct1/libsodium/releases/download/1.0.20-RELEASE/libsodium-1.0.20.tar.gz
    URL_HASH
    SHA256=ebb65ef6ca439333c2bb41a0c1990587288da07f6c7fd07cb3a18cc18d30ce19
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE
    SOURCE_DIR
    "${_libsodium_source_dir}"
    SOURCE_SUBDIR
    asciichat-autotools
    UPDATE_DISCONNECTED
    ON)
  dependency_cache_makeavailable(libsodium)

  if(CMAKE_HOST_WIN32)
    # Autoconf treats the colon in a Windows source path as a path-list
    # separator.
    execute_process(
      COMMAND
        "${ASCIICHAT_MSYS2_ROOT}/usr/bin/cygpath.exe" -u
        "${libsodium_SOURCE_DIR}/configure"
      OUTPUT_VARIABLE _libsodium_configure OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
    set(LIBSODIUM_CONFIGURE_COMMAND ${_libsodium_environment}
        "${MSYS2_BASH_EXECUTABLE}" --noprofile --norc "${_libsodium_configure}")
  endif()

  set(LIBSODIUM_BUILD_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/libsodium/build")

  externalproject_add(
    asciichat-libsodium-wasm
    SOURCE_DIR ${libsodium_SOURCE_DIR}
    BINARY_DIR ${LIBSODIUM_BUILD_DIR}
    PREFIX ${LIBSODIUM_BUILD_DIR}
    STAMP_DIR ${LIBSODIUM_BUILD_DIR}/stamps
    BUILD_ALWAYS 0
    CONFIGURE_COMMAND
      ${LIBSODIUM_CONFIGURE_COMMAND}
      --prefix=${LIBSODIUM_PREFIX}
      --host=wasm32-emscripten
      --enable-static
      --disable-shared
      --with-pic
      --disable-asm
      --disable-soname-versions
      ${LIBSODIUM_WASM_TOOLCHAIN}
      CFLAGS=-O2\ -fPIC
      LDFLAGS=--no-entry
      ac_cv_func_memset_s=no
    BUILD_COMMAND ${LIBSODIUM_WASM_BUILD_COMMAND}
    INSTALL_COMMAND ${LIBSODIUM_WASM_INSTALL_COMMAND}
    INSTALL_BYPRODUCTS ${LIBSODIUM_PREFIX}/lib/libsodium.a
    LOG_CONFIGURE TRUE
    LOG_BUILD TRUE
    LOG_INSTALL TRUE
    LOG_OUTPUT_ON_FAILURE TRUE)

  add_dependencies(asciichat-libsodium asciichat-libsodium-wasm)

  set(LIBSODIUM_BUILD_TARGET asciichat-libsodium-wasm)

  message(
    STATUS
      "${BoldGreen}✓${ColorReset} libsodium (WASM): ${BoldCyan}libsodium${ColorReset}"
  )
  return()
endif()

# Handle musl builds - libsodium is built from source
if(USE_MUSL)
  message(STATUS "Configuring ${BoldBlue}libsodium${ColorReset} from source...")

  set(LIBSODIUM_PREFIX "${DEPENDENCY_CACHE_BUILD_DIR}/libsodium/install")
  set(LIBSODIUM_BUILD_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/libsodium/build")
  string(REPLACE ";" " " _libsodium_standard_libraries
         "${CMAKE_C_STANDARD_LIBRARIES}")
  string(REPLACE "\"" "" _libsodium_standard_libraries
         "${_libsodium_standard_libraries}")
  set(_libsodium_ldflags
      "${CMAKE_EXE_LINKER_FLAGS} ${_libsodium_standard_libraries}")

  # Always rebuild libsodium to ensure -fPIC compilation for shared library
  # linking
  # (ExternalProject cache check happens regardless, but this forces rebuild of
  # external project)
  externalproject_add(
    asciichat-libsodium-musl
    URL
      https://github.com/jedisct1/libsodium/releases/download/1.0.20-RELEASE/libsodium-1.0.20.tar.gz
    URL_HASH
      SHA256=ebb65ef6ca439333c2bb41a0c1990587288da07f6c7fd07cb3a18cc18d30ce19
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libsodium"
    PREFIX ${LIBSODIUM_BUILD_DIR}
    STAMP_DIR ${LIBSODIUM_BUILD_DIR}/stamps
    UPDATE_DISCONNECTED 1
    BUILD_ALWAYS
      0
      # For shared library support, ALL object files must be compiled with
      # -fPIC.
      # Use --with-pic to force position-independent code generation.
    CONFIGURE_COMMAND
      ${CMAKE_COMMAND}
      -E
      env
      "CC=${ASCIICHAT_CLANG_EXECUTABLE}"
      "CFLAGS=${MUSL_KERNEL_CFLAGS} ${ASCIICHAT_MUSL_TARGET_FLAG} -fPIC"
      "LDFLAGS=${_libsodium_ldflags}"
      <SOURCE_DIR>/configure
      --host=${MUSL_TARGET}
      --prefix=${LIBSODIUM_PREFIX}
      --enable-static
      --disable-shared
      --with-pic
    BUILD_COMMAND
      ${CMAKE_COMMAND}
      -E
      env
      "CC=${ASCIICHAT_CLANG_EXECUTABLE}"
      "CFLAGS=${MUSL_KERNEL_CFLAGS} ${ASCIICHAT_MUSL_TARGET_FLAG} -fPIC"
      "LDFLAGS=${_libsodium_ldflags}"
      make
      -j
    INSTALL_COMMAND make install
    BUILD_BYPRODUCTS ${LIBSODIUM_PREFIX}/lib/libsodium.a
    LOG_DOWNLOAD TRUE
    LOG_CONFIGURE TRUE
    LOG_BUILD TRUE
    LOG_INSTALL TRUE
    LOG_OUTPUT_ON_FAILURE TRUE)

  set(_asciichat_libsodium_link "${LIBSODIUM_PREFIX}/lib/libsodium.a")
  set(_asciichat_libsodium_include "${LIBSODIUM_PREFIX}/include")
  set(LIBSODIUM_BUILD_TARGET asciichat-libsodium-musl)
  file(MAKE_DIRECTORY "${LIBSODIUM_PREFIX}/include")
  add_library(asciichat-libsodium STATIC IMPORTED GLOBAL)
  set_target_properties(
    asciichat-libsodium
    PROPERTIES
      IMPORTED_LOCATION "${LIBSODIUM_PREFIX}/lib/libsodium.a"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBSODIUM_PREFIX}/include")
  add_dependencies(asciichat-libsodium asciichat-libsodium-musl)
  set(_asciichat_libsodium_link asciichat-libsodium)
  set(_asciichat_libsodium_found TRUE)
  return()
endif()

# Handle Release Linux builds - build from source to ensure static linking
if(CMAKE_BUILD_TYPE STREQUAL "Release"
   AND UNIX AND NOT APPLE AND NOT USE_MUSL AND NOT BUILD_SHARED_LIBS)
  message(
    STATUS
      "Configuring ${BoldBlue}libsodium${ColorReset} from source (Release Linux)..."
  )

  include(ExternalProject)

  set(LIBSODIUM_PREFIX "${DEPENDENCY_CACHE_BUILD_DIR}/libsodium/install")
  set(LIBSODIUM_BUILD_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/libsodium/build")

  if(NOT EXISTS "${LIBSODIUM_PREFIX}/lib/libsodium.a")
    message(
      STATUS "  libsodium library not found in cache, will build from source")

    externalproject_add(
      asciichat-libsodium-linux
      URL
        https://github.com/jedisct1/libsodium/releases/download/1.0.20-RELEASE/libsodium-1.0.20.tar.gz
      URL_HASH
        SHA256=ebb65ef6ca439333c2bb41a0c1990587288da07f6c7fd07cb3a18cc18d30ce19
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
      SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libsodium"
      PREFIX ${LIBSODIUM_BUILD_DIR}
      STAMP_DIR ${LIBSODIUM_BUILD_DIR}/stamps
      UPDATE_DISCONNECTED 1
      BUILD_ALWAYS 0
      CONFIGURE_COMMAND
        <SOURCE_DIR>/configure --prefix=${LIBSODIUM_PREFIX} --enable-static
        --disable-shared --with-pic
      BUILD_COMMAND make -j
      INSTALL_COMMAND make install
      BUILD_BYPRODUCTS ${LIBSODIUM_PREFIX}/lib/libsodium.a
      LOG_CONFIGURE TRUE
      LOG_BUILD TRUE
      LOG_INSTALL TRUE
      LOG_OUTPUT_ON_FAILURE TRUE)
  else()
    message(
      STATUS
        "  ${BoldBlue}libsodium${ColorReset} library found in cache: ${BoldMagenta}${LIBSODIUM_PREFIX}/lib/libsodium.a${ColorReset}"
    )
    add_custom_target(asciichat-libsodium-linux)
  endif()

  set(_asciichat_libsodium_found TRUE)
  set(_asciichat_libsodium_link "${LIBSODIUM_PREFIX}/lib/libsodium.a")
  set(_asciichat_libsodium_include "${LIBSODIUM_PREFIX}/include")
  set(LIBSODIUM_BUILD_TARGET asciichat-libsodium-linux)
  file(MAKE_DIRECTORY "${LIBSODIUM_PREFIX}/include")
  add_library(asciichat-libsodium STATIC IMPORTED GLOBAL)
  set_target_properties(
    asciichat-libsodium
    PROPERTIES
      IMPORTED_LOCATION "${LIBSODIUM_PREFIX}/lib/libsodium.a"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBSODIUM_PREFIX}/include")
  add_dependencies(asciichat-libsodium asciichat-libsodium-linux)
  set(_asciichat_libsodium_link asciichat-libsodium)
  return()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/../utils/FindDependency.cmake)

find_dependency_library(
  NAME
  LIBSODIUM
  VCPKG_NAMES
  libsodium
  sodium
  HEADER
  sodium.h
  PKG_CONFIG
  libsodium
  HOMEBREW_PKG
  libsodium
  STATIC_LIB_NAME
  libsodium.a
  STATIC_DEFINE
  SODIUM_STATIC
  REQUIRED)
