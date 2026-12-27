# Reuse a system BearSSL when available; otherwise build a source-keyed copy.
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../utils/Patching.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedSource.cmake")

if(NOT PLATFORM_IOS AND NOT USE_MUSL)
  find_library(
    BEARSSL_SYSTEM_LIB
    NAMES bearssl libbearssl bearssls
    PATHS /usr/local/lib /usr/lib NO_DEFAULT_PATH)
  find_path(
    BEARSSL_SYSTEM_INC
    NAMES bearssl.h
    PATHS /usr/local/include /usr/include NO_DEFAULT_PATH)
  if(BEARSSL_SYSTEM_LIB AND BEARSSL_SYSTEM_INC)
    add_library(bearssl-archive UNKNOWN IMPORTED GLOBAL)
    set_target_properties(
      bearssl-archive
      PROPERTIES
        IMPORTED_LOCATION "${BEARSSL_SYSTEM_LIB}" INTERFACE_INCLUDE_DIRECTORIES
        "${BEARSSL_SYSTEM_INC}")
    add_library(bearssl INTERFACE)
    target_link_libraries(bearssl INTERFACE bearssl-archive)
    return()
  endif()
endif()

set(_bearssl_vendored "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/bearssl")
if(NOT EXISTS "${_bearssl_vendored}/Makefile")
  message(
    FATAL_ERROR "BearSSL source directory not found: ${_bearssl_vendored}")
endif()
asciichat_cached_source_copy(
  BEARSSL_SOURCE_DIR "${_bearssl_vendored}" bearssl PATCHES
  "${CMAKE_SOURCE_DIR}/cmake/deps/patches/bearssl-0-windows-clang.patch")

set(_bearssl_mode make)
set(_bearssl_compiler "${CMAKE_C_COMPILER}")
set(_bearssl_compiler_args "")
set(_bearssl_archiver "${CMAKE_AR}")
set(_bearssl_cflags "-fPIC")
if(WIN32 AND NOT CMAKE_C_COMPILER_ID STREQUAL "GNU")
  set(_bearssl_mode nmake)
  set(_bearssl_compiler_args "-D_CRT_SECURE_NO_WARNINGS")
  if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    function(_asciichat_patch_bearssl)
      file(MAKE_DIRECTORY "${DEPENDENCY_CACHE_BUILD_DIR}/patches/bearssl")
      file(LOCK "${DEPENDENCY_CACHE_BUILD_DIR}/patches/bearssl/.lock" GUARD
           FUNCTION TIMEOUT 1200)
      apply_patch(
        TARGET_DIR
        "${BEARSSL_SOURCE_DIR}"
        PATCH_FILE
        "${CMAKE_SOURCE_DIR}/cmake/deps/patches/bearssl-0-windows-clang.patch"
        PATCH_NUM
        0
        DESCRIPTION
        "Fix Windows+Clang header conflicts"
        ASSUME_UNCHANGED
        src/inner.h)
    endfunction()
    _asciichat_patch_bearssl()
    set(_bearssl_compiler "${ASCIICHAT_CLANG_CL_EXECUTABLE}")
    if(CMAKE_C_COMPILER_TARGET)
      string(APPEND _bearssl_compiler_args
             " --target=${CMAKE_C_COMPILER_TARGET}")
    endif()
  endif()
  set(_bearssl_make "${ASCIICHAT_NMAKE_EXECUTABLE}")
  if(ASCIICHAT_LLVM_LIB_EXECUTABLE)
    set(_bearssl_archiver "${ASCIICHAT_LLVM_LIB_EXECUTABLE}")
  else()
    set(_bearssl_archiver "${ASCIICHAT_MSVC_LIB_EXECUTABLE}")
  endif()
  if(NOT _bearssl_make OR NOT _bearssl_compiler OR NOT _bearssl_archiver)
    message(
      FATAL_ERROR
        "BearSSL requires nmake, the selected compiler, and a Windows archiver")
  endif()
  set(_bearssl_library bearssls.lib)
