include_guard(GLOBAL)

include(
  "${CMAKE_CURRENT_LIST_DIR}/../../deps/cmake-utils/build_system/HostLinker.cmake"
)

# Host tools must never inherit the target sysroot or musl linker flags.
function(asciichat_host_toolchain out_c out_cxx out_cache)
  if(NOT ASCIICHAT_CLANG_EXECUTABLE)
    find_program(
      ASCIICHAT_CLANG_EXECUTABLE
      NAMES clang-23 clang-22 clang-21 clang
      REQUIRED)
  endif()
  if(NOT ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE)
    find_program(
      ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE
      NAMES clang++-23 clang++-22 clang++-21 clang++
      REQUIRED)
  endif()
  set(${out_c} "${ASCIICHAT_CLANG_EXECUTABLE}" PARENT_SCOPE)
  set(${out_cxx} "${ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE}" PARENT_SCOPE)
  set(${out_cache} "${DEPENDENCY_CACHE_BUILD_DIR}/host-tools" PARENT_SCOPE)
endfunction()

# Delegate host-tool linker selection to
# cmake-utils/build_system/HostLinker.cmake.
function(asciichat_host_linker out_type out_flag out_path)
  cmake_utils_host_linker(_type _flag _path)
  set(${out_type} "${_type}" PARENT_SCOPE)
  set(${out_flag} "${_flag}" PARENT_SCOPE)
  set(${out_path} "${_path}" PARENT_SCOPE)
endfunction()

function(asciichat_host_linker_cmake_args out_args)
  cmake_utils_host_linker_cmake_args(_args)
  set(${out_args} "${_args}" PARENT_SCOPE)
endfunction()
