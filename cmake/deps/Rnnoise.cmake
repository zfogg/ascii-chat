# RNNoise is an autotools project. Build it with its upstream build system and
# expose only the installed library/header to ascii-chat targets.
include(ExternalProject)

get_filename_component(
  _rnnoise_repo_root "${CMAKE_CURRENT_LIST_DIR}/../.."
  ABSOLUTE)
include("${_rnnoise_repo_root}/cmake/utils/CachedSource.cmake")
asciichat_cached_source_copy(
  ASCIICHAT_RNNOISE_SOURCE_DIR
  "${_rnnoise_repo_root}/deps/ascii-chat-deps/rnnoise" rnnoise)
set(ASCIICHAT_RNNOISE_BUILD_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/rnnoise/build")
set(ASCIICHAT_RNNOISE_INSTALL_DIR
    "${DEPENDENCY_CACHE_BUILD_DIR}/rnnoise/install")

# Reuse the centrally discovered shell.  Passing an undefined RNNOISE_SHELL
# through ExternalProject otherwise produces an empty command on Windows.
if(NOT ASCIICHAT_RNNOISE_SHELL)
  set(ASCIICHAT_RNNOISE_SHELL "${ASCIICHAT_BASH_EXECUTABLE}")
endif()

# Imported targets validate their interface include directories during CMake
# generation. RNNoise creates this directory during ExternalProject install,
# so create the empty staging directory up front as well.
file(MAKE_DIRECTORY "${ASCIICHAT_RNNOISE_INSTALL_DIR}/include")

# The Windows development environment may provide Bash without the autotools
# bootstrap tools (notably autoreconf). Build the vendored RNNoise sources
# directly there and for WASM; Unix/musl keeps the upstream autotools path
# below.
if(WIN32 OR EMSCRIPTEN)
  # Keep RNNoise's independent Ninja graph in the shared cache. Parent build
  # trees invoke it under a lock; an unchanged child graph performs no work.
  set(_rnnoise_project "${CMAKE_CURRENT_LIST_DIR}/rnnoise")
  file(SHA256 "${_rnnoise_project}/CMakeLists.txt" _rnnoise_project_hash)
  set(_rnnoise_parent_c_flags "${CMAKE_C_FLAGS}")
  if(
    WIN32
    AND
    NOT
    MINGW
    AND
    NOT
    "${CMAKE_C_FLAGS}"
    MATCHES
    "(^|[ \t])[-/]D_CRT_SECURE_NO_WARNINGS([= \t]|$)")
    string(APPEND CMAKE_C_FLAGS " -D_CRT_SECURE_NO_WARNINGS")
  endif()
  set(_rnnoise_identity
      "${_rnnoise_project_hash}|${ASCIICHAT_RNNOISE_SOURCE_DIR}|${CMAKE_GENERATOR}|${CMAKE_GENERATOR_PLATFORM}|${CMAKE_GENERATOR_TOOLSET}|${CMAKE_SYSTEM_NAME}|${CMAKE_SYSTEM_PROCESSOR}|${CMAKE_C_COMPILER}|${CMAKE_C_COMPILER_VERSION}|${CMAKE_C_COMPILER_TARGET}|${CMAKE_TOOLCHAIN_FILE}|${CMAKE_SYSROOT}|${CMAKE_BUILD_TYPE}|${CMAKE_C_STANDARD}|${CMAKE_C_FLAGS}|${CMAKE_C_FLAGS_DEBUG}|${CMAKE_C_FLAGS_RELEASE}|${CMAKE_MSVC_RUNTIME_LIBRARY}|${CMAKE_POSITION_INDEPENDENT_CODE}|${CMAKE_C_FLAGS_RELWITHDEBINFO}|${CMAKE_C_FLAGS_MINSIZEREL}|${VCPKG_TARGET_TRIPLET}|${VCPKG_HOST_TRIPLET}|${ASCIICHAT_ENABLE_SANITIZERS}"
  )
  string(SHA256 _rnnoise_identity "${_rnnoise_identity}")
  string(SUBSTRING "${_rnnoise_identity}" 0 16 _rnnoise_identity)
  set(_rnnoise_cache
      "${DEPENDENCY_CACHE_BUILD_DIR}/rnnoise/${_rnnoise_identity}")
  set(_rnnoise_binary "${_rnnoise_cache}/build")
  set(_rnnoise_archive
      "${_rnnoise_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}rnnoise${CMAKE_STATIC_LIBRARY_SUFFIX}"
  )
  file(MAKE_DIRECTORY "${_rnnoise_cache}")
  set(_rnnoise_initial_cache "${_rnnoise_cache}/initial.cmake")
  set(_rnnoise_cache_text "")
  foreach(
    _variable
    IN
    ITEMS
    CMAKE_C_COMPILER
    CMAKE_C_COMPILER_TARGET
    CMAKE_TOOLCHAIN_FILE
    CMAKE_SYSROOT
    CMAKE_BUILD_TYPE
    CMAKE_C_STANDARD
    CMAKE_C_FLAGS
    CMAKE_C_FLAGS_DEBUG
    CMAKE_C_FLAGS_RELEASE
    CMAKE_C_FLAGS_RELWITHDEBINFO
    CMAKE_C_FLAGS_MINSIZEREL
    CMAKE_MSVC_RUNTIME_LIBRARY
    CMAKE_POSITION_INDEPENDENT_CODE
    CMAKE_MAKE_PROGRAM
    DEPENDENCY_CACHE_ROOT
    VCPKG_TARGET_TRIPLET
    VCPKG_HOST_TRIPLET
    ASCIICHAT_ENABLE_SANITIZERS)
    if(DEFINED ${_variable} AND NOT "${${_variable}}" STREQUAL "")
      string(
        APPEND _rnnoise_cache_text
        "set(${_variable} [==[${${_variable}}]==] CACHE STRING \"\" FORCE)\n")
    endif()
  endforeach()
  set(CMAKE_C_FLAGS "${_rnnoise_parent_c_flags}")
  string(
    APPEND _rnnoise_cache_text
    "set(RNNOISE_SOURCE_DIR [==[${ASCIICHAT_RNNOISE_SOURCE_DIR}]==] CACHE PATH \"\" FORCE)\n"
    "set(RNNOISE_PATCHED_SOURCE_DIR [==[${DEPENDENCY_CACHE_SRC_DIR}/rnnoise/${_rnnoise_identity}]==] CACHE PATH \"\" FORCE)\n"
  )
  if(EXISTS "${_rnnoise_initial_cache}")
    file(READ "${_rnnoise_initial_cache}" _rnnoise_cached_text)
  else()
    set(_rnnoise_cached_text "")
  endif()
  if(NOT _rnnoise_cache_text STREQUAL _rnnoise_cached_text)
    file(WRITE "${_rnnoise_initial_cache}" "${_rnnoise_cache_text}")
  endif()
  add_custom_target(
    rnnoise-build
    COMMAND
      "${CMAKE_COMMAND}"
      "-DCACHED_DEPENDENCY_SOURCE=${_rnnoise_project}"
      "-DCACHED_DEPENDENCY_BUILD=${_rnnoise_binary}"
      "-DCACHED_DEPENDENCY_GENERATOR=${CMAKE_GENERATOR}"
      "-DCACHED_DEPENDENCY_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
      "-DCACHED_DEPENDENCY_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
      "-DCACHED_DEPENDENCY_INIT=${_rnnoise_initial_cache}"
      "-DCACHED_DEPENDENCY_TARGET=rnnoise"
      "-DCACHED_DEPENDENCY_CONFIG=${CMAKE_BUILD_TYPE}"
      -P
      "${_rnnoise_repo_root}/cmake/utils/BuildCachedDependency.cmake"
    BYPRODUCTS "${_rnnoise_archive}"
    COMMENT "Checking cached RNNoise build"
    VERBATIM)
  add_library(rnnoise STATIC IMPORTED GLOBAL)
  set_target_properties(
    rnnoise
    PROPERTIES
      IMPORTED_LOCATION "${_rnnoise_archive}" INTERFACE_INCLUDE_DIRECTORIES
      "${ASCIICHAT_RNNOISE_SOURCE_DIR}/include;${ASCIICHAT_RNNOISE_SOURCE_DIR}/src"
  )
  add_dependencies(rnnoise rnnoise-build)
  return()
endif()

if(NOT ASCIICHAT_RNNOISE_SHELL)
  find_program(ASCIICHAT_RNNOISE_SHELL NAMES bash sh REQUIRED)
endif()
if(NOT ASCIICHAT_RNNOISE_MAKE)
  find_program(ASCIICHAT_RNNOISE_MAKE NAMES make gmake REQUIRED)
endif()
if(NOT ASCIICHAT_BASH_EXECUTABLE OR NOT ASCIICHAT_MAKE_EXECUTABLE)
  message(
    FATAL_ERROR
      "RNNoise requires bash/sh and make to follow its upstream autotools build"
  )
endif()

# RNNoise is an internal dependency. Build it statically even when the main
# application is shared; this avoids autotools' GNU/Windows DLL export flags
# and keeps the dependency inside asciichat's shared library.
set(_rnnoise_library_type STATIC)
if(WIN32)
  set(_rnnoise_library "${ASCIICHAT_RNNOISE_INSTALL_DIR}/lib/rnnoise.lib")
else()
  set(_rnnoise_library "${ASCIICHAT_RNNOISE_INSTALL_DIR}/lib/librnnoise.a")
endif()

set(_rnnoise_cc_args)
if(WIN32)
  set(_rnnoise_cc_wrapper "${CMAKE_CURRENT_BINARY_DIR}/rnnoise-clang.sh")
  configure_file(
    "${CMAKE_SOURCE_DIR}/cmake/utils/RnnoiseClang.sh.in"
    "${_rnnoise_cc_wrapper}"
    @ONLY)
  file(CHMOD "${_rnnoise_cc_wrapper}" PERMISSIONS OWNER_READ OWNER_WRITE
       OWNER_EXECUTE)
  set(_rnnoise_cc "${_rnnoise_cc_wrapper}")
  list(APPEND _rnnoise_cc_args -DRNNOISE_CC=${_rnnoise_cc})
elseif(USE_MUSL)
  asciichat_musl_prepare_env(_rnnoise_musl_env USE_WRAPPER)
  list(
    APPEND
    _rnnoise_cc_args
    "-DRNNOISE_CC=${_rnnoise_musl_env_CC}"
    "-DRNNOISE_CFLAGS=${_rnnoise_musl_env_CFLAGS}"
    "-DRNNOISE_LDFLAGS=${_rnnoise_musl_env_LDFLAGS}"
    "-DRNNOISE_HOST=${MUSL_TARGET}")
elseif(CMAKE_C_COMPILER_ID STREQUAL "Clang")
  list(APPEND _rnnoise_cc_args -DRNNOISE_CC=${ASCIICHAT_CLANG_EXECUTABLE})
endif()

if(WIN32)
  # Do not add the ELF-only -fPIC flag to the native Windows autotools build,
  # and prevent a stale process-level CFLAGS value from being forwarded.
  set(ENV{CFLAGS} "")
  set(_rnnoise_build_command
      "${CMAKE_COMMAND}"
      -E
      env
      "CFLAGS=-DM_PI=3.14159265358979323846"
      "MSYS_NO_PATHCONV=1"
      "${ASCIICHAT_MAKE_EXECUTABLE}"
      -C
      "${ASCIICHAT_RNNOISE_BUILD_DIR}")
else()
  if(NOT ASCIICHAT_RNNOISE_MAKE)
    find_program(ASCIICHAT_RNNOISE_MAKE make REQUIRED)
  endif()
  set(_rnnoise_build_command "${ASCIICHAT_MAKE_EXECUTABLE}" -C
      "${ASCIICHAT_RNNOISE_BUILD_DIR}")
endif()

externalproject_add(
  rnnoise-build
  SOURCE_DIR "${ASCIICHAT_RNNOISE_SOURCE_DIR}"
  BINARY_DIR "${ASCIICHAT_RNNOISE_BUILD_DIR}"
  PREFIX "${DEPENDENCY_CACHE_BUILD_DIR}/rnnoise/project"
  STAMP_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/rnnoise/stamps"
  CONFIGURE_COMMAND
    "${CMAKE_COMMAND}"
    -DRNNOISE_SOURCE_DIR=${ASCIICHAT_RNNOISE_SOURCE_DIR}
    -DRNNOISE_BINARY_DIR=${ASCIICHAT_RNNOISE_BUILD_DIR}
    -DRNNOISE_INSTALL_DIR=${ASCIICHAT_RNNOISE_INSTALL_DIR}
    -DRNNOISE_SHELL=${ASCIICHAT_RNNOISE_SHELL}
    -DRNNOISE_WINDOWS=${WIN32}
    -DRNNOISE_LLVM_LIB=${ASCIICHAT_LLVM_LIB_EXECUTABLE}
    ${_rnnoise_cc_args}
    -DRNNOISE_SHARED=OFF
    -P
    "${CMAKE_SOURCE_DIR}/cmake/utils/ConfigureRnnoise.cmake"
    # configure/autogen has already generated aclocal.m4; prevent make from
    # requiring the exact Automake version used by the source checkout.
  BUILD_COMMAND
    "${CMAKE_COMMAND}"
    -E
    touch
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/aclocal.m4"
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/Makefile.in"
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/configure"
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/config.h.in"
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/config.status"
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/Makefile"
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/config.h"
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/stamp-h1"
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/rnnoise.pc"
    "${ASCIICHAT_RNNOISE_BUILD_DIR}/rnnoise-uninstalled.pc"
  COMMAND
    "${CMAKE_COMMAND}"
    -E
    env
    "MAKEFLAGS=-o aclocal.m4 -o Makefile.in -o configure -o config.h.in"
    "MSYS_NO_PATHCONV=1"
    "${ASCIICHAT_RNNOISE_MAKE}"
    -o
    aclocal.m4
    -o
    Makefile.in
    -o
    configure
    -o
    config.h.in
    -C
    "${ASCIICHAT_RNNOISE_BUILD_DIR}"
  INSTALL_COMMAND
    "${ASCIICHAT_RNNOISE_MAKE}" -C "${ASCIICHAT_RNNOISE_BUILD_DIR}" install
  COMMAND
    "${CMAKE_COMMAND}" -DRNNOISE_BUILD_DIR=${ASCIICHAT_RNNOISE_BUILD_DIR}
    -DRNNOISE_INSTALL_DIR=${ASCIICHAT_RNNOISE_INSTALL_DIR}
    -DRNNOISE_LLVM_LIB=${ASCIICHAT_LLVM_LIB_EXECUTABLE} -P
    "${CMAKE_SOURCE_DIR}/cmake/utils/InstallRnnoise.cmake"
  BUILD_BYPRODUCTS "${_rnnoise_library}"
  BUILD_ALWAYS FALSE
  UPDATE_COMMAND ""
  TEST_COMMAND ""
  INSTALL_DIR "${ASCIICHAT_RNNOISE_INSTALL_DIR}")

add_library(rnnoise ${_rnnoise_library_type} IMPORTED GLOBAL)
set_target_properties(
  rnnoise
  PROPERTIES
    IMPORTED_LOCATION "${_rnnoise_library}" INTERFACE_INCLUDE_DIRECTORIES
    "${ASCIICHAT_RNNOISE_INSTALL_DIR}/include")
if(_rnnoise_import_library)
  set_target_properties(
    rnnoise
    PROPERTIES IMPORTED_IMPLIB "${_rnnoise_import_library}")
endif()
add_dependencies(rnnoise rnnoise-build)

unset(_rnnoise_library_type)
unset(_rnnoise_library)
unset(_rnnoise_import_library)
unset(_rnnoise_cc_args)
unset(_rnnoise_cc_wrapper)
unset(_rnnoise_build_command)