else()
  if(WIN32)
    find_program(_bearssl_make NAMES mingw32-make make REQUIRED)
  else()
    find_program(_bearssl_make NAMES gmake make REQUIRED)
  endif()
  set(_bearssl_library libbearssl.a)
  if(USE_MUSL)
    asciichat_musl_prepare_env(
      _bearssl_musl_env
      EXTRA_CFLAGS
        -DBR_USE_GETENTROPY=0
        -DBR_USE_URANDOM=1
        -U_FORTIFY_SOURCE
        -D_FORTIFY_SOURCE=0
        -fno-stack-protector)
    set(_bearssl_compiler "${_bearssl_musl_env_CC}")
    set(_bearssl_cflags "${_bearssl_musl_env_CFLAGS}")
    if(_bearssl_musl_env_AR)
      set(_bearssl_archiver "${_bearssl_musl_env_AR}")
    endif()
  elseif(PLATFORM_IOS)
    string(TOLOWER "${CMAKE_OSX_SYSROOT}" _bearssl_sysroot)
    if(BUILD_IOS_SIM OR _bearssl_sysroot MATCHES "iphonesimulator")
      set(_bearssl_sdk iphonesimulator)
      set(_bearssl_min_flag -mios-simulator-version-min)
    else()
      set(_bearssl_sdk iphoneos)
      set(_bearssl_min_flag -miphoneos-version-min)
    endif()
    execute_process(
      COMMAND xcrun --sdk "${_bearssl_sdk}" --show-sdk-path
      OUTPUT_VARIABLE _bearssl_sdk_path OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
    if(CMAKE_OSX_DEPLOYMENT_TARGET)
      set(_bearssl_min_version "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    else()
      set(_bearssl_min_version 16.0)
    endif()
    set(_bearssl_arches "${CMAKE_OSX_ARCHITECTURES}")
    if(NOT _bearssl_arches)
      set(_bearssl_arches arm64)
    endif()
    foreach(_bearssl_arch IN LISTS _bearssl_arches)
      string(APPEND _bearssl_cflags " -arch ${_bearssl_arch}")
    endforeach()
    string(
      APPEND _bearssl_cflags
      " -isysroot \"${_bearssl_sdk_path}\" ${_bearssl_min_flag}=${_bearssl_min_version} -DBR_USE_GETENTROPY=0 -DBR_USE_URANDOM=1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-stack-protector"
    )
  elseif(CMAKE_C_COMPILER_ID MATCHES "Clang" AND CMAKE_C_COMPILER_TARGET)
    string(APPEND _bearssl_cflags " --target=${CMAKE_C_COMPILER_TARGET}")
  endif()
endif()
if(NOT _bearssl_archiver)
  message(FATAL_ERROR "BearSSL requires an archiver")
endif()
file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/BuildBearSSL.cmake" _bearssl_script_hash)
string(
  SHA256 _bearssl_identity
  "${BEARSSL_SOURCE_DIR}|${_bearssl_mode}|${_bearssl_compiler}|${_bearssl_compiler_args}|${CMAKE_C_COMPILER_VERSION}|${_bearssl_archiver}|${_bearssl_cflags}|${CMAKE_C_FLAGS}|${CMAKE_SYSTEM_NAME}|${CMAKE_SYSTEM_PROCESSOR}|${_bearssl_script_hash}"
)
string(SUBSTRING "${_bearssl_identity}" 0 16 _bearssl_identity)
set(BEARSSL_BUILD_DIR
    "${DEPENDENCY_CACHE_BUILD_DIR}/bearssl/${_bearssl_identity}")
set(BEARSSL_LIB "${BEARSSL_BUILD_DIR}/${_bearssl_library}")
add_custom_target(
  bearssl-build
  COMMAND
    "${CMAKE_COMMAND}"
    "-DBEARSSL_SOURCE=${BEARSSL_SOURCE_DIR}"
    "-DBEARSSL_WORK=${BEARSSL_BUILD_DIR}/work"
    "-DBEARSSL_OUTPUT=${BEARSSL_LIB}"
    "-DBEARSSL_MAKE=${_bearssl_make}"
    "-DBEARSSL_COMPILER=${_bearssl_compiler}"
    "-DBEARSSL_COMPILER_ARGS=${_bearssl_compiler_args}"
    "-DBEARSSL_ARCHIVER=${_bearssl_archiver}"
    "-DBEARSSL_MODE=${_bearssl_mode}"
    "-DBEARSSL_CFLAGS=${_bearssl_cflags}"
    -P
    "${CMAKE_CURRENT_LIST_DIR}/BuildBearSSL.cmake"
  BYPRODUCTS "${BEARSSL_LIB}"
  COMMENT "Checking cached BearSSL build"
  VERBATIM)
add_library(bearssl-archive STATIC IMPORTED GLOBAL)
set_target_properties(
  bearssl-archive
  PROPERTIES
    IMPORTED_LOCATION "${BEARSSL_LIB}" INTERFACE_INCLUDE_DIRECTORIES
    "${BEARSSL_SOURCE_DIR}/inc")
add_dependencies(bearssl-archive bearssl-build)
add_library(bearssl INTERFACE)
target_link_libraries(bearssl INTERFACE bearssl-archive)
