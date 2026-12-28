# =============================================================================
# Recast source transformation dependency
# =============================================================================

set(ASCIICHAT_RECAST_MIN_VERSION "0.2.0")
option(
  ASCIICHAT_USE_INSTALLED_RECAST
  "Use an installed recast executable when it meets ASCIICHAT_RECAST_MIN_VERSION"
  ON)

function(asciichat_check_recast_version executable min_version out_ok
         out_version)
  set(_ok FALSE)
  set(_ver "")
  if(executable AND EXISTS "${executable}")
    execute_process(
      COMMAND "${executable}" --version
      OUTPUT_VARIABLE _out
      ERROR_VARIABLE _err
      RESULT_VARIABLE _rc
      OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(_rc EQUAL 0 AND _out MATCHES "recast[ \t]+([0-9]+\\.[0-9]+\\.[0-9]+)")
      set(_ver "${CMAKE_MATCH_1}")
      if(_ver VERSION_GREATER_EQUAL "${min_version}")
        set(_ok TRUE)
      endif()
    endif()
  endif()
  set(${out_ok} "${_ok}" PARENT_SCOPE)
  set(${out_version} "${_ver}" PARENT_SCOPE)
endfunction()

if(RECAST_SOURCE_ROOT)
  set(_asciichat_recast_repo_root "${RECAST_SOURCE_ROOT}")
else()
  set(_asciichat_recast_repo_root "${CMAKE_SOURCE_DIR}")
endif()
include("${_asciichat_recast_repo_root}/deps/recast/Recast.cmake")
include("${_asciichat_recast_repo_root}/cmake/utils/HostTools.cmake")
include(ExternalProject)

if(NOT ASCIICHAT_LLVM_DEV_ROOT AND DEFINED ENV{ASCIICHAT_LLVM_DEV_ROOT})
  set(ASCIICHAT_LLVM_DEV_ROOT "$ENV{ASCIICHAT_LLVM_DEV_ROOT}")
endif()
if(MSVC)
  # Native MSVC uses Recast for defer transformation. Keep all Recast
  # discovery and tool paths in this dependency module, not the compiler
  # module; compiler setup should only configure MSVC itself.
  if(NOT ASCIICHAT_LLVM_DEV_ROOT)
    set(ASCIICHAT_LLVM_DEV_ROOT "${DEPENDENCY_CACHE_ROOT}/llvm-dev-23.1.3")
  endif()
  set(RECAST_LLVM_DEV_ROOT "${ASCIICHAT_LLVM_DEV_ROOT}"
      CACHE PATH "LLVM development root for the native Recast host" FORCE)
  set(RECAST_BACKEND NATIVE CACHE STRING "Recast transformer backend" FORCE)
  set(RECAST_TOOL_ROOT "${CMAKE_SOURCE_DIR}/deps/recast"
      CACHE PATH "Recast source tree" FORCE)
elseif(NOT ASCIICHAT_LLVM_DEV_ROOT)
  # Do not retain the Windows fallback in a Unix build tree; Recast must use
  # its normal host LLVM discovery unless an explicit root was supplied.
  unset(RECAST_LLVM_DEV_ROOT CACHE)
  unset(RECAST_LLVM_DEV_ROOT)
endif()

# Musl is a target toolchain. Recast itself is a host-side source transformer
# and must be built with the runner's native compiler and shared libclang when
# no suitable installed host executable is available.
set(_asciichat_managed_recast FALSE)
if(RECAST_NATIVE_BINARY AND DEPENDENCY_CACHE_ROOT)
  cmake_path(
    IS_PREFIX DEPENDENCY_CACHE_ROOT "${RECAST_NATIVE_BINARY}"
    NORMALIZE _asciichat_managed_recast)
endif()

set(_asciichat_need_recast_host_build TRUE)
if(RECAST_NATIVE_BINARY
   AND EXISTS "${RECAST_NATIVE_BINARY}" AND NOT _asciichat_managed_recast)
  asciichat_check_recast_version(
    "${RECAST_NATIVE_BINARY}" "${ASCIICHAT_RECAST_MIN_VERSION}" _explicit_ok
    _explicit_ver)
  if(NOT _explicit_ok)
    set(_found_desc "${_explicit_ver}")
    if(NOT _found_desc)
      set(_found_desc "unknown version")
    endif()
    message(
      FATAL_ERROR
        "RECAST_NATIVE_BINARY ('${RECAST_NATIVE_BINARY}') is ${_found_desc}, "
        "which does not meet the minimum required recast version ${ASCIICHAT_RECAST_MIN_VERSION}."
    )
  endif()
  message(
    STATUS
      "Using configured recast ${_explicit_ver}: ${RECAST_NATIVE_BINARY}")
  set(_asciichat_need_recast_host_build FALSE)
elseif(ASCIICHAT_USE_INSTALLED_RECAST)
  set(_recast_hints)
  if(CMAKE_HOST_WIN32)
    if(DEFINED ENV{USERPROFILE} AND NOT "$ENV{USERPROFILE}" STREQUAL "")
      list(APPEND _recast_hints "$ENV{USERPROFILE}/bin")
    endif()
    if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
      list(APPEND _recast_hints "$ENV{HOME}/bin")
    endif()
  else()
    if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
      list(APPEND _recast_hints "$ENV{HOME}/.local/bin")
    endif()
  endif()
  find_program(
    _installed_recast
    NAMES recast
    HINTS ${_recast_hints}
    NO_CMAKE_FIND_ROOT_PATH NO_CACHE)
  if(_installed_recast)
    asciichat_check_recast_version(
      "${_installed_recast}" "${ASCIICHAT_RECAST_MIN_VERSION}" _installed_ok
      _installed_ver)
    if(_installed_ok)
      message(
        STATUS "Using installed recast ${_installed_ver}: ${_installed_recast}")
      set(RECAST_NATIVE_BINARY "${_installed_recast}"
          CACHE FILEPATH "Native host Recast executable" FORCE)
      set(_asciichat_need_recast_host_build FALSE)
    else()
      set(_found_desc "${_installed_ver}")
      if(NOT _found_desc)
        set(_found_desc "unknown version")
      endif()
      message(
        STATUS
          "Installed recast at ${_installed_recast} (${_found_desc}) is below minimum "
          "${ASCIICHAT_RECAST_MIN_VERSION}; building bundled deps/recast")
    endif()
  endif()
endif()

if(_asciichat_need_recast_host_build)
  if(MSVC)
    find_program(_recast_python python3 python REQUIRED)
    find_file(
      _recast_libclang libclang.dll
      PATHS
        "$ENV{USERPROFILE}/scoop/apps/llvm/current/bin"
        "C:/Program Files/LLVM/bin"
      REQUIRED)
    set(RECAST_PYTHON_COMMAND "${_recast_python}"
        CACHE FILEPATH "Recast Python interpreter" FORCE)
    set(RECAST_LIBCLANG_PATH "${_recast_libclang}"
        CACHE FILEPATH "libclang shared library" FORCE)
  endif()
  # Use the same LLVM installation as the main build for the host tool.
  # Do not let PATH select an older clang++ or GCC.
  asciichat_host_toolchain(_recast_host_cc _recast_host_cxx _recast_host_cache)
  # Keep host-tool caches separate across generators. CMake refuses to
  # reuse a build directory configured by a different generator, and
  # developers commonly keep both Visual Studio and Ninja MSVC builds.
  string(MAKE_C_IDENTIFIER "${CMAKE_GENERATOR}" _recast_host_generator)
  string(TOLOWER "${_recast_host_generator}" _recast_host_generator)
  include("${_asciichat_recast_repo_root}/cmake/utils/CachedSource.cmake")
  asciichat_cached_source_copy(
    _recast_host_source "${_asciichat_recast_repo_root}/deps/recast" recast)
  string(SHA256 _recast_host_source_key "${_recast_host_source}")
  string(SUBSTRING "${_recast_host_source_key}" 0 12 _recast_host_source_key)
  set(_recast_host_build
      "${_recast_host_cache}/recast/${_recast_host_generator}/llvm23-v3/${_recast_host_source_key}/build"
  )
  if(EXISTS "${_asciichat_recast_repo_root}/deps/cmake-utils/CxxApi.cmake")
    set(_recast_cmake_utils_source
        "${_asciichat_recast_repo_root}/deps/cmake-utils")
  else()
    set(_recast_cmake_utils_source
        "${DEPENDENCY_CACHE_SRC_DIR}/cmake-utils/21fbbab5ae83")
    dependency_cache_declare(
      recast_cmake_utils
      SOURCE_DIR
      "${_recast_cmake_utils_source}"
      BINARY_DIR
      "${DEPENDENCY_CACHE_BUILD_DIR}/cmake-utils/recast"
      GIT_REPOSITORY
      https://github.com/zfogg/cmake-utils.git
      GIT_TAG
      21fbbab5ae83fb6002c3e57c768707192b5d75de)
    dependency_cache_populate(recast_cmake_utils)
  endif()
  set(_recast_host_link_flags)
  if(
    APPLE
    AND
    EXISTS
    "/usr/bin/clang++"
    AND
    NOT
    _recast_host_cxx
    MATCHES
    "^(/opt/homebrew|/usr/local)")
    # Downloaded LLVM tarballs ship libclang.dylib linked against system libc++,
    # while their static libc++.a conflicts if mixed; use AppleClang for recast.
    set(_recast_host_cc "/usr/bin/clang")
    set(_recast_host_cxx "/usr/bin/clang++")
  endif()
  asciichat_host_linker_cmake_args(_recast_host_linker_cmake_args)
  if(UNIX AND NOT APPLE)
    set(_recast_host_link_flags)
    # Ubuntu's shared libLLVM exposes optional backends whose
    # dependencies are not encoded as transitive linker inputs.
    # Recast is a host tool, so link those host libraries explicitly;
    # these flags never enter the target (musl) build.
    set(_recast_host_system_library_paths
        "/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}"
        "/lib/${CMAKE_LIBRARY_ARCHITECTURE}" /usr/lib /lib)
    foreach(
      _recast_host_link_library
      IN
      ITEMS
      ffi
      z3
      z
      zstd
      xml2
      tinfo
      icuuc
      icudata)
      unset(_recast_host_link_path CACHE)
      find_library(
        _recast_host_link_path
        NAMES "${_recast_host_link_library}"
        PATHS ${_recast_host_system_library_paths} NO_DEFAULT_PATH)
      if(_recast_host_link_path)
        string(APPEND _recast_host_link_flags " ${_recast_host_link_path}")
      endif()
    endforeach()
    foreach(_recast_host_link_library IN ITEMS edit bsd md)
      unset(_recast_host_link_path CACHE)
      find_library(
        _recast_host_link_path
        NAMES "${_recast_host_link_library}"
        PATHS ${_recast_host_system_library_paths} NO_DEFAULT_PATH)
      if(_recast_host_link_path)
        string(APPEND _recast_host_link_flags " ${_recast_host_link_path}")
      endif()
    endforeach()
  endif()
  if(APPLE)
    string(APPEND _recast_host_link_flags " -lc++ -lc++abi")
  endif()
  set(_recast_host_build_command "${CMAKE_COMMAND}" --build "<BINARY_DIR>"
      --target recast)
  set(_recast_llvm_args)
  if(RECAST_LLVM_DEV_ROOT)
    list(APPEND _recast_llvm_args
         "-DRECAST_LLVM_DEV_ROOT:PATH=${RECAST_LLVM_DEV_ROOT}")
  endif()
  if(CMAKE_CONFIGURATION_TYPES AND CMAKE_BUILD_TYPE)
    list(APPEND _recast_host_build_command --config "${CMAKE_BUILD_TYPE}")
    set(_recast_host_binary
        "${_recast_host_build}/bin/${CMAKE_BUILD_TYPE}/recast${CMAKE_EXECUTABLE_SUFFIX}"
    )
  else()
    set(_recast_host_binary
        "${_recast_host_build}/bin/recast${CMAKE_EXECUTABLE_SUFFIX}")
  endif()
  externalproject_add(
    recast-host
    SOURCE_DIR "${_recast_host_source}"
    BINARY_DIR "${_recast_host_build}"
    PREFIX
      "${_recast_host_cache}/recast/${_recast_host_generator}/llvm23-v3/${_recast_host_source_key}/metadata"
    CMAKE_ARGS
      -G
      Ninja
      "-DRECAST_HOST_CXX=${_recast_host_cxx}"
      "-DCMAKE_C_COMPILER=${_recast_host_cc}"
      "-DCMAKE_CXX_COMPILER=${_recast_host_cxx}"
      "-DCMAKE_EXE_LINKER_FLAGS=${_recast_host_link_flags}"
      ${_recast_host_linker_cmake_args}
      "-DRECAST_DEPS_CACHE_DIR:PATH=${DEPENDENCY_CACHE_ROOT}"
      "-DFETCHCONTENT_SOURCE_DIR_RECAST_CMAKE_UTILS:PATH=${_recast_cmake_utils_source}"
      "-DRECAST_LLVM_DEV_ROOT:PATH=${ASCIICHAT_LLVM_DEV_ROOT}"
      ${_recast_llvm_args}
      -DASCIICHAT_RECAST_HOST_LINK_REV=7
      -DRECAST_BUILD_DOCS=OFF
      -DBUILD_TESTING=OFF
      -DRECAST_STATIC_LIBCLANG=OFF
    BUILD_COMMAND ${_recast_host_build_command}
    BUILD_ALWAYS TRUE
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${_recast_host_binary}"
    USES_TERMINAL_CONFIGURE USES_TERMINAL_BUILD)
  externalproject_add_step(
    recast-host verify-version
    COMMAND "${_recast_host_binary}" --version
    DEPENDEES build
    ALWAYS TRUE
    USES_TERMINAL)
  set(RECAST_NATIVE_BINARY "${_recast_host_binary}"
      CACHE
        FILEPATH
        "Native host Recast executable used for musl source transformation"
        FORCE)
endif()
if(NOT TARGET recast-native)
  add_executable(recast-native IMPORTED GLOBAL)
  set_target_properties(
    recast-native
    PROPERTIES IMPORTED_LOCATION "${RECAST_NATIVE_BINARY}")
  if(TARGET recast-host)
    add_dependencies(recast-native recast-host)
  endif()
endif()
