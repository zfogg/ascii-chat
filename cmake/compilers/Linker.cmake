# =============================================================================
# Unified Linker Selection and Effective Linker Introspection
# =============================================================================
# Safe to include both pre-project() (from Init.cmake and toolchains/Musl.cmake)
# and post-project() (from Flags.cmake and StatusMessages.cmake).
#
# Platform default priority:
# - Linux (glibc & musl): WILD -> MOLD -> LLVM (lld) -> MATCHING -> SYSTEM -> LD
#   - macOS:                MOLD -> LLVM (ld64.lld) -> SYSTEM (Apple ld) -> LD
#   - Windows:              MATCHING (lld-link / link.exe) -> SYSTEM -> LD
#
# Exported canonical variables:
#   - ASCIICHAT_LINKER_NAME       : wild, mold, lld, bfd, gold, ld, link, system
# - ASCIICHAT_LINKER_TYPE : WILD, MOLD, LLD, BFD, GOLD, SYSTEM, MSVC, DEFAULT
#   - ASCIICHAT_LINKER_EXECUTABLE : resolved full path to the linker binary
# - ASCIICHAT_LINKER_FLAG : compiler driver flag (--ld-path=..., -fuse-ld=...,
# or "")
# - ASCIICHAT_LINKER_VERSION : concise version banner (populated post-project)
# - ASCIICHAT_IPO_DISPLAY : Disabled / Enabled (ThinLTO) / Enabled (ThinLTO +
# sccache DTLTO)
# =============================================================================
include_guard(GLOBAL)

