# =============================================================================
# MuslDep.cmake - Composable setup and build helpers for musl dependencies
# =============================================================================
# Single entry point for building external musl dependencies (Autotools, custom
# ./configure, Make, Perl Configure, Meson, and isolated CMake subprojects).
#
# Functions provided:
#   - asciichat_musl_normalize_flags(<out_var> <flags...>)
#       Parses CMake/shell-quoted flag strings into clean whitespace-safe flags
#       for Autoconf/Make/Meson environments.
#
#   - asciichat_musl_prepare_env(<OUT_PREFIX>
#       [LANGUAGE C|CXX] [STATIC_LINK]
#       [OMIT_STD_LIBS_FROM_LDFLAGS]
#       [INCLUDE_DIRS ...] [LIB_DIRS ...]
#       [EXTRA_CFLAGS ...] [EXTRA_CXXFLAGS ...] [EXTRA_CPPFLAGS ...]
#       [EXTRA_LDFLAGS ...] [EXTRA_LIBS ...]
#       [PKG_CONFIG_DIRS ...] [EXTRA_ENV ...] [CACHE_INPUTS ...])
#       Prepares <OUT_PREFIX>_{CC,CXX,AR,RANLIB,CFLAGS,CXXFLAGS,CPPFLAGS,
#       LDFLAGS,LIBS,HOST,LINKER_FLAG,ENV_CMD,CACHE_KEY}.
#
#   - asciichat_musl_autotools_project(<NAME>
#       [TARGET_NAME <target>] [CACHE_NAME <dir>]
#       [URL <url> URL_HASH <hash>] [SOURCE_DIR <dir>]
#       [PREFIX <dir>] [PREFIX_VAR <var>] [BUILD_DIR_VAR <var>]
#       [CONFIGURE_SCRIPT <path>] [NO_DEFAULT_AUTOTOOLS_ARGS]
#       [CONFIGURE_ARGS ...] [BUILD_COMMAND ... | BUILD_ARGS ...]
#       [INSTALL_COMMAND ... | INSTALL_ARGS ...] [PASS_ENV_TO_BUILD]
#       [DEPENDS ...] [ARCHIVES ...] [READY_FILES ...]
#       ...all asciichat_musl_prepare_env options...)
#       Cache-checked ExternalProject_Add for Autotools & custom ./configure
#       musl dependencies.
#
#   - asciichat_musl_cmake_args(<OUT_VAR> [AS_DEFINE_ARGS])
#       Canonical variable list (or -D<VAR>:STRING=<VAL> args) for forwarding
#       linker + musl toolchain settings to isolated CMake child projects.
# =============================================================================

include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../toolchains/MuslFlags.cmake")

if(NOT USE_MUSL)
  return()
endif()

include(FetchContent)
if(NOT CMAKE_SCRIPT_MODE_FILE)
  include(ExternalProject)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../platform/Musl.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ExternalDep.cmake")

# =============================================================================
# Flag Normalization Helper (delegates to ExternalDep.cmake)
# =============================================================================
function(asciichat_musl_normalize_flags output)
  asciichat_external_normalize_flags(_normalized ${ARGN})
  set(${output} "${_normalized}" PARENT_SCOPE)
endfunction()

# Legacy internal name retained for callers/tests.
function(_musl_dependency_flags output)
  asciichat_musl_normalize_flags(_norm ${ARGN})
  set(${output} "${_norm}" PARENT_SCOPE)
endfunction()

# Validate that MUSL_DEPS_DIR_STATIC (or DEPENDENCY_CACHE_BUILD_DIR) is set.
if(NOT MUSL_DEPS_DIR_STATIC AND DEPENDENCY_CACHE_BUILD_DIR)
  set(MUSL_DEPS_DIR_STATIC "${DEPENDENCY_CACHE_BUILD_DIR}"
      CACHE PATH "Musl dependency build directory" FORCE)
endif()
if(NOT MUSL_DEPS_DIR_STATIC
   OR MUSL_DEPS_DIR_STATIC STREQUAL "" OR MUSL_DEPS_DIR_STATIC STREQUAL "/")
  message(
    FATAL_ERROR
      "MUSL_DEPS_DIR_STATIC is not properly set (value: '${MUSL_DEPS_DIR_STATIC}'). "
      "This usually means CMAKE_BUILD_TYPE was empty when the dependency cache was configured. "
      "Please specify -DCMAKE_BUILD_TYPE=Release (or Debug) on the command line."
  )
endif()

# Ensure kernel headers are staged (handles standalone includes in unit tests
# where configure_musl_post_project() did not run first).
if(NOT KERNEL_HEADERS_DIR OR NOT EXISTS "${KERNEL_HEADERS_DIR}/.complete")
  asciichat_musl_stage_kernel_headers()
