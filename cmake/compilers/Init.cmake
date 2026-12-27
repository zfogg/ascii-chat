include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/Common.cmake")

# Windows Clang uses the same vcpkg dependency source as MSVC when vcpkg is
# installed. Keep this in compiler initialization so the Clang presets remain
# usable on Linux with system packages and do not inherit a disabled preset.
if(WIN32 AND DEFINED ENV{VCPKG_ROOT} AND NOT DEFINED USE_VCPKG)
  set(USE_VCPKG ON CACHE BOOL "Use vcpkg for Windows compiler dependencies")
endif()

# CMake normally consumes CC/CXX inside project(); select them before our
# project-specific compiler initialization too, including driver arguments.
foreach(_language C CXX)
  if(_language STREQUAL "C")
    set(_env_name CC)
  else()
    set(_env_name CXX)
  endif()
  if(NOT CMAKE_${_language}_COMPILER AND NOT "$ENV{${_env_name}}" STREQUAL "")
    separate_arguments(_env_compiler NATIVE_COMMAND "$ENV{${_env_name}}")
    list(POP_FRONT _env_compiler _env_program)
    set(CMAKE_${_language}_COMPILER "${_env_program}"
        CACHE FILEPATH "Compiler from environment")
    if(_env_compiler)
      list(JOIN _env_compiler " " _env_arguments)
      set(CMAKE_${_language}_COMPILER_ARG1 "${_env_arguments}"
          CACHE STRING "Compiler arguments")
    endif()
  endif()
endforeach()
# The native MSVC setup can discover Visual Studio even when the caller is
# not already in a developer prompt. Seed its family without overriding CC.
if(CMAKE_UTILS_COMPILER STREQUAL "MSVC"
   AND NOT CMAKE_C_COMPILER AND "$ENV{CC}" STREQUAL "")
  set(CMAKE_C_COMPILER cl CACHE FILEPATH "MSVC C compiler")
  if(NOT CMAKE_CXX_COMPILER AND "$ENV{CXX}" STREQUAL "")
    set(CMAKE_CXX_COMPILER cl CACHE FILEPATH "MSVC C++ compiler")
  endif()
  if(NOT CMAKE_UTILS_LINKER OR CMAKE_UTILS_LINKER STREQUAL "AUTO")
    set(CMAKE_UTILS_LINKER MSVC)
  endif()
endif()
if(USE_MUSL AND NOT CMAKE_UTILS_LINKER_ORDER)
  set(CMAKE_UTILS_LINKER_ORDER "MATCHING;SYSTEM;LD"
      CACHE
        STRING "Musl linker preference (avoid gold --no-dynamic-linker)" FORCE)
elseif(APPLE AND NOT CMAKE_UTILS_LINKER_ORDER)
  set(CMAKE_UTILS_LINKER_ORDER "SYSTEM;LD"
      CACHE
        STRING
          "Prefer Apple ld on macOS (ld64.lld + ThinLTO corrupts __DATA)"
          FORCE)
elseif(NOT WIN32 AND NOT CMAKE_UTILS_LINKER_ORDER)
  set(CMAKE_UTILS_LINKER_ORDER "WILD;MOLD;LLVM;MATCHING;SYSTEM;LD"
      CACHE STRING "Prefer wild, then mold, with lld fallback on Unix" FORCE)
endif()
include("${CMAKE_SOURCE_DIR}/deps/cmake-utils/build_system/Multiple.cmake")
# ascii-chat's vcpkg wrapper selects dependency packages rather than a
# compiler. Allow the shared native selection before vcpkg loads, unless the
# caller supplied a chainloaded target toolchain.
set(_asciichat_native_vcpkg FALSE)
if(CMAKE_TOOLCHAIN_FILE AND NOT VCPKG_CHAINLOAD_TOOLCHAIN_FILE)
  get_filename_component(
    _asciichat_toolchain_path "${CMAKE_TOOLCHAIN_FILE}"
    ABSOLUTE
    BASE_DIR "${CMAKE_SOURCE_DIR}")
  if(_asciichat_toolchain_path STREQUAL
     "${CMAKE_SOURCE_DIR}/cmake/toolchains/Vcpkg.cmake")
    set(_asciichat_native_vcpkg TRUE)
  endif()
endif()
if(_asciichat_native_vcpkg)
  set(_asciichat_saved_toolchain "${CMAKE_TOOLCHAIN_FILE}")
  set(CMAKE_TOOLCHAIN_FILE "")
  cmake_utils_select_build_system()
  set(CMAKE_TOOLCHAIN_FILE "${_asciichat_saved_toolchain}")
else()
  cmake_utils_select_build_system()
endif()