function(_asciichat_detect_linker_compiler_family out_family out_compiler)
  set(_compiler "${CMAKE_C_COMPILER}")
  if(NOT _compiler AND NOT "$ENV{CC}" STREQUAL "")
    separate_arguments(_cc_env NATIVE_COMMAND "$ENV{CC}")
    list(GET _cc_env 0 _compiler)
  endif()
  if(NOT _compiler)
    set(_compiler "${CMAKE_CXX_COMPILER}")
  endif()
  set(_family "")
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    set(_family LLVM)
  elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set(_family GNU)
  elseif(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
    set(_family MSVC)
  elseif(_compiler)
    get_filename_component(_name "${_compiler}" NAME)
    string(TOLOWER "${_name}" _name)
    if(_name MATCHES "clang")
      set(_family LLVM)
    elseif(
      _name MATCHES
      "(^|[-])(gcc|g\\+\\+|musl-gcc|musl-g\\+\\+)(-[0-9]+)?(\\.sh|\\.exe)?$")
      set(_family GNU)
    elseif(_name MATCHES "^cl(\\.exe)?$")
      set(_family MSVC)
    endif()
  endif()
  set(${out_family} "${_family}" PARENT_SCOPE)
  set(${out_compiler} "${_compiler}" PARENT_SCOPE)
endfunction()

function(_asciichat_gcc_supports_wild compiler out_supported)
  set(_supported FALSE)
  if(compiler)
    execute_process(
      COMMAND "${compiler}" -dumpversion
      OUTPUT_VARIABLE _gcc_ver OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
      RESULT_VARIABLE _rc)
    if(_rc EQUAL 0 AND _gcc_ver VERSION_GREATER_EQUAL "16")
      set(_supported TRUE)
    endif()
  endif()
  set(${out_supported} "${_supported}" PARENT_SCOPE)
endfunction()

function(_asciichat_gcc_supports_mold compiler out_supported)
  set(_supported FALSE)
  if(compiler)
    execute_process(
      COMMAND "${compiler}" -dumpversion
      OUTPUT_VARIABLE _gcc_ver OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
      RESULT_VARIABLE _rc)
    if(_rc EQUAL 0 AND _gcc_ver VERSION_GREATER_EQUAL "12.1")
      set(_supported TRUE)
    endif()
  endif()
  set(${out_supported} "${_supported}" PARENT_SCOPE)
endfunction()

function(_asciichat_probe_linker_binary type family compiler out_path)
  set(_found "")
  set(_hints "")
  if(compiler)
    get_filename_component(_compiler_bin "${compiler}" DIRECTORY)
    if(_compiler_bin)
      list(APPEND _hints "${_compiler_bin}")
    endif()
  endif()
  if(DEFINED ENV{LLVM_ROOT} AND NOT "$ENV{LLVM_ROOT}" STREQUAL "")
    list(APPEND _hints "$ENV{LLVM_ROOT}/bin")
  endif()

  set(_is_apple FALSE)
  if(
    APPLE
    OR
    (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_APPLE)
    OR
    CMAKE_SYSTEM_NAME
    STREQUAL
    "Darwin")
    set(_is_apple TRUE)
  endif()
  set(_is_win32 FALSE)
  if(
    WIN32
    OR
    (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_WIN32)
    OR
    CMAKE_SYSTEM_NAME
    STREQUAL
    "Windows")
    set(_is_win32 TRUE)
  endif()

  set(_probe _asciichat_linker_probe-NOTFOUND)
  if(type STREQUAL "WILD")
    if(NOT _is_apple AND NOT _is_win32)
      set(_wild_ok TRUE)
      if(family STREQUAL "GNU")
        _asciichat_gcc_supports_wild("${compiler}" _wild_ok)
      endif()
      if(_wild_ok)
        find_program(_probe NAMES ld.wild wild HINTS ${_hints})
      endif()
    endif()
  elseif(type STREQUAL "MOLD")
    if(_is_apple)
      find_program(
        _probe
        NAMES ld64.mold
        HINTS ${_hints} "/opt/homebrew/bin" "/usr/local/bin")
    elseif(NOT _is_win32)
      set(_mold_ok TRUE)
      if(family STREQUAL "GNU")
        _asciichat_gcc_supports_mold("${compiler}" _mold_ok)
      endif()
      if(_mold_ok)
        find_program(_probe NAMES ld.mold mold HINTS ${_hints})
      endif()
    endif()
  elseif(type STREQUAL "LLD")
    if(_is_apple)
      foreach(_brew_llvm "/opt/homebrew/opt/llvm/bin" "/usr/local/opt/llvm/bin")
        if(IS_DIRECTORY "${_brew_llvm}")
          list(APPEND _hints "${_brew_llvm}")
        endif()
      endforeach()
      find_program(_probe NAMES ld64.lld HINTS ${_hints})
    elseif(_is_win32)
      if(family STREQUAL "GNU")
        find_program(_probe NAMES ld.lld HINTS ${_hints})
      else()
        find_program(_probe NAMES lld-link HINTS ${_hints})
      endif()
    else()
      find_program(
        _probe
        NAMES ld.lld ld.lld-23 ld.lld-22 ld.lld-21 ld.lld-20 ld.lld-19
        HINTS ${_hints})
    endif()
  elseif(type STREQUAL "BFD")
    if(NOT _is_apple)
      find_program(_probe NAMES ld.bfd ld HINTS ${_hints})
    endif()
  elseif(type STREQUAL "GOLD")
    if(NOT _is_apple AND NOT _is_win32)
      find_program(_probe NAMES ld.gold HINTS ${_hints})
    endif()
  elseif(type STREQUAL "MSVC")
    if(ASCIICHAT_MSVC_LINK_EXECUTABLE
       AND EXISTS "${ASCIICHAT_MSVC_LINK_EXECUTABLE}")
      set(_probe "${ASCIICHAT_MSVC_LINK_EXECUTABLE}")
    else()
      find_program(_probe NAMES link HINTS ${_hints})
    endif()
  elseif(type MATCHES "^(SYSTEM|LD|DEFAULT)$")
    if(_is_win32 AND NOT family STREQUAL "GNU")
      if(ASCIICHAT_MSVC_LINK_EXECUTABLE
         AND EXISTS "${ASCIICHAT_MSVC_LINK_EXECUTABLE}")
        set(_probe "${ASCIICHAT_MSVC_LINK_EXECUTABLE}")
      else()
        find_program(_probe NAMES link HINTS ${_hints})
      endif()
    else()
      if(compiler)
        execute_process(
          COMMAND "${compiler}" -print-prog-name=ld
          OUTPUT_VARIABLE
            _driver_ld OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
          RESULT_VARIABLE _ld_rc)
        if(_ld_rc EQUAL 0
           AND IS_ABSOLUTE "${_driver_ld}" AND EXISTS "${_driver_ld}")
          set(_probe "${_driver_ld}")
        endif()
      endif()
      if(NOT _probe)
        find_program(_probe NAMES ld HINTS ${_hints})
      endif()
    endif()
  endif()

  if(_probe AND EXISTS "${_probe}")
    if(type MATCHES "^(WILD|MOLD|LLD|BFD|GOLD)$")
      execute_process(
        COMMAND "${_probe}" --version
        RESULT_VARIABLE _ver_rc OUTPUT_QUIET ERROR_QUIET)
      if(_ver_rc EQUAL 0)
        set(_found "${_probe}")
      endif()
    else()
      set(_found "${_probe}")
    endif()
  endif()
  unset(_probe CACHE)
  set(${out_path} "${_found}" PARENT_SCOPE)
endfunction()

function(_asciichat_linker_metadata type family path out_name out_flag)
  set(_name "")
  set(_flag "")
  if(type STREQUAL "WILD")
    set(_name "wild")
    if(family STREQUAL "LLVM" AND path)
      set(_flag "--ld-path=${path}")
    elseif(family STREQUAL "LLVM")
      set(_flag "--ld-path=wild")
    else()
      set(_flag "-fuse-ld=wild")
    endif()
  elseif(type STREQUAL "MOLD")
    set(_name "mold")
    set(_flag "-fuse-ld=mold")
  elseif(type STREQUAL "LLD")
    set(_name "lld")
    if(NOT family STREQUAL "MSVC")
      set(_flag "-fuse-ld=lld")
    endif()
  elseif(type STREQUAL "BFD")
    set(_name "bfd")
    set(_flag "-fuse-ld=bfd")
  elseif(type STREQUAL "GOLD")
    set(_name "gold")
    set(_flag "-fuse-ld=gold")
  elseif(type STREQUAL "MSVC")
    set(_name "link")
    set(_flag "")
  elseif(type STREQUAL "LD")
    set(_name "ld")
    set(_flag "")
  elseif(type STREQUAL "SYSTEM")
    if(APPLE OR (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_APPLE))
      set(_name "ld")
    elseif(WIN32 OR (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_WIN32))
      set(_name "link")
    else()
      set(_name "ld")
    endif()
    set(_flag "")
  else()
    set(_name "system")
    set(_flag "")
  endif()
  set(${out_name} "${_name}" PARENT_SCOPE)
  set(${out_flag} "${_flag}" PARENT_SCOPE)
endfunction()

function(_asciichat_query_linker_version path type out_version)
  set(_version "")
  if(NOT path OR NOT EXISTS "${path}")
    set(${out_version} "" PARENT_SCOPE)
    return()
  endif()
  if(type STREQUAL "MSVC" OR path MATCHES "link\\.exe$")
    execute_process(
      COMMAND "${path}" /?
      OUTPUT_VARIABLE _out
      ERROR_VARIABLE _err
      RESULT_VARIABLE _rc
      TIMEOUT 5)
    string(REGEX MATCH "Version [0-9]+\\.[0-9]+\\.[0-9]+(\\.[0-9]+)?" _m
           "${_out}\n${_err}")
    if(_m)
      set(_version "MSVC link ${_m}")
    endif()
  elseif((APPLE OR CMAKE_HOST_APPLE) AND type MATCHES "^(SYSTEM|LD|DEFAULT)$")
    execute_process(
      COMMAND "${path}" -v
      OUTPUT_VARIABLE _out
      ERROR_VARIABLE _err
      RESULT_VARIABLE _rc
      TIMEOUT 5)
    string(REGEX MATCH "dyld-[0-9.]+|ld64-[0-9.]+|PROJECT:ld-[0-9.]+" _m
           "${_out}\n${_err}")
    if(_m)
      set(_version "Apple ld (${_m})")
    else()
      set(_version "Apple ld")
    endif()
  else()
    execute_process(
      COMMAND "${path}" --version
      OUTPUT_VARIABLE _out
      ERROR_VARIABLE _err
      RESULT_VARIABLE _rc
      TIMEOUT 5)
    if(_rc EQUAL 0)
      string(REGEX REPLACE "\r\n" "\n" _combined "${_out}")
      string(REGEX MATCH "^[^\n]+" _first_line "${_combined}")
      string(STRIP "${_first_line}" _first_line)
      # Trim noisy parenthetical git hashes or compatibility suffixes.
      string(REGEX REPLACE " \\([^)]*compatible with[^)]*\\)" "" _first_line
             "${_first_line}")
      string(REGEX REPLACE " non-git-build" "" _first_line "${_first_line}")
      string(STRIP "${_first_line}" _version)
    endif()
  endif()
  set(${out_version} "${_version}" PARENT_SCOPE)
endfunction()

# Configure platform-default CMAKE_UTILS_LINKER_ORDER before cmake-utils runs.
function(asciichat_configure_linker_order)
  if(CMAKE_UTILS_LINKER_ORDER)
    return()
  endif()
  set(_is_apple FALSE)
  if(
    APPLE
    OR
    (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_APPLE)
    OR
    CMAKE_SYSTEM_NAME
    STREQUAL
    "Darwin")
    set(_is_apple TRUE)
  endif()
  set(_is_win32 FALSE)
  if(
    WIN32
    OR
    (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_WIN32)
    OR
    CMAKE_SYSTEM_NAME
    STREQUAL
    "Windows")
    set(_is_win32 TRUE)
  endif()

  if(USE_MUSL)
    set(CMAKE_UTILS_LINKER_ORDER "WILD;MOLD;LLVM;MATCHING;SYSTEM;LD"
        CACHE
          STRING
          "Musl linker preference (wild -> mold -> lld -> ld; never gold)" FORCE
    )
  elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_UTILS_LINKER_ORDER "SYSTEM;LD"
        CACHE STRING "iOS linker preference (Apple ld)" FORCE)
  elseif(_is_apple)
    set(CMAKE_UTILS_LINKER_ORDER "MOLD;LLVM;SYSTEM;LD"
        CACHE STRING "macOS linker preference (mold -> lld -> ld)" FORCE)
  elseif(_is_win32)
    set(CMAKE_UTILS_LINKER_ORDER "MATCHING;SYSTEM;LD"
        CACHE STRING "Windows linker preference (lld-link / link.exe)" FORCE)
  else()
    set(CMAKE_UTILS_LINKER_ORDER "WILD;MOLD;LLVM;MATCHING;SYSTEM;LD"
        CACHE STRING "Linux linker preference (wild -> mold -> lld -> ld)" FORCE
    )
  endif()
