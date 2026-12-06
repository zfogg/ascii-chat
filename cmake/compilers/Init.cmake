include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/Common.cmake")

# Windows Clang uses the same vcpkg dependency source as MSVC when vcpkg is
# installed. Keep this in compiler initialization so the Clang presets remain
# usable on Linux with system packages and do not inherit a disabled preset.
if(WIN32 AND DEFINED ENV{VCPKG_ROOT} AND NOT DEFINED USE_VCPKG)
  set(USE_VCPKG ON CACHE BOOL "Use vcpkg for Windows compiler dependencies")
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
  if(_asciichat_requested_compiler MATCHES "^(cl|cl.exe)$")
    set(_ASCIICHAT_PRE_PROJECT_COMPILER MSVC)
  elseif(_asciichat_requested_compiler MATCHES "^(gcc|gcc.exe)$")
    set(_ASCIICHAT_PRE_PROJECT_COMPILER GCC)
  elseif(_asciichat_requested_compiler MATCHES
         "^(clang(-[0-9]+)?|clang.exe|clang-cl|clang-cl.exe)$")
    set(_ASCIICHAT_PRE_PROJECT_COMPILER CLANG)
    # Presets intentionally keep the portable names clang/clang++.  When
    # LLVM 23 is installed, resolve those names to the matching toolchain
    # before project() initializes CMake's compiler ABI checks.
    if(UNIX AND CMAKE_C_COMPILER MATCHES "^clang(\.exe)?$")
      find_program(
        _asciichat_preferred_clang
        NAMES clang-23 clang-22 clang-21 clang
        HINTS "$ENV{LLVM_ROOT}/bin" /usr/lib/llvm-23/bin /usr/local/llvm-23/bin)
      if(_asciichat_preferred_clang)
        get_filename_component(
          _asciichat_clang_dir "${_asciichat_preferred_clang}"
          DIRECTORY)
        get_filename_component(
          _asciichat_clang_name "${_asciichat_preferred_clang}"
          NAME)
        string(REPLACE "clang" "clang++" _asciichat_cxx_name
               "${_asciichat_clang_name}")
        find_program(
          _asciichat_preferred_clangxx
          NAMES "${_asciichat_cxx_name}" clang++
          PATHS "${_asciichat_clang_dir}" NO_DEFAULT_PATH)
      endif()
      if(_asciichat_preferred_clang AND _asciichat_preferred_clangxx)
        set(CMAKE_C_COMPILER "${_asciichat_preferred_clang}"
            CACHE FILEPATH "C compiler" FORCE)
        set(CMAKE_CXX_COMPILER "${_asciichat_preferred_clangxx}"
            CACHE FILEPATH "C++ compiler" FORCE)
      endif()
    endif()
  else()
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