endif()

# Ensure canonical compile flags and linker flags are populated even when
# MuslDep.cmake is included standalone (without configure_musl_post_project).
asciichat_musl_compile_flags(_asciichat_musl_dep_c_raw
                             _asciichat_musl_dep_cxx_raw INCLUDE_TARGET_FLAG)
asciichat_musl_normalize_flags(
  MUSL_KERNEL_CFLAGS "${_asciichat_musl_dep_c_raw}")
asciichat_musl_normalize_flags(MUSL_DEP_CFLAGS "${_asciichat_musl_dep_c_raw}")
asciichat_musl_normalize_flags(MUSL_DEP_CXXFLAGS
                               "${_asciichat_musl_dep_cxx_raw}")

# Build canonical MUSL_DEP_LDFLAGS (prepends the resolved linker flag when not
# already present in CMAKE_EXE_LINKER_FLAGS).
set(_asciichat_musl_dep_ld_prefix "")
if(ASCIICHAT_LINKER_FLAG
   AND NOT CMAKE_EXE_LINKER_FLAGS MATCHES "(-fuse-ld=|--ld-path=)")
  set(_asciichat_musl_dep_ld_prefix "${ASCIICHAT_LINKER_FLAG}")
endif()
asciichat_musl_normalize_flags(
  MUSL_DEP_LDFLAGS "${_asciichat_musl_dep_ld_prefix}"
  "${CMAKE_EXE_LINKER_FLAGS}" "${CMAKE_C_STANDARD_LIBRARIES}")

# Ensure staged sysroot and toolchain cache key exist when invoked standalone.
if(DEPENDENCY_CACHE_BUILD_DIR)
  asciichat_musl_stage_sysroot()
endif()
if(NOT ASCIICHAT_MUSL_TOOLCHAIN_ID)
  string(
    SHA256 _standalone_musl_id
    "${CMAKE_C_COMPILER}|${CMAKE_C_COMPILER_VERSION}|${MUSL_TARGET}|${ASCIICHAT_LINKER_TYPE}|${ASCIICHAT_LINKER_FLAG}|${MUSL_DEP_CFLAGS}|${MUSL_DEP_LDFLAGS}|${CMAKE_BUILD_TYPE}"
  )
  string(SUBSTRING "${_standalone_musl_id}" 0 16 _standalone_musl_id)
  set(ASCIICHAT_MUSL_TOOLCHAIN_ID "${_standalone_musl_id}"
      CACHE INTERNAL "Canonical musl toolchain cache key" FORCE)
endif()

message(STATUS "Building dependencies from source for musl libc...")
message(
  STATUS
    "  dependency compiler: ${CMAKE_C_COMPILER} (target: ${MUSL_TARGET}, linker: ${ASCIICHAT_LINKER_NAME})"
)

