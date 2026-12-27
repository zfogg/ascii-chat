include_guard(GLOBAL)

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

# Select the fastest working linker for host-side tools (recast, dispatch-table,
# panic, query, raplace) independently of any target cross-compilation flags.
# Priority:
#   - Linux:   wild -> mold -> lld -> system
#   - macOS:   mold -> lld -> system (Apple ld)
#   - Windows: lld -> system
function(asciichat_host_linker out_type out_flag out_path)
  set(_type "SYSTEM")
  set(_flag "")
  set(_path "")
  set(_hints "")
  if(ASCIICHAT_CLANG_EXECUTABLE)
    get_filename_component(_clang_bin "${ASCIICHAT_CLANG_EXECUTABLE}" DIRECTORY)
    if(_clang_bin)
      list(APPEND _hints "${_clang_bin}")
    endif()
  endif()
  if(DEFINED ENV{LLVM_ROOT} AND NOT "$ENV{LLVM_ROOT}" STREQUAL "")
    list(APPEND _hints "$ENV{LLVM_ROOT}/bin")
  endif()

  if(CMAKE_HOST_APPLE)
    foreach(_cand_type MOLD LLD)
      set(_probe _asciichat_host_ld-NOTFOUND)
      if(_cand_type STREQUAL "MOLD")
        find_program(
          _probe
          NAMES ld64.mold
          HINTS ${_hints} "/opt/homebrew/bin" "/usr/local/bin")
        set(_cand_flag "-fuse-ld=mold")
      else()
        find_program(
          _probe
          NAMES ld64.lld
          HINTS ${_hints} "/opt/homebrew/opt/llvm/bin" "/usr/local/opt/llvm/bin"
        )
        set(_cand_flag "-fuse-ld=lld")
      endif()
      if(_probe AND EXISTS "${_probe}")
        execute_process(
          COMMAND "${_probe}" --version
          RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_QUIET)
        if(_rc EQUAL 0)
          set(_type "${_cand_type}")
          set(_flag "${_cand_flag}")
          set(_path "${_probe}")
          unset(_probe CACHE)
          break()
        endif()
      endif()
      unset(_probe CACHE)
    endforeach()
  elseif(CMAKE_HOST_WIN32)
    set(_probe _asciichat_host_ld-NOTFOUND)
    find_program(_probe NAMES lld-link HINTS ${_hints})
    if(_probe AND EXISTS "${_probe}")
      execute_process(
        COMMAND "${_probe}" --version
        RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_QUIET)
      if(_rc EQUAL 0)
        set(_type "LLD")
        set(_flag "-fuse-ld=lld")
        set(_path "${_probe}")
      endif()
    endif()
    unset(_probe CACHE)
  else()
    foreach(_cand_type WILD MOLD LLD)
      set(_probe _asciichat_host_ld-NOTFOUND)
      if(_cand_type STREQUAL "WILD")
        find_program(_probe NAMES ld.wild wild HINTS ${_hints})
      elseif(_cand_type STREQUAL "MOLD")
        find_program(_probe NAMES ld.mold mold HINTS ${_hints})
      else()
        find_program(
          _probe
          NAMES ld.lld ld.lld-23 ld.lld-22 ld.lld-21 ld.lld-20 ld.lld-19
          HINTS ${_hints})
      endif()
      if(_probe AND EXISTS "${_probe}")
        execute_process(
          COMMAND "${_probe}" --version
          RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_QUIET)
        if(_rc EQUAL 0)
          set(_type "${_cand_type}")
          if(_cand_type STREQUAL "WILD")
            set(_flag "--ld-path=${_probe}")
          elseif(_cand_type STREQUAL "MOLD")
            set(_flag "-fuse-ld=mold")
          else()
            set(_flag "-fuse-ld=${_probe}")
          endif()
          set(_path "${_probe}")
          unset(_probe CACHE)
          break()
        endif()
      endif()
      unset(_probe CACHE)
    endforeach()
  endif()

  set(${out_type} "${_type}" PARENT_SCOPE)
  set(${out_flag} "${_flag}" PARENT_SCOPE)
  set(${out_path} "${_path}" PARENT_SCOPE)
endfunction()

# Return CMake -D arguments that configure a host ExternalProject to use the
# fastest host linker, including CMake < 4.4 custom WILD support.
function(asciichat_host_linker_cmake_args out_args)
  asciichat_host_linker(_type _flag _path)
  set(_args "-DCMAKE_LINKER_TYPE=${_type}")
  if(_type STREQUAL "WILD" AND CMAKE_VERSION VERSION_LESS "4.4" AND _flag)
    list(
      APPEND _args "-DCMAKE_C_USING_LINKER_WILD=${_flag}"
      "-DCMAKE_CXX_USING_LINKER_WILD=${_flag}"
      "-DCMAKE_C_USING_LINKER_MODE=FLAG" "-DCMAKE_CXX_USING_LINKER_MODE=FLAG")
  endif()
  set(${out_args} "${_args}" PARENT_SCOPE)
endfunction()
