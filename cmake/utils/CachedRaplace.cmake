include_guard(GLOBAL)

# Raplace runs on the build host, including when the application targets WASM
# or another architecture. Cargo manages source and compiler fingerprints in
# this shared host-specific target directory and serializes concurrent builds.
function(asciichat_prepare_cached_raplace result source_root)
  include("${source_root}/deps/raplace/cmake/Raplace.cmake")
  if(ASCIICHAT_RAPLACE_EXECUTABLE)
    set(${result} "${ASCIICHAT_RAPLACE_EXECUTABLE}" PARENT_SCOPE)
    return()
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
  raplace_prepare_host(
    _host PACKAGE_DIR "${source_root}/deps/raplace" TARGET_DIR
    "${DEPENDENCY_CACHE_DIR}/build/${_host_os}-${_host_arch}/raplace")
  set(${result} "${_host}" PARENT_SCOPE)
endfunction()
