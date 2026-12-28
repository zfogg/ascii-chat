include_guard(GLOBAL)

# =============================================================================
# MuslFlags.cmake - Single source of truth for musl compiler and linker flags
# =============================================================================
# Shared by:
#   - cmake/toolchains/Musl.cmake (pre-project bootstrap)
#   - cmake/platform/Musl.cmake   (post-project SDK finalization)
#   - cmake/utils/MuslDep.cmake   (external & autotools dependency builds)
# =============================================================================

# Backwards-compatible Clang target flag (used by Clang-specific probes).
if(MUSL_TARGET)
  set(ASCIICHAT_MUSL_TARGET_FLAG "--target=${MUSL_TARGET}"
      CACHE INTERNAL "Clang target flag shared by musl dependency builds" FORCE)
endif()

function(_asciichat_musl_is_gcc out_var)
  set(_is_gcc FALSE)
  if(
    CMAKE_C_COMPILER_ID
    STREQUAL
    "GNU"
    OR
    CMAKE_CXX_COMPILER_ID
    STREQUAL
    "GNU"
    OR
    CMAKE_C_COMPILER
    MATCHES
    "(^|/)(musl-gcc|gcc|g(cc)?-[0-9]+)$")
    set(_is_gcc TRUE)
  endif()
  set(${out_var} "${_is_gcc}" PARENT_SCOPE)
endfunction()

# Resolve the target flag for the active musl compiler (--target=<triple> for
# Clang; empty for GCC, which gets explicit musl sysroot/CRT flags).
function(asciichat_musl_target_flag out_var)
  _asciichat_musl_is_gcc(_is_gcc)
  if(_is_gcc OR NOT MUSL_TARGET)
    set(${out_var} "" PARENT_SCOPE)
  else()
    set(${out_var} "--target=${MUSL_TARGET}" PARENT_SCOPE)
  endif()
endfunction()