if(NOT _ASCIICHAT_PRE_PROJECT_COMPILER)
  # Configure presets may provide CMAKE_C_COMPILER before project().  Use
  # that native CMake variable as the explicit compiler selection when it is
  # available; compiler IDs are populated only after project().
  get_filename_component(
    _asciichat_requested_compiler "${CMAKE_C_COMPILER}"
    NAME)
  string(TOLOWER "${_asciichat_requested_compiler}"
         _asciichat_requested_compiler)
  if(_asciichat_requested_compiler MATCHES "^cl([.]exe)?$")
    set(_ASCIICHAT_PRE_PROJECT_COMPILER MSVC)
  elseif(_asciichat_requested_compiler MATCHES "(^|[-])gcc(-[0-9]+)?([.]exe)?$")
    set(_ASCIICHAT_PRE_PROJECT_COMPILER GCC)
  elseif(_asciichat_requested_compiler MATCHES
         "^(clang(-[0-9]+)?|clang-cl)([.]exe)?$")
    set(_ASCIICHAT_PRE_PROJECT_COMPILER CLANG)
    if(_asciichat_requested_compiler MATCHES "^clang-cl(\\.exe)?$"
       AND NOT CMAKE_CXX_COMPILER)
      set(CMAKE_CXX_COMPILER "${CMAKE_C_COMPILER}"
          CACHE FILEPATH "C++ compiler")
    endif()
  else()
    if(CMAKE_C_COMPILER)
      message(
        FATAL_ERROR
          "Unsupported explicit C compiler '${CMAKE_C_COMPILER}'; select Clang, GCC, or MSVC"
      )
    endif()
    # Prefer the selected LLVM installation before PATH.  On Linux the
    # distro's unversioned clang is often several major versions behind
    # the project's required toolchain (and can be incompatible with the
    # checked-in C++ dialect and dependency cache).
    set(_asciichat_llvm_hints "$ENV{LLVM_ROOT}/bin" "/usr/lib/llvm-23/bin"
        "/usr/local/llvm-23/bin")
    find_program(
      _asciichat_clang
      NAMES clang-23 clang
      HINTS ${_asciichat_llvm_hints})
    find_program(_asciichat_gcc gcc)
    if(_asciichat_clang)
      set(CMAKE_C_COMPILER "${_asciichat_clang}"
          CACHE FILEPATH "C compiler" FORCE)
      get_filename_component(
        _asciichat_clang_dir "${_asciichat_clang}"
        DIRECTORY)
      get_filename_component(_asciichat_clang_name "${_asciichat_clang}" NAME)
      string(REPLACE "clang" "clang++" _asciichat_cxx_name
             "${_asciichat_clang_name}")
      find_program(
        _asciichat_clangxx
        NAMES "${_asciichat_cxx_name}" clang++
        PATHS "${_asciichat_clang_dir}" NO_DEFAULT_PATH)
      if(NOT _asciichat_clangxx)
        find_program(
          _asciichat_clangxx
          NAMES clang++-23 clang++
          HINTS ${_asciichat_llvm_hints})
      endif()
      if(NOT _asciichat_clangxx)
        message(FATAL_ERROR "Clang was found but clang++ is missing")
      endif()
      set(CMAKE_CXX_COMPILER "${_asciichat_clangxx}"
          CACHE FILEPATH "C++ compiler" FORCE)
      set(_ASCIICHAT_PRE_PROJECT_COMPILER CLANG)
    elseif(_asciichat_gcc)
      set(CMAKE_C_COMPILER "${_asciichat_gcc}"
          CACHE FILEPATH "C compiler" FORCE)
      find_program(_asciichat_gxx g++)
      if(NOT _asciichat_gxx)
        message(FATAL_ERROR "GCC was found but g++ is missing")
      endif()
      set(CMAKE_CXX_COMPILER "${_asciichat_gxx}"
          CACHE FILEPATH "C++ compiler" FORCE)
      set(_ASCIICHAT_PRE_PROJECT_COMPILER GCC)
    elseif(WIN32)
      set(CMAKE_C_COMPILER cl CACHE FILEPATH "C compiler" FORCE)
      set(CMAKE_CXX_COMPILER cl CACHE FILEPATH "C++ compiler" FORCE)
      set(_ASCIICHAT_PRE_PROJECT_COMPILER MSVC)
    else()
      message(
        FATAL_ERROR "No supported compiler found. Install Clang, GCC, or MSVC.")
    endif()
  endif()
endif()

if(_ASCIICHAT_PRE_PROJECT_COMPILER STREQUAL "CLANG")
  include("${CMAKE_CURRENT_LIST_DIR}/Clang.cmake")
  function(configure_selected_compiler_pre_project)
    configure_clang_pre_project()
  endfunction()
elseif(_ASCIICHAT_PRE_PROJECT_COMPILER STREQUAL "GCC")
  include("${CMAKE_CURRENT_LIST_DIR}/Gcc.cmake")
  function(configure_selected_compiler_pre_project)
    configure_gcc_pre_project()
  endfunction()
elseif(_ASCIICHAT_PRE_PROJECT_COMPILER STREQUAL "MSVC")
  include("${CMAKE_CURRENT_LIST_DIR}/Msvc.cmake")
  function(configure_selected_compiler_pre_project)
    configure_msvc_pre_project()
  endfunction()
else()
  message(
    FATAL_ERROR
      "Unable to select a compiler from CMAKE_C_COMPILER='${CMAKE_C_COMPILER}'. Expected Clang, GCC, or MSVC."
  )
endif()
