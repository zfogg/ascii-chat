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
#       [LANGUAGE C|CXX] [USE_WRAPPER] [STATIC_LINK]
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

# =============================================================================
# Flag Normalization Helper
# =============================================================================
# ExternalProject embeds logged commands in a quoted CMake string. Autoconf
# then expands $CFLAGS and $LDFLAGS without interpreting embedded quotes.
# Parse the toolchain's shell syntax once, before either expansion.
function(asciichat_musl_normalize_flags output)
  string(JOIN " " _flags ${ARGN})
  separate_arguments(_words UNIX_COMMAND "${_flags}")
  foreach(_word IN LISTS _words)
    if(_word MATCHES "[ \t\n]")
      message(
        FATAL_ERROR
          "Autoconf requires whitespace-free musl flag paths: ${_word}")
    endif()
  endforeach()
  list(JOIN _words " " _normalized)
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

# Ensure shared wrappers and toolchain cache key exist when invoked standalone.
if(NOT ASCIICHAT_MUSL_CC_WRAPPER AND DEPENDENCY_CACHE_BUILD_DIR)
  asciichat_musl_generate_wrappers()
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
  set(_options USE_WRAPPER STATIC_LINK OMIT_STD_LIBS_FROM_LDFLAGS)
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

  # Select compiler & archiver paths.
  if(_pe_USE_WRAPPER AND ASCIICHAT_MUSL_CC_WRAPPER)
    set(_cc "${ASCIICHAT_MUSL_CC_WRAPPER}")
    set(_cxx "${ASCIICHAT_MUSL_CXX_WRAPPER}")
  else()
    set(_cc "${CMAKE_C_COMPILER}")
    set(_cxx "${CMAKE_CXX_COMPILER}")
  endif()
  set(_ar "${CMAKE_AR}")
  set(_ranlib "${CMAKE_RANLIB}")

  # Base C and C++ compile flags (when USE_WRAPPER is set, the wrapper already
  # injects --target=<MUSL_TARGET>, so omit it from CFLAGS to avoid
  # duplication).
  if(_pe_USE_WRAPPER)
    asciichat_musl_compile_flags(_base_c _base_cxx)
  else()
    asciichat_musl_compile_flags(_base_c _base_cxx INCLUDE_TARGET_FLAG)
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

  asciichat_musl_normalize_flags(_cflags "${_base_c}" ${_inc_flags}
                                 ${_pe_EXTRA_CFLAGS})
  asciichat_musl_normalize_flags(_cxxflags "${_base_cxx}" ${_inc_flags}
                                 ${_pe_EXTRA_CXXFLAGS})
  asciichat_musl_normalize_flags(_cppflags ${_inc_flags} ${_pe_EXTRA_CPPFLAGS})

  # Linker flags & library closure.
  if(_pe_USE_WRAPPER)
    # The link-aware wrapper injects the selected linker, -static-pie,
    # -nostdlib, CRT startup/teardown objects, and runtime archives only in link
    # mode. Keep LDFLAGS strictly to dependency search dirs + custom flags so
    # Libtool never embeds CRT/compiler-rt archives into static libraries.
    asciichat_musl_normalize_flags(_ldflags ${_lib_dir_flags}
                                   ${_pe_EXTRA_LDFLAGS})
    asciichat_musl_normalize_flags(_libs ${_pe_EXTRA_LIBS})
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
    "${ASCIICHAT_MUSL_TOOLCHAIN_ID}|${_pe_LANGUAGE}|${_pe_USE_WRAPPER}|${_pe_STATIC_LINK}|${_cc}|${_cxx}|${_cflags}|${_cxxflags}|${_cppflags}|${_ldflags}|${_libs}|${_pe_PKG_CONFIG_DIRS}|${_pe_EXTRA_ENV}|${_pe_CACHE_INPUTS}"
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
function(asciichat_musl_autotools_project name)
  set(_options USE_WRAPPER STATIC_LINK OMIT_STD_LIBS_FROM_LDFLAGS
      NO_DEFAULT_AUTOTOOLS_ARGS PASS_ENV_TO_BUILD)
  set(_one_value
      TARGET_NAME
      CACHE_NAME
      LANGUAGE
      URL
      URL_HASH
      SOURCE_DIR
      PREFIX
      PREFIX_VAR
      BUILD_DIR_VAR
      CONFIGURE_SCRIPT
      MAKE_PROGRAM)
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
      CACHE_INPUTS
      CONFIGURE_ARGS
      BUILD_COMMAND
      BUILD_ARGS
      INSTALL_COMMAND
      INSTALL_ARGS
      DEPENDS
      ARCHIVES
      READY_FILES)
  cmake_parse_arguments(PARSE_ARGV 1 _ap "${_options}" "${_one_value}"
                        "${_multi_value}")

  if(NOT _ap_TARGET_NAME)
    set(_ap_TARGET_NAME "${name}-musl")
  endif()
  if(NOT _ap_CACHE_NAME)
    set(_ap_CACHE_NAME "${name}")
  endif()
  if(NOT _ap_SOURCE_DIR)
    set(_ap_SOURCE_DIR "${DEPENDENCY_CACHE_SRC_DIR}/${name}")
  endif()
  if(NOT _ap_CONFIGURE_SCRIPT)
    set(_ap_CONFIGURE_SCRIPT "<SOURCE_DIR>/configure")
  endif()
  if(NOT _ap_MAKE_PROGRAM)
    set(_ap_MAKE_PROGRAM "make")
  endif()

  # Prepare environment and cache key (including configure/build/install args).
  set(_env_args)
  if(_ap_LANGUAGE)
    list(APPEND _env_args LANGUAGE "${_ap_LANGUAGE}")
  endif()
  if(_ap_USE_WRAPPER)
    list(APPEND _env_args USE_WRAPPER)
  endif()
  if(_ap_STATIC_LINK)
    list(APPEND _env_args STATIC_LINK)
  endif()
  if(_ap_OMIT_STD_LIBS_FROM_LDFLAGS)
    list(APPEND _env_args OMIT_STD_LIBS_FROM_LDFLAGS)
  endif()
  foreach(
    _mv
    IN
    ITEMS
    INCLUDE_DIRS
    LIB_DIRS
    EXTRA_CFLAGS
    EXTRA_CXXFLAGS
    EXTRA_CPPFLAGS
    EXTRA_LDFLAGS
    EXTRA_LIBS
    PKG_CONFIG_DIRS
    EXTRA_ENV)
    if(_ap_${_mv})
      list(APPEND _env_args ${_mv} ${_ap_${_mv}})
    endif()
  endforeach()
  list(
    APPEND
    _env_args
    CACHE_INPUTS
    "${_ap_URL}"
    "${_ap_URL_HASH}"
    "${_ap_CONFIGURE_SCRIPT}"
    "${_ap_NO_DEFAULT_AUTOTOOLS_ARGS}"
    "${_ap_CONFIGURE_ARGS}"
    "${_ap_BUILD_COMMAND}"
    "${_ap_BUILD_ARGS}"
    "${_ap_INSTALL_COMMAND}"
    "${_ap_INSTALL_ARGS}"
    ${_ap_CACHE_INPUTS})

  asciichat_musl_prepare_env(_ap_env ${_env_args})

  if(_ap_PREFIX)
    set(_prefix "${_ap_PREFIX}")
  else()
    set(_prefix
        "${DEPENDENCY_CACHE_BUILD_DIR}/${_ap_CACHE_NAME}/${_ap_env_CACHE_KEY}/install"
    )
  endif()
  set(_build_dir
      "${DEPENDENCY_CACHE_BUILD_DIR}/${_ap_CACHE_NAME}/${_ap_env_CACHE_KEY}/build"
  )

  file(MAKE_DIRECTORY "${_prefix}/include" "${_prefix}/lib")

  # Resolve archive paths (relative paths are placed under ${_prefix}/lib).
  set(_byproducts)
  foreach(_arch IN LISTS _ap_ARCHIVES)
    if(IS_ABSOLUTE "${_arch}")
      list(APPEND _byproducts "${_arch}")
    else()
      list(APPEND _byproducts "${_prefix}/lib/${_arch}")
    endif()
  endforeach()

  set(_ready_checks)
  foreach(_rf IN LISTS _ap_READY_FILES)
    if(IS_ABSOLUTE "${_rf}")
      list(APPEND _ready_checks "${_rf}")
    else()
      list(APPEND _ready_checks "${_prefix}/${_rf}")
    endif()
  endforeach()

  set(_ready_stamp "${_prefix}/.ready-${_ap_TARGET_NAME}")
  set(_cached TRUE)
  if(NOT _byproducts AND NOT _ready_checks)
    set(_cached FALSE)
  else()
    foreach(_check IN LISTS _byproducts _ready_checks)
      if(NOT EXISTS "${_check}")
        set(_cached FALSE)
        break()
      endif()
    endforeach()
    if(_cached AND NOT EXISTS "${_ready_stamp}")
      set(_cached FALSE)
    endif()
  endif()

  if(_cached)
    add_custom_target(${_ap_TARGET_NAME})
    if(_ap_DEPENDS)
      add_dependencies(${_ap_TARGET_NAME} ${_ap_DEPENDS})
    endif()
    message(
      STATUS
        "  ${BoldGreen}${name}${ColorReset} (musl) found in cache: ${BoldMagenta}${_prefix}${ColorReset}"
    )
  else()
    set(_download_args)
    if(_ap_URL)
      list(APPEND _download_args URL "${_ap_URL}")
      if(_ap_URL_HASH)
        list(APPEND _download_args URL_HASH "${_ap_URL_HASH}")
      endif()
      list(APPEND _download_args DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    else()
      # CMake strips empty strings when expanding list variables, so use a
      # non-empty no-op command instead of DOWNLOAD_COMMAND "".
      list(
        APPEND
        _download_args
        DOWNLOAD_COMMAND
        "${CMAKE_COMMAND}"
        -E
        true
        UPDATE_COMMAND
        "${CMAKE_COMMAND}"
        -E
        true)
    endif()

    set(_default_cfg_args)
    if(NOT _ap_NO_DEFAULT_AUTOTOOLS_ARGS)
      set(_default_cfg_args "--host=${MUSL_TARGET}" "--prefix=${_prefix}"
          "--libdir=${_prefix}/lib" --enable-static --disable-shared)
    endif()

    if(_ap_BUILD_COMMAND)
      set(_build_cmd ${_ap_BUILD_COMMAND})
    else()
      set(_build_cmd "${_ap_MAKE_PROGRAM}" -j ${_ap_BUILD_ARGS})
    endif()
    if(_ap_PASS_ENV_TO_BUILD)
      set(_build_cmd ${_ap_env_ENV_CMD} ${_build_cmd})
    endif()

    if(_ap_INSTALL_COMMAND)
      set(_install_cmd ${_ap_INSTALL_COMMAND})
    elseif(_ap_INSTALL_ARGS)
      set(_install_cmd "${_ap_MAKE_PROGRAM}" ${_ap_INSTALL_ARGS})
    else()
      set(_install_cmd "${_ap_MAKE_PROGRAM}" install)
    endif()
    if(_ap_PASS_ENV_TO_BUILD)
      set(_install_cmd ${_ap_env_ENV_CMD} ${_install_cmd})
    endif()

    set(_depends_args)
    if(_ap_DEPENDS)
      set(_depends_args DEPENDS ${_ap_DEPENDS})
    endif()

    set(_byproduct_args)
    if(_byproducts)
      set(_byproduct_args INSTALL_BYPRODUCTS ${_byproducts})
    endif()

    set(_resolved_cfg_args)
    foreach(_arg IN LISTS _ap_CONFIGURE_ARGS)
      string(REPLACE "<PREFIX>" "${_prefix}" _arg "${_arg}")
      list(APPEND _resolved_cfg_args "${_arg}")
    endforeach()

    externalproject_add(
      ${_ap_TARGET_NAME} ${_download_args}
      SOURCE_DIR "${_ap_SOURCE_DIR}"
      PREFIX "${_build_dir}"
      STAMP_DIR "${_build_dir}/stamps"
      UPDATE_DISCONNECTED 1
      BUILD_ALWAYS 0
      CONFIGURE_COMMAND
        ${_ap_env_ENV_CMD} ${_ap_CONFIGURE_SCRIPT} ${_default_cfg_args}
        ${_resolved_cfg_args}
      BUILD_COMMAND ${_build_cmd}
      INSTALL_COMMAND ${_install_cmd}
      COMMAND
        "${CMAKE_COMMAND}" -E touch "${_ready_stamp}" ${_byproduct_args}
        ${_depends_args}
      LOG_DOWNLOAD TRUE
      LOG_CONFIGURE TRUE
      LOG_BUILD TRUE
      LOG_INSTALL TRUE
      LOG_OUTPUT_ON_FAILURE TRUE)
  endif()

  if(_ap_PREFIX_VAR)
    set(${_ap_PREFIX_VAR} "${_prefix}" PARENT_SCOPE)
  endif()
  if(_ap_BUILD_DIR_VAR)
    set(${_ap_BUILD_DIR_VAR} "${_build_dir}" PARENT_SCOPE)
  endif()
endfunction()

# Save current output directories (restored by individual dependency files).
set(_SAVED_ARCHIVE_OUTPUT_DIR ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY})
set(_SAVED_LIBRARY_OUTPUT_DIR ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