endfunction()

# Ensure CMake 3.29-4.3 has custom WILD linker variables whenever WILD is
# selected.
function(asciichat_ensure_wild_cmake_support linker_flag)
  if(CMAKE_VERSION VERSION_LESS "4.4" AND linker_flag)
    foreach(_lang C CXX)
      set(CMAKE_${_lang}_USING_LINKER_WILD "${linker_flag}"
          CACHE INTERNAL "Custom WILD linker flag for CMake < 4.4" FORCE)
      set(CMAKE_${_lang}_USING_LINKER_MODE "FLAG"
          CACHE INTERNAL "Custom WILD linker mode for CMake < 4.4" FORCE)
    endforeach()
  endif()
endfunction()

# Select and export the linker pre-project() (used by toolchains like Musl.cmake
# where cmake-utils skips automatic selection, and after cmake-utils selection).
function(asciichat_select_linker)
  asciichat_configure_linker_order()
  _asciichat_detect_linker_compiler_family(_family _compiler)

  set(_chosen_type "")
  set(_chosen_path "")

  if(CMAKE_LINKER_TYPE)
    set(_chosen_type "${CMAKE_LINKER_TYPE}")
    _asciichat_probe_linker_binary("${_chosen_type}" "${_family}" "${_compiler}"
                                   _chosen_path)
  elseif(CMAKE_UTILS_LINKER AND NOT CMAKE_UTILS_LINKER STREQUAL "AUTO")
    if(CMAKE_UTILS_LINKER STREQUAL "LLVM")
      set(_chosen_type "LLD")
    elseif(CMAKE_UTILS_LINKER STREQUAL "GNU")
      set(_chosen_type "BFD")
    else()
      set(_chosen_type "${CMAKE_UTILS_LINKER}")
    endif()
    _asciichat_probe_linker_binary("${_chosen_type}" "${_family}" "${_compiler}"
                                   _chosen_path)
  else()
    foreach(_pref IN LISTS CMAKE_UTILS_LINKER_ORDER)
      if(USE_MUSL AND _pref STREQUAL "GOLD")
        continue()
      endif()
      set(_candidate_type "${_pref}")
      if(_pref STREQUAL "MATCHING")
        if(_family STREQUAL "LLVM")
          set(_candidate_type "LLD")
        elseif(_family STREQUAL "GNU")
          set(_candidate_type "BFD")
        elseif(_family STREQUAL "MSVC")
          set(_candidate_type "MSVC")
        else()
          continue()
        endif()
      elseif(_pref STREQUAL "LLVM")
        set(_candidate_type "LLD")
      elseif(_pref STREQUAL "GNU")
        set(_candidate_type "BFD")
      endif()
      _asciichat_probe_linker_binary("${_candidate_type}" "${_family}"
                                     "${_compiler}" _candidate_path)
      if(_candidate_path)
        set(_chosen_type "${_candidate_type}")
        set(_chosen_path "${_candidate_path}")
        break()
      endif()
    endforeach()
  endif()

  if(NOT _chosen_type)
    set(_chosen_type "SYSTEM")
    _asciichat_probe_linker_binary("SYSTEM" "${_family}" "${_compiler}"
                                   _chosen_path)
  endif()

  _asciichat_linker_metadata("${_chosen_type}" "${_family}" "${_chosen_path}"
                             _name _flag)

  if(NOT CMAKE_LINKER_TYPE AND CMAKE_VERSION VERSION_GREATER_EQUAL "3.29")
    if(_chosen_type STREQUAL "WILD")
      asciichat_ensure_wild_cmake_support("${_flag}")
    endif()
    set(CMAKE_LINKER_TYPE "${_chosen_type}" CACHE STRING "Linker type" FORCE)
    set(CMAKE_LINKER_TYPE "${_chosen_type}" PARENT_SCOPE)
  elseif(_chosen_type STREQUAL "WILD")
    asciichat_ensure_wild_cmake_support("${_flag}")
  endif()

  set(ASCIICHAT_LINKER_NAME "${_name}"
      CACHE INTERNAL "Canonical linker name" FORCE)
  set(ASCIICHAT_LINKER_TYPE "${_chosen_type}"
      CACHE INTERNAL "Canonical CMake linker type" FORCE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${_chosen_path}"
      CACHE INTERNAL "Resolved linker executable" FORCE)
  set(ASCIICHAT_LINKER_FLAG "${_flag}"
      CACHE INTERNAL "Driver flag for selected linker" FORCE)

  set(ASCIICHAT_LINKER_NAME "${_name}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_TYPE "${_chosen_type}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${_chosen_path}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_FLAG "${_flag}" PARENT_SCOPE)