# Probe a musl-compatible linker following wild -> mold -> lld -> bfd/ld
# priority, respecting explicit CMAKE_LINKER_TYPE / CMAKE_UTILS_LINKER /
# CMAKE_UTILS_LINKER_ORDER overrides and never choosing GNU gold (which lacks
# --no-dynamic-linker required by -static-pie).
#
# Safe to call both pre-project() (from cmake/toolchains/Musl.cmake) and
# post-project() (from cmake/platform/Musl.cmake). Delegates to
# cmake/compilers/Linker.cmake when available.
function(asciichat_musl_select_linker)
  set(_linker_module
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../compilers/Linker.cmake")
  if(EXISTS "${_linker_module}")
    include("${_linker_module}")
    if(COMMAND asciichat_select_linker)
      asciichat_select_linker()
      if(ASCIICHAT_LINKER_FLAG AND NOT ASCIICHAT_MUSL_LINKER_FLAG)
        set(ASCIICHAT_MUSL_LINKER_FLAG "${ASCIICHAT_LINKER_FLAG}"
            CACHE INTERNAL "Selected musl linker driver flag" FORCE)
      endif()
      return()
    endif()
  endif()

  _asciichat_musl_is_gcc(_is_gcc)
  set(_gcc_supports_wild FALSE)
  if(_is_gcc AND CMAKE_C_COMPILER)
    execute_process(
      COMMAND "${CMAKE_C_COMPILER}" -dumpversion
      OUTPUT_VARIABLE _gcc_ver OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
      RESULT_VARIABLE _gcc_ver_rc)
    if(_gcc_ver_rc EQUAL 0 AND _gcc_ver VERSION_GREATER_EQUAL 16)
      set(_gcc_supports_wild TRUE)
    endif()
  endif()

  set(_same_arch FALSE)
  if(
    CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND
    ((CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$" AND MUSL_TARGET MATCHES "^(x86_64|amd64)-")
     OR (CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$" AND MUSL_TARGET MATCHES "^(aarch64|arm64)-"))
  )
    set(_same_arch TRUE)
  endif()

  # Determine candidate order.
  set(_candidates)
  if(CMAKE_LINKER_TYPE)
    set(_candidates "${CMAKE_LINKER_TYPE}")
  elseif(CMAKE_UTILS_LINKER AND NOT CMAKE_UTILS_LINKER STREQUAL "AUTO")
    if(CMAKE_UTILS_LINKER STREQUAL "LLVM")
      set(_candidates "LLD")
    elseif(CMAKE_UTILS_LINKER STREQUAL "GNU")
      set(_candidates "BFD")
    else()
      set(_candidates "${CMAKE_UTILS_LINKER}")
    endif()
  elseif(CMAKE_UTILS_LINKER_ORDER)
    foreach(_item IN LISTS CMAKE_UTILS_LINKER_ORDER)
      if(_item STREQUAL "GOLD")
        continue()
      elseif(_item STREQUAL "LLVM")
        list(APPEND _candidates "LLD")
      elseif(_item STREQUAL "GNU")
        list(APPEND _candidates "BFD")
      elseif(_item STREQUAL "MATCHING")
        if(_is_gcc)
          list(APPEND _candidates "BFD")
        else()
          list(APPEND _candidates "LLD")
        endif()
      else()
        list(APPEND _candidates "${_item}")
      endif()
    endforeach()
  else()
    set(_candidates WILD MOLD LLD BFD SYSTEM)
  endif()
  list(REMOVE_DUPLICATES _candidates)

  set(_chosen_type "")
  set(_chosen_name "")
  set(_chosen_path "")
  set(_chosen_flag "")

  foreach(_cand IN LISTS _candidates)
    if(_cand STREQUAL "GOLD")
      continue()
    elseif(_cand STREQUAL "WILD")
      if(NOT _same_arch OR (_is_gcc AND NOT _gcc_supports_wild))
        continue()
      endif()
      set(_probe _probe-NOTFOUND)
      find_program(_probe NAMES ld.wild wild NO_CMAKE_FIND_ROOT_PATH)
      if(_probe)
        execute_process(
          COMMAND "${_probe}" --version
          RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_QUIET)
        if(_rc EQUAL 0)
          set(_chosen_type "WILD")
          set(_chosen_name "wild")
          set(_chosen_path "${_probe}")
          if(_probe MATCHES "(^|/)ld\\.wild$")
            set(_chosen_flag "-fuse-ld=wild")
          elseif(NOT _is_gcc)
            set(_chosen_flag "--ld-path=${_probe}")
          else()
            set(_chosen_flag "-fuse-ld=${_probe}")
          endif()
        endif()
      endif()
      unset(_probe CACHE)
    elseif(_cand STREQUAL "MOLD")
      if(NOT _same_arch)
        continue()
      endif()
      set(_probe _probe-NOTFOUND)
      find_program(_probe NAMES ld.mold NO_CMAKE_FIND_ROOT_PATH)
      if(_probe)
        execute_process(
          COMMAND "${_probe}" --version
          RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_QUIET)
        if(_rc EQUAL 0)
          set(_chosen_type "MOLD")
          set(_chosen_name "mold")
          set(_chosen_path "${_probe}")
          set(_chosen_flag "-fuse-ld=mold")
        endif()
      endif()
      unset(_probe CACHE)
    elseif(_cand STREQUAL "LLD")
      set(_probe _probe-NOTFOUND)
      set(_hints "$ENV{LLVM_ROOT}/bin")
      if(CMAKE_C_COMPILER)
        get_filename_component(_cc_bin "${CMAKE_C_COMPILER}" DIRECTORY)
        if(_cc_bin)
          list(PREPEND _hints "${_cc_bin}")
        endif()
      endif()
      find_program(
        _probe
        NAMES
          ld.lld
          lld
          ld.lld-23
          ld.lld-22
          ld.lld-21
          ld.lld-20
          ld.lld-19
        HINTS ${_hints} NO_CMAKE_FIND_ROOT_PATH)
      if(_probe)
        execute_process(
          COMMAND "${_probe}" --version
          RESULT_VARIABLE _rc OUTPUT_QUIET ERROR_QUIET)
        if(_rc EQUAL 0)
          set(_chosen_type "LLD")
          set(_chosen_name "lld")
          set(_chosen_path "${_probe}")
          set(_chosen_flag "-fuse-ld=lld")
        endif()
      endif()
      unset(_probe CACHE)
    elseif(_cand STREQUAL "BFD")
      set(_probe _probe-NOTFOUND)
      find_program(_probe NAMES ld.bfd NO_CMAKE_FIND_ROOT_PATH)
      if(_probe)
        set(_chosen_type "BFD")
        set(_chosen_name "bfd")
        set(_chosen_path "${_probe}")
        set(_chosen_flag "-fuse-ld=bfd")
      endif()
      unset(_probe CACHE)
    elseif(_cand STREQUAL "SYSTEM" OR _cand STREQUAL "LD")
      set(_probe _probe-NOTFOUND)
      find_program(_probe NAMES ld NO_CMAKE_FIND_ROOT_PATH)
      if(_probe)
        set(_chosen_type "SYSTEM")
        set(_chosen_name "ld")
        set(_chosen_path "${_probe}")
        set(_chosen_flag "")
      endif()
      unset(_probe CACHE)
    endif()
    if(_chosen_type)
      break()
    endif()
  endforeach()

  if(NOT _chosen_type)
    if(_is_gcc)
      set(_chosen_type "BFD")
      set(_chosen_name "bfd")
      set(_chosen_flag "-fuse-ld=bfd")
    else()
      set(_chosen_type "LLD")
      set(_chosen_name "lld")
      set(_chosen_flag "-fuse-ld=lld")
    endif()
  endif()

  if(NOT CMAKE_LINKER_TYPE)
    if(_chosen_type STREQUAL "WILD" AND CMAKE_VERSION VERSION_LESS 4.4)
      foreach(_lang C CXX)
        set(CMAKE_${_lang}_USING_LINKER_WILD "${_chosen_flag}"
            CACHE INTERNAL "Custom WILD linker flag for CMake < 4.4" FORCE)
        set(CMAKE_${_lang}_USING_LINKER_MODE "FLAG"
            CACHE INTERNAL "Custom WILD linker mode for CMake < 4.4" FORCE)
      endforeach()
    endif()
    set(CMAKE_LINKER_TYPE "${_chosen_type}"
        CACHE STRING "musl linker type" FORCE)
  endif()

  set(ASCIICHAT_LINKER_TYPE "${_chosen_type}"
      CACHE INTERNAL "Resolved linker type" FORCE)
  set(ASCIICHAT_LINKER_NAME "${_chosen_name}"
      CACHE INTERNAL "Resolved linker short name" FORCE)
  set(ASCIICHAT_LINKER_EXECUTABLE "${_chosen_path}"
      CACHE INTERNAL "Resolved linker executable" FORCE)
  set(ASCIICHAT_LINKER_FLAG "${_chosen_flag}"
      CACHE INTERNAL "Resolved linker driver flag" FORCE)
  set(ASCIICHAT_MUSL_LINKER_FLAG "${_chosen_flag}"
      CACHE INTERNAL "Selected musl linker driver flag" FORCE)
endfunction()

# Synthesize canonical C and C++ compile flags for musl builds.
#
# Usage:
# asciichat_musl_compile_flags(<out_c_flags> <out_cxx_flags>
# [INCLUDE_TARGET_FLAG])
#
# When INCLUDE_TARGET_FLAG is given, Clang invocations include
# --target=<MUSL_TARGET>
# (needed by Autotools/Make/Meson builds that do not receive
# CMAKE_C_COMPILER_TARGET).
function(asciichat_musl_compile_flags c_flags cxx_flags)
  cmake_parse_arguments(PARSE_ARGV 2 _mf "INCLUDE_TARGET_FLAG" "" "")

  set(_asciichat_alpine_libcxx_include "${ALPINE_LIBCXX_INCLUDE_DIR}")
  if(NOT _asciichat_alpine_libcxx_include AND DEPENDENCY_CACHE_SRC_DIR)
    set(_candidate "${DEPENDENCY_CACHE_SRC_DIR}/libcxx/usr/include/c++/v1")
    if(EXISTS "${_candidate}")
      set(_asciichat_alpine_libcxx_include "${_candidate}")
    endif()
  endif()

  set(_asciichat_kernel_headers_dir "${KERNEL_HEADERS_DIR}")
  if(NOT _asciichat_kernel_headers_dir AND DEPENDENCY_CACHE_SRC_DIR)
    set(_candidate "${DEPENDENCY_CACHE_SRC_DIR}/linux-headers")
    if(EXISTS "${_candidate}")
      set(_asciichat_kernel_headers_dir "${_candidate}")
    endif()
  endif()

  _asciichat_musl_is_gcc(_asciichat_gcc_toolchain)

  set(_c "")
  set(_cxx "")
  if(_mf_INCLUDE_TARGET_FLAG AND NOT _asciichat_gcc_toolchain AND MUSL_TARGET)
    set(_c "--target=${MUSL_TARGET} ")
    set(_cxx "--target=${MUSL_TARGET} ")
  endif()

  string(
    APPEND _c "-fno-lto -ftls-model=global-dynamic -fPIC -U_FORTIFY_SOURCE")
  string(APPEND _cxx
         "-fno-lto -ftls-model=global-dynamic -fPIC -U_FORTIFY_SOURCE")

  if(_asciichat_gcc_toolchain)
    string(
      APPEND _c " -nostdinc -isystem \"${MUSL_INCLUDE_DIR}\""
      " -isystem \"${MUSL_GCC_BUILTIN_INCLUDE_DIR}\""
      " -isystem \"${MUSL_GCC_FIXED_INCLUDE_DIR}\"")
    string(
      APPEND _cxx " -nostdinc -nostdinc++"
      " -isystem \"${MUSL_GCC_BUILTIN_INCLUDE_DIR}\""
      " -isystem \"${MUSL_GCC_FIXED_INCLUDE_DIR}\"")
    if(MUSL_LIBSTDCPP_INCLUDE_DIR AND MUSL_LIBSTDCPP_TARGET_INCLUDE_DIR)
      string(
        APPEND _cxx
        " -isystem \"${MUSL_LIBSTDCPP_INCLUDE_DIR}\" -isystem \"${MUSL_LIBSTDCPP_TARGET_INCLUDE_DIR}\""
      )
    endif()
    string(APPEND _cxx " -isystem \"${MUSL_INCLUDE_DIR}\"")
  else()
    if(NOT ASCIICHAT_CLANG_RESOURCE_DIR)
      execute_process(
        COMMAND "${CMAKE_C_COMPILER}" -print-resource-dir
        OUTPUT_VARIABLE
          _asciichat_clang_resource_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
      if(NOT _asciichat_clang_resource_dir)
        message(
          FATAL_ERROR "Unable to determine Clang resource include directory")
      endif()
      set(ASCIICHAT_CLANG_RESOURCE_DIR "${_asciichat_clang_resource_dir}"
          CACHE INTERNAL "Clang builtin resource directory" FORCE)
    else()
      set(_asciichat_clang_resource_dir "${ASCIICHAT_CLANG_RESOURCE_DIR}")
    endif()

    string(
      APPEND _c
      " -nostdinc -isystem \"${_asciichat_clang_resource_dir}/include\" -isystem \"${MUSL_INCLUDE_DIR}\""
    )

    # Keep host glibc headers out of C++ builds. When Alpine libc++ headers are
    # staged, place them before Clang's resource headers and musl's C headers so
    # libc++'s #include_next wrappers resolve cleanly into musl.
    string(APPEND _cxx " -stdlib=libc++ -Wno-unused-command-line-argument")
    if(_asciichat_alpine_libcxx_include)
      string(
        APPEND _cxx
        " -nostdinc -isystem \"${_asciichat_alpine_libcxx_include}\" -isystem \"${_asciichat_clang_resource_dir}/include\" -isystem \"${MUSL_INCLUDE_DIR}\" -D_LIBCPP_HAS_MUSL_LIBC=1"
      )
    else()
      # Pre-staging bootstrap pass (before configure_musl_post_project downloads
      # Alpine libc++). Never seed a musl command with host glibc headers.
      string(
        APPEND _cxx
        " -nostdlibinc -isystem \"${_asciichat_clang_resource_dir}/include\" -isystem \"${MUSL_INCLUDE_DIR}\" -D_LIBCPP_HAS_MUSL_LIBC=1 -D_LIBCPP_PROVIDES_DEFAULT_RUNE_TABLE=1"
      )
    endif()

    # Clang diagnoses precedence and duplicate-platform-macro patterns in
    # external musl headers; keep these diagnostics out of project output.
    string(
      APPEND _c
      " -Wno-bitwise-op-parentheses -Wno-shift-op-parentheses -Wno-macro-redefined"
    )
    string(
      APPEND _cxx
      " -Wno-bitwise-op-parentheses -Wno-shift-op-parentheses -Wno-macro-redefined"
    )
  endif()

  if(_asciichat_kernel_headers_dir)
    string(APPEND _c " -isystem \"${_asciichat_kernel_headers_dir}\"")
    string(APPEND _cxx " -isystem \"${_asciichat_kernel_headers_dir}\"")
  endif()

  if(MUSL_TARGET MATCHES "^aarch64")
    # Keep dependency builds on baseline inline atomics so no glibc-only
    # __getauxval helper from Debian's outlined-atomics init is pulled in.
    string(APPEND _c " -mno-outline-atomics")
    string(APPEND _cxx " -mno-outline-atomics")
  endif()

  string(STRIP "${_c}" _c)
  string(STRIP "${_cxx}" _cxx)
  set(${c_flags} "${_c}" PARENT_SCOPE)
  set(${cxx_flags} "${_cxx}" PARENT_SCOPE)
endfunction()

# Synthesize canonical musl link flags (CRT startup + nostdlib + linker flag)
# and standard library closures for C and C++.
function(asciichat_musl_link_flags exe_flags shared_flags c_std_libs
         cxx_std_libs)
  cmake_parse_arguments(
    PARSE_ARGV 4 _ml "STATIC_LINK;INCLUDE_LINKER_FLAG" "" "")
  _asciichat_musl_is_gcc(_is_gcc)

  set(_ld_prefix "")
  if(_ml_INCLUDE_LINKER_FLAG AND ASCIICHAT_LINKER_FLAG)
    set(_ld_prefix "${ASCIICHAT_LINKER_FLAG} ")
  endif()

  if(_ml_STATIC_LINK)
    set(_pie_flag "-static")
    set(_crt_start "\"${MUSL_LIBDIR}/crt1.o\"")
  else()
    set(_pie_flag "-static-pie")
    set(_crt_start "\"${MUSL_LIBDIR}/rcrt1.o\"")
  endif()

  set(_aarch64_order_flags "")
  if(
    MUSL_TARGET MATCHES "^aarch64" AND
    (ASCIICHAT_LINKER_TYPE
     STREQUAL
     "LLD"
     OR
     ASCIICHAT_LINKER_NAME
     STREQUAL
     "lld"
     OR
     CMAKE_LINKER_TYPE
     STREQUAL
     "LLD"
     OR
     _ld_prefix
     MATCHES
     "lld"))
    get_filename_component(
      _aarch64_order_file
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/aarch64-musl-symbol-order.order"
      ABSOLUTE)
    set(_aarch64_order_flags
        " -Wl,--symbol-ordering-file=\"${_aarch64_order_file}\" -Wl,--no-warn-symbol-ordering"
    )
  endif()

  if(_is_gcc)
    set(_exe
        "${_ld_prefix}${_pie_flag}${_aarch64_order_flags} -nostdlib -L\"${MUSL_GCC_RUNTIME_DIR}\" -L\"${MUSL_LIBDIR}\" ${_crt_start} \"${MUSL_LIBDIR}/crti.o\""
    )
    set(_shared
        "${_ld_prefix}${_aarch64_order_flags} -nostdlib -L\"${MUSL_LIBDIR}\" \"${MUSL_LIBDIR}/crti.o\""
    )
    if(MUSL_LIBGCC_PATH)
      set(_c_libs "\"${MUSL_LIBGCC_PATH}\" -lc -lm \"${MUSL_LIBDIR}/crtn.o\"")
    else()
      set(_c_libs "-lc -lm \"${MUSL_LIBDIR}/crtn.o\"")
    endif()
    set(_cxx_libs "")
    if(MUSL_LIBSTDCPP_PATH)
      string(APPEND _cxx_libs "\"${MUSL_LIBSTDCPP_PATH}\" ")
    endif()
    if(MUSL_LIBSUPCXX_PATH)
      string(APPEND _cxx_libs "\"${MUSL_LIBSUPCXX_PATH}\" ")
    endif()
    if(ALPINE_LIBUNWIND_STATIC)
      string(APPEND _cxx_libs "\"${ALPINE_LIBUNWIND_STATIC}\" ")
    endif()
    string(APPEND _cxx_libs "${_c_libs}")
  else()
    set(_exe
        "${_ld_prefix}${_pie_flag}${_aarch64_order_flags} -nostdlib -nostdlib++ -L\"${MUSL_LIBDIR}\" ${_crt_start} \"${MUSL_LIBDIR}/crti.o\""
    )
    set(_shared
        "${_ld_prefix}${_aarch64_order_flags} -nostdlib -nostdlib++ -L\"${MUSL_LIBDIR}\" \"${MUSL_LIBDIR}/crti.o\""
    )
    if(MUSL_COMPILER_RT_PATH)
      set(_c_libs
          "\"${MUSL_COMPILER_RT_PATH}\" -lc -lm \"${MUSL_LIBDIR}/crtn.o\"")
    else()
      set(_c_libs "-lc -lm \"${MUSL_LIBDIR}/crtn.o\"")
    endif()
    set(_cxx_libs "")
    if(ALPINE_LIBCXX_STATIC)
      string(APPEND _cxx_libs "\"${ALPINE_LIBCXX_STATIC}\" ")
    endif()
    if(ALPINE_LIBCXXABI_STATIC)
      string(APPEND _cxx_libs "\"${ALPINE_LIBCXXABI_STATIC}\" ")
    endif()
    if(ALPINE_LIBUNWIND_STATIC)
      string(APPEND _cxx_libs "\"${ALPINE_LIBUNWIND_STATIC}\" ")
    endif()
    string(APPEND _cxx_libs "${_c_libs}")
  endif()

  string(STRIP "${_exe}" _exe)
  string(STRIP "${_shared}" _shared)
  string(STRIP "${_c_libs}" _c_libs)
  string(STRIP "${_cxx_libs}" _cxx_libs)

  set(${exe_flags} "${_exe}" PARENT_SCOPE)
  set(${shared_flags} "${_shared}" PARENT_SCOPE)
  set(${c_std_libs} "${_c_libs}" PARENT_SCOPE)
  set(${cxx_std_libs} "${_cxx_libs}" PARENT_SCOPE)
endfunction()

# Canonical list of linker + musl cache variables to forward into isolated CMake
# child projects (CachedChildLibrary, Quic, WebRTC). Pure function (safe to
# include without side effects in minimal test fixtures).
function(asciichat_musl_cmake_args out_var)
  cmake_parse_arguments(PARSE_ARGV 1 _mca "AS_DEFINE_ARGS" "" "")
  set(_vars
      CMAKE_LINKER_TYPE CMAKE_C_USING_LINKER_WILD CMAKE_CXX_USING_LINKER_WILD
      CMAKE_C_USING_LINKER_MODE CMAKE_CXX_USING_LINKER_MODE)
  if(USE_MUSL)
    list(
      APPEND
      _vars
      USE_MUSL
      DEPENDENCY_CACHE_SRC_DIR
      DEPENDENCY_CACHE_BUILD_DIR
      ASCIICHAT_MUSL_SYSROOT
      ASCIICHAT_MUSL_STAGED_SYSROOT
      CMAKE_SYSTEM_PROCESSOR
      MUSL_TARGET
      MUSL_INCLUDE_DIR
      MUSL_LIBDIR
      KERNEL_HEADERS_DIR
      ALPINE_LIBCXX_INCLUDE_DIR
      ASCIICHAT_LINKER_TYPE
      ASCIICHAT_LINKER_FLAG
      ASCIICHAT_LINKER_EXECUTABLE)
  endif()
  list(REMOVE_DUPLICATES _vars)

  if(_mca_AS_DEFINE_ARGS)
    set(_result)
    foreach(_v IN LISTS _vars)
      if(DEFINED ${_v} AND NOT "${${_v}}" STREQUAL "")
        list(APPEND _result "-D${_v}:STRING=${${_v}}")
      endif()
    endforeach()
    set(${out_var} "${_result}" PARENT_SCOPE)
  else()
    set(${out_var} "${_vars}" PARENT_SCOPE)
  endif()
endfunction()
