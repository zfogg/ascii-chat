include_guard(GLOBAL)

set(ASCIICHAT_RAPLACE_MIN_VERSION "0.2.0")
option(
  ASCIICHAT_USE_INSTALLED_RAPLACE
  "Use an installed raplace executable when it meets ASCIICHAT_RAPLACE_MIN_VERSION"
  ON)

function(asciichat_check_raplace_version executable min_version out_ok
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
    if(_rc EQUAL 0 AND _out MATCHES "raplace[ \t]+([0-9]+\\.[0-9]+\\.[0-9]+)")
      set(_ver "${CMAKE_MATCH_1}")
      if(_ver VERSION_GREATER_EQUAL "${min_version}")
        set(_ok TRUE)
      endif()
    endif()
  endif()
  set(${out_ok} "${_ok}" PARENT_SCOPE)
  set(${out_version} "${_ver}" PARENT_SCOPE)
endfunction()

# Raplace runs on the build host, including when the application targets WASM
# or another architecture. Prefer an installed host executable meeting the
# minimum version; otherwise build the bundled submodule into the shared host
# dependency cache.
function(asciichat_prepare_cached_raplace result source_root)
  include("${source_root}/deps/raplace/cmake/Raplace.cmake")
  if(ASCIICHAT_RAPLACE_EXECUTABLE)
    asciichat_check_raplace_version(
      "${ASCIICHAT_RAPLACE_EXECUTABLE}" "${ASCIICHAT_RAPLACE_MIN_VERSION}"
      _explicit_ok _explicit_ver)
    if(NOT _explicit_ok)
      set(_found_desc "${_explicit_ver}")
      if(NOT _found_desc)
        set(_found_desc "unknown version")
      endif()
      message(
        FATAL_ERROR
          "ASCIICHAT_RAPLACE_EXECUTABLE ('${ASCIICHAT_RAPLACE_EXECUTABLE}') is ${_found_desc}, "
          "which does not meet the minimum required raplace version ${ASCIICHAT_RAPLACE_MIN_VERSION}."
      )
    endif()
    set(${result} "${ASCIICHAT_RAPLACE_EXECUTABLE}" PARENT_SCOPE)
    return()
  endif()

  if(ASCIICHAT_USE_INSTALLED_RAPLACE)
    set(_raplace_hints)
    if(CMAKE_HOST_WIN32)
      if(DEFINED ENV{USERPROFILE} AND NOT "$ENV{USERPROFILE}" STREQUAL "")
        list(APPEND _raplace_hints "$ENV{USERPROFILE}/bin")
      endif()
      if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
        list(APPEND _raplace_hints "$ENV{HOME}/bin")
      endif()
    else()
      if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
        list(APPEND _raplace_hints "$ENV{HOME}/.local/bin")
      endif()
    endif()
    find_program(
      _installed_raplace
      NAMES raplace
      HINTS ${_raplace_hints}
      NO_CMAKE_FIND_ROOT_PATH NO_CACHE)
    if(_installed_raplace)
      asciichat_check_raplace_version(
        "${_installed_raplace}" "${ASCIICHAT_RAPLACE_MIN_VERSION}"
        _installed_ok _installed_ver)
      if(_installed_ok)
        message(
          STATUS
            "Using installed raplace ${_installed_ver}: ${_installed_raplace}")
        set(${result} "${_installed_raplace}" PARENT_SCOPE)
        return()
      endif()
      set(_found_desc "${_installed_ver}")
      if(NOT _found_desc)
        set(_found_desc "unknown version")
      endif()
      message(
        STATUS
          "Installed raplace at ${_installed_raplace} (${_found_desc}) is below minimum "
          "${ASCIICHAT_RAPLACE_MIN_VERSION}; building bundled deps/raplace")
    endif()
  endif()

  if(NOT DEPENDENCY_CACHE_DIR)
    message(
      FATAL_ERROR "The dependency cache must be initialized before Raplace")
  endif()
  cmake_host_system_information(RESULT _host_arch QUERY OS_PLATFORM)
  string(TOLOWER "${_host_arch}" _host_arch)
  if(_host_arch MATCHES "^(x86_64|amd64)$")
    set(_host_arch amd64)
  elseif(_host_arch MATCHES "^(aarch64|arm64)$")
    set(_host_arch arm64)
  endif()
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(_host_os macOS)
  else()
    set(_host_os "${CMAKE_HOST_SYSTEM_NAME}")
  endif()
  string(REGEX REPLACE "[^a-z0-9_.-]" "-" _host_arch "${_host_arch}")

  # Link the host Raplace Rust binary with the fastest available host linker
  # (wild/mold/lld via clang) when the caller has not overridden Cargo's linker.
  set(_raplace_saved_rustflags_set FALSE)
  set(_raplace_saved_linker_set FALSE)
  set(_raplace_cargo_env_prefix "")
  if(NOT CMAKE_HOST_WIN32)
    include("${source_root}/cmake/utils/HostTools.cmake")
    asciichat_host_linker(_raplace_ld_type _raplace_ld_flag _raplace_ld_path)
    find_program(_raplace_clang NAMES clang clang-23 clang-22 clang-21)
    if(_raplace_clang
       AND _raplace_ld_flag AND _raplace_ld_type MATCHES "^(WILD|MOLD|LLD)$")
      if(CMAKE_HOST_APPLE)
        if(_host_arch STREQUAL "arm64")
          set(_raplace_cargo_env_prefix "CARGO_TARGET_AARCH64_APPLE_DARWIN")
        elseif(_host_arch STREQUAL "amd64")
          set(_raplace_cargo_env_prefix "CARGO_TARGET_X86_64_APPLE_DARWIN")
        endif()
      elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
        if(_host_arch STREQUAL "amd64")
          set(_raplace_cargo_env_prefix "CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU")
        elseif(_host_arch STREQUAL "arm64")
          set(_raplace_cargo_env_prefix "CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU"
          )
        endif()
      endif()
      if(_raplace_cargo_env_prefix
         AND NOT DEFINED ENV{${_raplace_cargo_env_prefix}_LINKER})
        set(_raplace_linker_var "${_raplace_cargo_env_prefix}_LINKER")
        set(_raplace_rustflags_var "${_raplace_cargo_env_prefix}_RUSTFLAGS")
        if(DEFINED ENV{${_raplace_rustflags_var}})
          set(_raplace_saved_rustflags_set TRUE)
          set(_raplace_saved_rustflags "$ENV{${_raplace_rustflags_var}}")
        endif()
        set(_raplace_saved_linker_set TRUE)
        set(ENV{${_raplace_linker_var}} "${_raplace_clang}")
        if(_raplace_saved_rustflags_set)
          set(ENV{${_raplace_rustflags_var}}
              "${_raplace_saved_rustflags} -C link-arg=${_raplace_ld_flag}")
        else()
          set(ENV{${_raplace_rustflags_var}} "-C link-arg=${_raplace_ld_flag}")
        endif()
      endif()
    endif()
    unset(_raplace_clang CACHE)
  endif()

  raplace_prepare_host(
    _host PACKAGE_DIR "${source_root}/deps/raplace" TARGET_DIR
    "${DEPENDENCY_CACHE_DIR}/build/${_host_os}-${_host_arch}/raplace")

  if(_raplace_saved_linker_set)
    unset(ENV{${_raplace_linker_var}})
    if(_raplace_saved_rustflags_set)
      set(ENV{${_raplace_rustflags_var}} "${_raplace_saved_rustflags}")
    else()
      unset(ENV{${_raplace_rustflags_var}})
    endif()
  endif()
  set(${result} "${_host}" PARENT_SCOPE)
endfunction()