endfunction()

# Post-project() introspection: inspect the actual active directory-scope
# CMAKE_LINKER_TYPE plus any explicit -fuse-ld= / --ld-path= flags so status
# logging always reflects the exact linker that will be written to build.ninja.
function(asciichat_resolve_effective_linker)
  _asciichat_detect_linker_compiler_family(_family _compiler)

  set(_effective_type "${CMAKE_LINKER_TYPE}")
  if(NOT _effective_type)
    set(_effective_type "DEFAULT")
  endif()
  set(_override_path "")

  # Collect link flags that could override CMAKE_LINKER_TYPE (last flag wins).
  set(_all_link_tokens "")
  string(TOUPPER "${CMAKE_BUILD_TYPE}" _cfg_upper)
  foreach(_flag_str "${CMAKE_EXE_LINKER_FLAGS}"
          "${CMAKE_EXE_LINKER_FLAGS_${_cfg_upper}}")
    if(_flag_str)
      separate_arguments(_parts UNIX_COMMAND "${_flag_str}")
      list(APPEND _all_link_tokens ${_parts})
    endif()
  endforeach()
  if(TARGET project-options)
    get_target_property(_po_link_opts project-options INTERFACE_LINK_OPTIONS)
    if(_po_link_opts)
      list(APPEND _all_link_tokens ${_po_link_opts})
    endif()
  endif()

  foreach(_tok IN LISTS _all_link_tokens)
    if(_tok MATCHES "^--ld-path=(.+)$")
      set(_ld_arg "${CMAKE_MATCH_1}")
      if(IS_ABSOLUTE "${_ld_arg}" AND EXISTS "${_ld_arg}")
        set(_override_path "${_ld_arg}")
      endif()
      get_filename_component(_ld_base "${_ld_arg}" NAME)
      if(_ld_base MATCHES "wild")
        set(_effective_type "WILD")
      elseif(_ld_base MATCHES "mold")
        set(_effective_type "MOLD")
      elseif(_ld_base MATCHES "lld")
        set(_effective_type "LLD")
      elseif(_ld_base MATCHES "gold")
        set(_effective_type "GOLD")
      elseif(_ld_base MATCHES "bfd")
        set(_effective_type "BFD")
      else()
        set(_effective_type "LD")
      endif()
    elseif(_tok MATCHES "^-fuse-ld=(.+)$")
      set(_ld_arg "${CMAKE_MATCH_1}")
      if(IS_ABSOLUTE "${_ld_arg}" AND EXISTS "${_ld_arg}")
        set(_override_path "${_ld_arg}")
      endif()
      get_filename_component(_ld_base "${_ld_arg}" NAME)
      if(_ld_base MATCHES "wild")
        set(_effective_type "WILD")
      elseif(_ld_base MATCHES "mold")
        set(_effective_type "MOLD")
      elseif(_ld_base MATCHES "lld")
        set(_effective_type "LLD")
      elseif(_ld_base MATCHES "gold")
        set(_effective_type "GOLD")
      elseif(_ld_base MATCHES "bfd")
        set(_effective_type "BFD")
      elseif(_ld_base STREQUAL "ld")
        set(_effective_type "SYSTEM")
      endif()
    endif()
  endforeach()

  if(_override_path)
    set(_effective_path "${_override_path}")
  elseif(
    _effective_type
    STREQUAL
    "${CMAKE_LINKER_TYPE}"
    AND
    CMAKE_UTILS_SELECTED_LINKER_PATH
    AND
    EXISTS
    "${CMAKE_UTILS_SELECTED_LINKER_PATH}")
    set(_effective_path "${CMAKE_UTILS_SELECTED_LINKER_PATH}")
  else()
    _asciichat_probe_linker_binary("${_effective_type}" "${_family}"
                                   "${_compiler}" _effective_path)
  endif()

  if(NOT _effective_path AND CMAKE_LINKER AND EXISTS "${CMAKE_LINKER}")
    set(_effective_path "${CMAKE_LINKER}")
  endif()

  _asciichat_linker_metadata("${_effective_type}" "${_family}"
                             "${_effective_path}" _name _flag)
  _asciichat_query_linker_version("${_effective_path}" "${_effective_type}"
                                  _version)

  if(CMAKE_UTILS_SCCACHE_THINLTO_ACTIVE)
    set(_ipo_display "Enabled (ThinLTO + sccache DTLTO)")
  elseif(ASCIICHAT_ENABLE_IPO OR CMAKE_INTERPROCEDURAL_OPTIMIZATION)
    if(_family STREQUAL "LLVM")
      set(_ipo_display "Enabled (ThinLTO)")
    else()
      set(_ipo_display "Enabled (LTO)")
    endif()
  else()
    set(_ipo_display "Disabled")
  endif()

  set(ASCIICHAT_LINKER_NAME "${_name}"
      CACHE INTERNAL "Canonical linker name" FORCE)
  set(ASCIICHAT_LINKER_TYPE "${_effective_type}"
      CACHE INTERNAL "Canonical CMake linker type" FORCE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${_effective_path}"
      CACHE INTERNAL "Resolved linker executable" FORCE)
  set(ASCIICHAT_LINKER_FLAG "${_flag}"
      CACHE INTERNAL "Driver flag for selected linker" FORCE)
  set(ASCIICHAT_LINKER_VERSION "${_version}"
      CACHE INTERNAL "Resolved linker version string" FORCE)
  set(ASCIICHAT_IPO_DISPLAY "${_ipo_display}"
      CACHE INTERNAL "IPO/LTO status summary" FORCE)

  set(ASCIICHAT_LINKER_NAME "${_name}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_TYPE "${_effective_type}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${_effective_path}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_FLAG "${_flag}" PARENT_SCOPE)
  set(ASCIICHAT_LINKER_VERSION "${_version}" PARENT_SCOPE)
  set(ASCIICHAT_IPO_DISPLAY "${_ipo_display}" PARENT_SCOPE)