# =============================================================================
# Level 1: asciichat_musl_prepare_env(<OUT_PREFIX> ...)
# =============================================================================
function(asciichat_musl_prepare_env out_prefix)
  set(_options STATIC_LINK OMIT_STD_LIBS_FROM_LDFLAGS)
  set(_one_value LANGUAGE)
  set(_multi_value
      INCLUDE_DIRS
      LIB_DIRS
      EXTRA_CFLAGS
      EXTRA_CXXFLAGS
      EXTRA_CPPFLAGS
      EXTRA_LDFLAGS
      EXTRA_LIBS
      PKG_CONFIG_DIRS
      EXTRA_ENV
      CACHE_INPUTS)
  cmake_parse_arguments(PARSE_ARGV 1 _pe "${_options}" "${_one_value}"
                        "${_multi_value}")

  if(NOT _pe_LANGUAGE)
    set(_pe_LANGUAGE "C")
  endif()
  _asciichat_musl_is_gcc(_is_gcc)

  set(_cc "${CMAKE_C_COMPILER}")
  set(_cxx "${CMAKE_CXX_COMPILER}")
  set(_ar "${CMAKE_AR}")
  set(_ranlib "${CMAKE_RANLIB}")

  set(_sysroot "${ASCIICHAT_MUSL_STAGED_SYSROOT}")
  if(NOT _sysroot AND ASCIICHAT_MUSL_SYSROOT)
    set(_sysroot "${ASCIICHAT_MUSL_SYSROOT}")
  endif()
  set(_use_clang_sysroot FALSE)
  if(NOT _is_gcc AND _sysroot AND EXISTS "${_sysroot}/usr/lib/libc.a")
    set(_use_clang_sysroot TRUE)
  endif()

  asciichat_musl_compile_flags(_base_c _base_cxx INCLUDE_TARGET_FLAG)
  set(_sysroot_flag "")
  set(_clang_c_rt_flags)
  set(_clang_cxx_rt_flags)
  if(_use_clang_sysroot)
    set(_sysroot_flag "--sysroot=${_sysroot}")
    set(_static_flag "-static-pie")
    if(_pe_STATIC_LINK)
      set(_static_flag "-static")
    endif()
    # Include runtime/linker driver flags in CFLAGS/CXXFLAGS as well as LDFLAGS
    # (with -Qunused-arguments for -c compiles) so Autoconf compiler probes that
    # compile and link using only $CC $CFLAGS $CPPFLAGS (such as GMP's
    # GMP_PROG_CC_WORKS) link against compiler-rt + musl static-PIE instead of
    # falling back to dynamic libgcc_s.so.1 under --sysroot.
    set(_clang_common_rt_flags "--rtlib=compiler-rt" "${_static_flag}"
        "${ASCIICHAT_LINKER_FLAG}" "-Qunused-arguments")
    set(_clang_c_rt_flags ${_clang_common_rt_flags} "--unwindlib=none")
    set(_clang_cxx_rt_flags ${_clang_common_rt_flags} "--unwindlib=libunwind")
  endif()

  set(_inc_flags)
  foreach(_dir IN LISTS _pe_INCLUDE_DIRS)
    if(_dir)
      list(APPEND _inc_flags "-I${_dir}")
    endif()
  endforeach()

  set(_lib_dir_flags)
  foreach(_dir IN LISTS _pe_LIB_DIRS)
    if(_dir)
      list(APPEND _lib_dir_flags "-L${_dir}")
    endif()
  endforeach()

  asciichat_musl_normalize_flags(
    _cflags "${_sysroot_flag}" "${_base_c}" ${_clang_c_rt_flags} ${_inc_flags}
    ${_pe_EXTRA_CFLAGS})
  asciichat_musl_normalize_flags(
    _cxxflags "${_sysroot_flag}" "${_base_cxx}" ${_clang_cxx_rt_flags}
    ${_inc_flags} ${_pe_EXTRA_CXXFLAGS})
  asciichat_musl_normalize_flags(_cppflags ${_inc_flags} ${_pe_EXTRA_CPPFLAGS})

  # Linker flags & library closure (no shell wrappers needed: Clang uses
  # --sysroot + --rtlib=compiler-rt directly so LDFLAGS contains zero .o/.a
  # CRT objects that could confuse Libtool; GCC uses explicit musl flags).
  if(_use_clang_sysroot)
    set(_rt_ld_flags "--target=${MUSL_TARGET}" "--sysroot=${_sysroot}")
    set(_rt_libs)
    if(_pe_LANGUAGE STREQUAL "CXX")
      list(APPEND _rt_ld_flags ${_clang_cxx_rt_flags} "--stdlib=libc++")
      list(APPEND _rt_libs "-lc++abi")
    else()
      list(APPEND _rt_ld_flags ${_clang_c_rt_flags})
    endif()
    asciichat_musl_normalize_flags(_ldflags ${_rt_ld_flags} ${_lib_dir_flags}
                                   ${_pe_EXTRA_LDFLAGS})
    asciichat_musl_normalize_flags(_libs ${_pe_EXTRA_LIBS} ${_rt_libs})
  else()
    set(_link_opts INCLUDE_LINKER_FLAG)
    if(_pe_STATIC_LINK)
      list(APPEND _link_opts STATIC_LINK)
    endif()
    asciichat_musl_link_flags(_exe_link _shared_link _c_std_libs _cxx_std_libs
                              ${_link_opts})
    set(_std_libs "${_c_std_libs}")
    if(_pe_LANGUAGE STREQUAL "CXX")
      set(_std_libs "${_cxx_std_libs}")
    endif()
    set(_target_ld_flag "")
    if(NOT _is_gcc AND MUSL_TARGET)
      set(_target_ld_flag "--target=${MUSL_TARGET}")
    endif()
    if(_pe_OMIT_STD_LIBS_FROM_LDFLAGS)
      asciichat_musl_normalize_flags(
        _ldflags "${_target_ld_flag}" "${_exe_link}" ${_lib_dir_flags}
        ${_pe_EXTRA_LDFLAGS})
      asciichat_musl_normalize_flags(_libs ${_pe_EXTRA_LIBS} "${_std_libs}")
    else()
      asciichat_musl_normalize_flags(
        _ldflags "${_target_ld_flag}" "${_exe_link}" ${_lib_dir_flags}
        ${_pe_EXTRA_LDFLAGS} "${_std_libs}")
      asciichat_musl_normalize_flags(_libs ${_pe_EXTRA_LIBS})
    endif()
  endif()

  # Assemble `cmake -E env ... --` command prefix.
  set(_env_cmd "${CMAKE_COMMAND}" -E env "CC=${_cc}" "CFLAGS=${_cflags}")
  if(_pe_LANGUAGE STREQUAL "CXX")
    list(APPEND _env_cmd "CXX=${_cxx}" "CXXFLAGS=${_cxxflags}")
  endif()
  if(_cppflags)
    list(APPEND _env_cmd "CPPFLAGS=${_cppflags}")
  endif()
  list(APPEND _env_cmd "LDFLAGS=${_ldflags}")
  if(_libs)
    list(APPEND _env_cmd "LIBS=${_libs}")
  endif()
  if(_ar)
    list(APPEND _env_cmd "AR=${_ar}")
  endif()
  if(_ranlib)
    list(APPEND _env_cmd "RANLIB=${_ranlib}")
  endif()
  if(_pe_PKG_CONFIG_DIRS)
    list(JOIN _pe_PKG_CONFIG_DIRS ":" _pc_joined)
    list(APPEND _env_cmd "PKG_CONFIG_PATH=" "PKG_CONFIG_LIBDIR=${_pc_joined}")
  endif()
  foreach(_kv IN LISTS _pe_EXTRA_ENV)
    list(APPEND _env_cmd "${_kv}")
  endforeach()
  list(APPEND _env_cmd "--")

  # Compute deterministic cache key covering toolchain + all dependency inputs.
  string(
    SHA256 _cache_key
    "${ASCIICHAT_MUSL_TOOLCHAIN_ID}|${_pe_LANGUAGE}|${_use_clang_sysroot}|${_pe_STATIC_LINK}|${_cc}|${_cxx}|${_cflags}|${_cxxflags}|${_cppflags}|${_ldflags}|${_libs}|${_pe_PKG_CONFIG_DIRS}|${_pe_EXTRA_ENV}|${_pe_CACHE_INPUTS}"
  )
  string(SUBSTRING "${_cache_key}" 0 16 _cache_key)

  set(${out_prefix}_CC "${_cc}" PARENT_SCOPE)
  set(${out_prefix}_CXX "${_cxx}" PARENT_SCOPE)
  set(${out_prefix}_AR "${_ar}" PARENT_SCOPE)
  set(${out_prefix}_RANLIB "${_ranlib}" PARENT_SCOPE)
  set(${out_prefix}_CFLAGS "${_cflags}" PARENT_SCOPE)
  set(${out_prefix}_CXXFLAGS "${_cxxflags}" PARENT_SCOPE)
  set(${out_prefix}_CPPFLAGS "${_cppflags}" PARENT_SCOPE)
  set(${out_prefix}_LDFLAGS "${_ldflags}" PARENT_SCOPE)
  set(${out_prefix}_LIBS "${_libs}" PARENT_SCOPE)
  set(${out_prefix}_HOST "--host=${MUSL_TARGET}" PARENT_SCOPE)
  set(${out_prefix}_LINKER_FLAG "${ASCIICHAT_LINKER_FLAG}" PARENT_SCOPE)
  set(${out_prefix}_ENV_CMD "${_env_cmd}" PARENT_SCOPE)
  set(${out_prefix}_CACHE_KEY "${_cache_key}" PARENT_SCOPE)