endfunction()

# Probe whether the selected non-system macOS linker (e.g. mold-macho or
# ld64.lld) can link Objective-C Foundation class-message stub symbols
# (_objc_msgSendClass$...) archived in a static library. Falls back to Apple
# ld (SYSTEM) when the probe fails.
function(asciichat_verify_macos_objc_linker)
  if(NOT APPLE)
    return()
  endif()
  if(NOT CMAKE_LINKER_TYPE OR CMAKE_LINKER_TYPE MATCHES "^(SYSTEM|LD|DEFAULT)$")
    return()
  endif()

  _asciichat_detect_linker_compiler_family(_family _compiler)
  if(NOT _compiler)
    return()
  endif()
  set(_objc_compiler "${_compiler}")
  if(CMAKE_OBJC_COMPILER AND EXISTS "${CMAKE_OBJC_COMPILER}")
    set(_objc_compiler "${CMAKE_OBJC_COMPILER}")
  endif()
  set(_ar "${CMAKE_AR}")
  if(NOT _ar)
    find_program(_ar NAMES llvm-ar ar)
  endif()
  if(NOT _ar)
    return()
  endif()

  _asciichat_probe_linker_binary("${CMAKE_LINKER_TYPE}" "${_family}"
                                 "${_compiler}" _ld_path)
  _asciichat_linker_metadata("${CMAKE_LINKER_TYPE}" "${_family}" "${_ld_path}"
                             _ld_name _ld_flag)
  set(_use_lto OFF)
  if(ASCIICHAT_ENABLE_IPO OR CMAKE_INTERPROCEDURAL_OPTIMIZATION)
    set(_use_lto ON)
  endif()

  string(
    SHA256 _probe_key
    "${CMAKE_LINKER_TYPE}|${_objc_compiler}|${_ld_flag}|${_use_lto}|${CMAKE_OSX_SYSROOT}|${CMAKE_OSX_ARCHITECTURES}"
  )
  string(SUBSTRING "${_probe_key}" 0 16 _probe_key)

  if(NOT DEFINED ASCIICHAT_MACOS_OBJC_LINKER_PROBE_${_probe_key}_OK)
    set(_probe_dir
        "${CMAKE_BINARY_DIR}/CMakeFiles/asciichat-macos-objc-probe/${_probe_key}"
    )
    file(REMOVE_RECURSE "${_probe_dir}")
    file(MAKE_DIRECTORY "${_probe_dir}")
    file(
      WRITE
      "${_probe_dir}/objc_lib.m"
      "#import <Foundation/Foundation.h>\n"
      "int asciichat_objc_probe(void) {\n"
      "  @autoreleasepool {\n"
      "    NSMutableArray *arr = [NSMutableArray array];\n"
      "    NSString *key = @\"k\";\n"
      "    NSString *val = @\"v\";\n"
      "    NSDictionary *dict = [NSDictionary dictionaryWithObjects:&val forKeys:&key count:1];\n"
      "    return (arr != nil && dict != nil) ? 0 : 1;\n"
      "  }\n"
      "}\n")
    file(WRITE "${_probe_dir}/main.c" "extern int asciichat_objc_probe(void);\n"
         "int main(void) { return asciichat_objc_probe(); }\n")

    set(_common_args -O2)
    if(_use_lto)
      list(APPEND _common_args -flto=thin)
    endif()
    if(CMAKE_OSX_SYSROOT)
      list(APPEND _common_args -isysroot "${CMAKE_OSX_SYSROOT}")
    endif()
    foreach(_arch IN LISTS CMAKE_OSX_ARCHITECTURES)
      if(_arch)
        list(APPEND _common_args -arch "${_arch}")
      endif()
    endforeach()

    set(_probe_ok FALSE)
    set(_probe_err "")
    execute_process(
      COMMAND
        "${_objc_compiler}"
        ${_common_args}
        -fobjc-arc
        -c
        "${_probe_dir}/objc_lib.m"
        -o
        "${_probe_dir}/objc_lib.o"
      RESULT_VARIABLE _rc1
      OUTPUT_VARIABLE _o1
      ERROR_VARIABLE _e1)
    if(_rc1 EQUAL 0)
      execute_process(
        COMMAND
          "${_ar}" rcs "${_probe_dir}/libobjc_probe.a"
          "${_probe_dir}/objc_lib.o"
        RESULT_VARIABLE _rc2
        OUTPUT_VARIABLE _o2
        ERROR_VARIABLE _e2)
      if(_rc2 EQUAL 0)
        execute_process(
          COMMAND
            "${_compiler}" ${_common_args} -c "${_probe_dir}/main.c" -o
            "${_probe_dir}/main.o"
          RESULT_VARIABLE _rc3
          OUTPUT_VARIABLE _o3
          ERROR_VARIABLE _e3)
        if(_rc3 EQUAL 0)
          set(_link_cmd "${_compiler}" ${_common_args})
          if(_ld_flag)
            list(APPEND _link_cmd "${_ld_flag}")
          endif()
          list(
            APPEND
            _link_cmd
            "${_probe_dir}/main.o"
            "${_probe_dir}/libobjc_probe.a"
            -framework
            Foundation
            -o
            "${_probe_dir}/probe")
          execute_process(
            COMMAND ${_link_cmd}
            RESULT_VARIABLE _rc4
            OUTPUT_VARIABLE _o4
            ERROR_VARIABLE _e4)
          if(_rc4 EQUAL 0)
            set(_probe_ok TRUE)
          else()
            string(STRIP "${_o4}\n${_e4}" _probe_err)
          endif()
        else()
          string(STRIP "${_o3}\n${_e3}" _probe_err)
        endif()
      else()
        string(STRIP "${_o2}\n${_e2}" _probe_err)
      endif()
    else()
      string(STRIP "${_o1}\n${_e1}" _probe_err)
    endif()

    file(REMOVE_RECURSE "${_probe_dir}")
    set(ASCIICHAT_MACOS_OBJC_LINKER_PROBE_${_probe_key}_OK "${_probe_ok}"
        CACHE INTERNAL "Cached macOS Objective-C linker probe result" FORCE)
    set(ASCIICHAT_MACOS_OBJC_LINKER_PROBE_${_probe_key}_ERR "${_probe_err}"
        CACHE INTERNAL "Cached macOS Objective-C linker probe error" FORCE)
  endif()

  if(NOT ASCIICHAT_MACOS_OBJC_LINKER_PROBE_${_probe_key}_OK)
    set(_failed_type "${CMAKE_LINKER_TYPE}")
    set(_err_text "${ASCIICHAT_MACOS_OBJC_LINKER_PROBE_${_probe_key}_ERR}")
    string(REGEX REPLACE "\r?\n.*" "" _err_line "${_err_text}")
    set(CMAKE_LINKER_TYPE "SYSTEM" CACHE STRING "Linker type" FORCE)
    set(CMAKE_LINKER_TYPE "SYSTEM" PARENT_SCOPE)
    asciichat_resolve_effective_linker()
    set(ASCIICHAT_LINKER_NAME "${ASCIICHAT_LINKER_NAME}" PARENT_SCOPE)
    set(ASCIICHAT_LINKER_TYPE "${ASCIICHAT_LINKER_TYPE}" PARENT_SCOPE)
    set(ASCIICHAT_LINKER_EXECUTABLE "${ASCIICHAT_LINKER_EXECUTABLE}"
        PARENT_SCOPE)
    set(ASCIICHAT_LINKER_FLAG "${ASCIICHAT_LINKER_FLAG}" PARENT_SCOPE)
    set(ASCIICHAT_LINKER_VERSION "${ASCIICHAT_LINKER_VERSION}" PARENT_SCOPE)
    set(ASCIICHAT_IPO_DISPLAY "${ASCIICHAT_IPO_DISPLAY}" PARENT_SCOPE)
    message(
      STATUS
        "Linker ${_failed_type} failed macOS Objective-C Foundation probe (${_err_line}); falling back to Apple ld (SYSTEM)"
    )
  endif()
endfunction()