endfunction()

# =============================================================================
# Level 2: asciichat_musl_autotools_project(<NAME> ...)
# =============================================================================
# Thin backwards-compatible wrapper delegating to
# asciichat_external_autotools_project() with legacy default target
# `<name>-musl`.
function(asciichat_musl_autotools_project name)
  cmake_parse_arguments(PARSE_ARGV 1 _asciichat_mp ""
                        "TARGET_NAME;PREFIX_VAR;BUILD_DIR_VAR" "")
  set(_extra_args)
  if(NOT _asciichat_mp_TARGET_NAME)
    list(APPEND _extra_args TARGET_NAME "${name}-musl")
  endif()
  asciichat_external_autotools_project("${name}" ${_extra_args} ${ARGN})
  if(_asciichat_mp_PREFIX_VAR)
    set(${_asciichat_mp_PREFIX_VAR} "${${_asciichat_mp_PREFIX_VAR}}"
        PARENT_SCOPE)
  endif()
  if(_asciichat_mp_BUILD_DIR_VAR)
    set(${_asciichat_mp_BUILD_DIR_VAR} "${${_asciichat_mp_BUILD_DIR_VAR}}"
        PARENT_SCOPE)
  endif()
endfunction()

# Save current output directories (restored by individual dependency files).
set(_SAVED_ARCHIVE_OUTPUT_DIR ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY})
set(_SAVED_LIBRARY_OUTPUT_DIR ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
