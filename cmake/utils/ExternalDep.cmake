# =============================================================================
# ExternalDep.cmake - Platform-agnostic external dependency build helpers
# =============================================================================
# Unified helpers so source-built dependencies in cmake/deps/ use ONE
# download/configure/build/install invocation and ONE canonical `<name>-build`
# target across musl, iOS, Emscripten/WASM, and native Linux/macOS builds.
#
# Functions provided:
#   - asciichat_external_normalize_flags(<out_var> <flags...>)
#   - asciichat_ios_prepare_env(<OUT_PREFIX> [SINGLE_ARCH] [MIN_VERSION <ver>]
#       [AUTOCONF_HOST_ARM <arm|aarch64>])
#   - asciichat_external_prepare_env(<OUT_PREFIX> ...)
#   - asciichat_external_autotools_project(<NAME> ...)
# =============================================================================

include_guard(GLOBAL)

if(NOT CMAKE_SCRIPT_MODE_FILE)
  include(ExternalProject)
endif()

# =============================================================================
# Flag Normalization Helper
# =============================================================================
# ExternalProject embeds logged commands in a quoted CMake string, and Autoconf
# expands $CFLAGS/$LDFLAGS without interpreting embedded quotes. Parse shell
# syntax once up front so flag variables are clean and whitespace-safe.
function(asciichat_external_normalize_flags output)
  string(JOIN " " _flags ${ARGN})
  separate_arguments(_words UNIX_COMMAND "${_flags}")
  foreach(_word IN LISTS _words)
    if(_word MATCHES "[ \t\n]")
      message(
        FATAL_ERROR "Autoconf requires whitespace-free flag paths: ${_word}")
    endif()
  endforeach()
  list(JOIN _words " " _normalized)
  set(${output} "${_normalized}" PARENT_SCOPE)
endfunction()

# =============================================================================
# iOS Cross-Compile Environment Helper
# =============================================================================
function(asciichat_ios_prepare_env out_prefix)
  cmake_parse_arguments(PARSE_ARGV 1 _ios "SINGLE_ARCH"
                        "MIN_VERSION;AUTOCONF_HOST_ARM" "")

  string(TOLOWER "${CMAKE_OSX_SYSROOT}" _sysroot_lower)
  if(BUILD_IOS_SIM OR _sysroot_lower MATCHES "iphonesimulator")
    set(_sdk_name "iphonesimulator")
    set(_variant "sim")
    set(_min_flag "-mios-simulator-version-min")
  else()
    set(_sdk_name "iphoneos")
    set(_variant "device")
    set(_min_flag "-miphoneos-version-min")
  endif()

  # Cache xcrun lookup per SDK name so xcrun runs at most once per configure.
  set(_sdk_cache_var "_ASCIICHAT_IOS_SDK_PATH_${_sdk_name}")
  if(NOT DEFINED ${_sdk_cache_var} OR NOT ${_sdk_cache_var})
    execute_process(
      COMMAND xcrun --sdk "${_sdk_name}" --show-sdk-path
      OUTPUT_VARIABLE _sdk_path OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
    set(${_sdk_cache_var} "${_sdk_path}"
        CACHE INTERNAL "Cached xcrun SDK path for ${_sdk_name}" FORCE)
  else()
    set(_sdk_path "${${_sdk_cache_var}}")
  endif()

  set(_arches "${CMAKE_OSX_ARCHITECTURES}")
  if(NOT _arches)
    set(_arches "arm64")
  endif()
  list(LENGTH _arches _arch_count)
  if(_ios_SINGLE_ARCH AND NOT _arch_count EQUAL 1)
    message(
      FATAL_ERROR
        "iOS build requires a single target architecture in CMAKE_OSX_ARCHITECTURES (got: ${_arches})"
    )
  endif()
  list(GET _arches 0 _primary_arch)

  set(_arch_flags "")
  foreach(_a IN LISTS _arches)
    string(APPEND _arch_flags " -arch ${_a}")
  endforeach()
  string(STRIP "${_arch_flags}" _arch_flags)

  if(CMAKE_OSX_DEPLOYMENT_TARGET)
    set(_min_version "${CMAKE_OSX_DEPLOYMENT_TARGET}")
  elseif(_ios_MIN_VERSION)
    set(_min_version "${_ios_MIN_VERSION}")
  else()
    set(_min_version "16.0")
  endif()

  set(_arm_host "${_ios_AUTOCONF_HOST_ARM}")
  if(NOT _arm_host)
    set(_arm_host "aarch64")
  endif()
  if(_primary_arch STREQUAL "x86_64")
    set(_autoconf_host "x86_64-apple-darwin")
  elseif(_primary_arch MATCHES "^(arm64|aarch64)$")
    set(_autoconf_host "${_arm_host}-apple-darwin")
  else()
    set(_autoconf_host "${_primary_arch}-apple-darwin")
  endif()

  set(_flags
      "-isysroot ${_sdk_path} ${_arch_flags} ${_min_flag}=${_min_version}")

  set(${out_prefix}_SDK_NAME "${_sdk_name}" PARENT_SCOPE)
  set(${out_prefix}_SDK_PATH "${_sdk_path}" PARENT_SCOPE)
  set(${out_prefix}_VARIANT "${_variant}" PARENT_SCOPE)
  set(${out_prefix}_MIN_VERSION "${_min_version}" PARENT_SCOPE)
  set(${out_prefix}_MIN_VERSION_FLAG "${_min_flag}" PARENT_SCOPE)
  set(${out_prefix}_ARCHES "${_arches}" PARENT_SCOPE)
  set(${out_prefix}_ARCH "${_primary_arch}" PARENT_SCOPE)
  set(${out_prefix}_ARCH_FLAGS "${_arch_flags}" PARENT_SCOPE)
  set(${out_prefix}_AUTOCONF_HOST "${_autoconf_host}" PARENT_SCOPE)
  set(${out_prefix}_FLAGS "${_flags}" PARENT_SCOPE)
endfunction()

# =============================================================================
# Level 1: Platform-Agnostic Environment & Cache-Key Builder
# =============================================================================
function(asciichat_external_prepare_env out_prefix)
  set(_options
      "USE_WRAPPER;STATIC_LINK;OMIT_STD_LIBS_FROM_LDFLAGS;SINGLE_ARCH;ISOLATE_PKG_CONFIG"
  )
  set(_one_value "LANGUAGE;MIN_VERSION;AUTOCONF_HOST_ARM")
  set(_multi_value
      "INCLUDE_DIRS;LIB_DIRS;EXTRA_CFLAGS;EXTRA_CXXFLAGS;EXTRA_CPPFLAGS;EXTRA_LDFLAGS;EXTRA_LIBS;PKG_CONFIG_DIRS;EXTRA_ENV;CACHE_INPUTS"
  )
  cmake_parse_arguments(PARSE_ARGV 1 _pe "${_options}" "${_one_value}"
                        "${_multi_value}")

  if(NOT _pe_LANGUAGE)
    set(_pe_LANGUAGE "C")
  endif()

  # musl Linux static-PIE: delegate directly to MuslDep.cmake.
  if(USE_MUSL)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/MuslDep.cmake")
    set(_m_args LANGUAGE "${_pe_LANGUAGE}")
    foreach(_opt IN ITEMS USE_WRAPPER STATIC_LINK OMIT_STD_LIBS_FROM_LDFLAGS)
      if(_pe_${_opt})
        list(APPEND _m_args ${_opt})
      endif()
    endforeach()
    set(_m_extra_env ${_pe_EXTRA_ENV})
    if(_pe_ISOLATE_PKG_CONFIG AND NOT _pe_PKG_CONFIG_DIRS)
      list(PREPEND _m_extra_env "PKG_CONFIG_PATH=" "PKG_CONFIG_LIBDIR=")
    endif()
    set(_m_mv_keys
        "INCLUDE_DIRS;LIB_DIRS;EXTRA_CFLAGS;EXTRA_CXXFLAGS;EXTRA_CPPFLAGS;EXTRA_LDFLAGS;EXTRA_LIBS;PKG_CONFIG_DIRS;CACHE_INPUTS"
    )
    foreach(_mv IN LISTS _m_mv_keys)
      if(_pe_${_mv})
        list(APPEND _m_args ${_mv} ${_pe_${_mv}})
      endif()
    endforeach()
    if(_m_extra_env)
      list(APPEND _m_args EXTRA_ENV ${_m_extra_env})
    endif()

    asciichat_musl_prepare_env(_m ${_m_args})
    set(_m_out_keys
        "CC;CXX;AR;RANLIB;CFLAGS;CXXFLAGS;CPPFLAGS;LDFLAGS;LIBS;HOST;LINKER_FLAG;ENV_CMD;CACHE_KEY"
    )
    foreach(_var IN LISTS _m_out_keys)
      set(${out_prefix}_${_var} "${_m_${_var}}" PARENT_SCOPE)
    endforeach()
    return()
  endif()

  # Common -I / -L flag lists and defaults for non-musl platforms.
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

  set(_cc "${CMAKE_C_COMPILER}")
  set(_cxx "${CMAKE_CXX_COMPILER}")
  set(_ar "${CMAKE_AR}")
  set(_ranlib "${CMAKE_RANLIB}")
  set(_host "")
  set(_base_cflags "")
  set(_base_ldflags "")
  set(_env_prefix)
  set(_extra_tool_env)
  set(_isolate_pc_default FALSE)
  set(_always_emit_flags FALSE)

  if(PLATFORM_IOS)
    set(_ios_args)
    if(_pe_SINGLE_ARCH)
      list(APPEND _ios_args SINGLE_ARCH)
    endif()
    foreach(_ov IN ITEMS MIN_VERSION AUTOCONF_HOST_ARM)
      if(_pe_${_ov})
        list(APPEND _ios_args ${_ov} "${_pe_${_ov}}")
      endif()
    endforeach()
    asciichat_ios_prepare_env(_ios ${_ios_args})

    set(_host "--host=${_ios_AUTOCONF_HOST}")
    set(_base_cflags "${_ios_FLAGS}")
    set(_base_ldflags "${_ios_FLAGS}")
    set(_isolate_pc_default TRUE)
    set(_always_emit_flags TRUE)
    set(_platform_key
        "ios|${_ios_SDK_NAME}|${_ios_SDK_PATH}|${_ios_VARIANT}|${_ios_ARCHES}|${_ios_MIN_VERSION}|${_ios_AUTOCONF_HOST}"
    )

    set(_ios_out_keys
        "SDK_NAME;SDK_PATH;ARCH;ARCHES;VARIANT;MIN_VERSION;MIN_VERSION_FLAG")
    foreach(_v IN LISTS _ios_out_keys)
      set(${out_prefix}_${_v} "${_ios_${_v}}" PARENT_SCOPE)
    endforeach()
    set(${out_prefix}_IOS_FLAGS "${_ios_FLAGS}" PARENT_SCOPE)

  elseif(DEFINED EMSCRIPTEN)
    get_filename_component(_emscripten_bin "${CMAKE_C_COMPILER}" DIRECTORY)
    if(_emscripten_bin)
      list(APPEND _env_prefix --modify
           "PATH=path_list_prepend:${_emscripten_bin}")
    endif()
    if(CMAKE_HOST_WIN32)
      include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../platform/MSYS2.cmake")
      list(APPEND _env_prefix --modify
           "PATH=path_list_prepend:${ASCIICHAT_MSYS2_ROOT}/usr/bin")
      if(EXISTS "${_emscripten_bin}/emcc.exe")
        set(_tool_suffix ".exe")
      else()
        set(_tool_suffix ".bat")
      endif()
    else()
      set(_tool_suffix "")
    endif()

    set(_cc "emcc${_tool_suffix}")
    set(_cxx "em++${_tool_suffix}")
    set(_ar "emar${_tool_suffix}")
    set(_ranlib "emranlib${_tool_suffix}")
    set(_nm "emnm${_tool_suffix}")
    set(_ld "emcc${_tool_suffix}")
    set(_host "--host=wasm32-emscripten")
    set(_extra_tool_env "NM=${_nm}" "LD=${_ld}")
    set(_isolate_pc_default TRUE)
    set(_platform_key "emscripten|${_emscripten_bin}|${CMAKE_C_COMPILER}")

    set(${out_prefix}_NM "${_nm}" PARENT_SCOPE)
    set(${out_prefix}_LD "${_ld}" PARENT_SCOPE)
    set(${out_prefix}_EMSCRIPTEN_BIN "${_emscripten_bin}" PARENT_SCOPE)

  else()
    set(_platform_key "native|${CMAKE_SYSTEM_NAME}|${CMAKE_SYSTEM_PROCESSOR}")
  endif()

  # Shared flag normalization, `cmake -E env` assembly, and cache-key hashing.
  asciichat_external_normalize_flags(_cflags "${_base_cflags}" ${_inc_flags}
                                     ${_pe_EXTRA_CFLAGS})
  asciichat_external_normalize_flags(_cxxflags "${_base_cflags}" ${_inc_flags}
                                     ${_pe_EXTRA_CXXFLAGS})
  asciichat_external_normalize_flags(_cppflags ${_inc_flags}
                                     ${_pe_EXTRA_CPPFLAGS})
  asciichat_external_normalize_flags(_ldflags "${_base_ldflags}"
                                     ${_lib_dir_flags} ${_pe_EXTRA_LDFLAGS})
  asciichat_external_normalize_flags(_libs ${_pe_EXTRA_LIBS})

  set(_env_cmd "${CMAKE_COMMAND}" -E env ${_env_prefix})
  if(_cc)
    list(APPEND _env_cmd "CC=${_cc}")
  endif()
  if(_cflags OR _always_emit_flags)
    list(APPEND _env_cmd "CFLAGS=${_cflags}")
  endif()
  if(_pe_LANGUAGE STREQUAL "CXX")
    if(_cxx)
      list(APPEND _env_cmd "CXX=${_cxx}")
    endif()
    if(_cxxflags OR _always_emit_flags)
      list(APPEND _env_cmd "CXXFLAGS=${_cxxflags}")
    endif()
  endif()
  if(_cppflags)
    list(APPEND _env_cmd "CPPFLAGS=${_cppflags}")
  endif()
  if(_ldflags OR _always_emit_flags)
    list(APPEND _env_cmd "LDFLAGS=${_ldflags}")
  endif()
  if(_libs)
    list(APPEND _env_cmd "LIBS=${_libs}")
  endif()
  if(_ar)
    list(APPEND _env_cmd "AR=${_ar}")
  endif()
  if(_ranlib)
    list(APPEND _env_cmd "RANLIB=${_ranlib}")
  endif()
  foreach(_kv IN LISTS _extra_tool_env)
    list(APPEND _env_cmd "${_kv}")
  endforeach()
  if(_pe_ISOLATE_PKG_CONFIG OR (_isolate_pc_default AND _pe_PKG_CONFIG_DIRS))
    list(JOIN _pe_PKG_CONFIG_DIRS ":" _pc_joined)
    list(APPEND _env_cmd "PKG_CONFIG_PATH=" "PKG_CONFIG_LIBDIR=${_pc_joined}")
  elseif(_pe_PKG_CONFIG_DIRS)
    list(JOIN _pe_PKG_CONFIG_DIRS ":" _pc_joined)
    if(DEFINED ENV{PKG_CONFIG_PATH} AND NOT "$ENV{PKG_CONFIG_PATH}" STREQUAL "")
      list(
        APPEND _env_cmd "PKG_CONFIG_PATH=${_pc_joined}:$ENV{PKG_CONFIG_PATH}")
    else()
      list(APPEND _env_cmd "PKG_CONFIG_PATH=${_pc_joined}")
    endif()
  endif()
  foreach(_kv IN LISTS _pe_EXTRA_ENV)
    list(APPEND _env_cmd "${_kv}")
  endforeach()
  list(APPEND _env_cmd "--")

  string(
    SHA256 _cache_key
    "${_platform_key}|${_pe_LANGUAGE}|${_cc}|${_cxx}|${CMAKE_C_COMPILER_VERSION}|${_cflags}|${_cxxflags}|${_cppflags}|${_ldflags}|${_libs}|${_pe_PKG_CONFIG_DIRS}|${_pe_ISOLATE_PKG_CONFIG}|${_pe_EXTRA_ENV}|${CMAKE_BUILD_TYPE}|${_pe_CACHE_INPUTS}"
  )
  string(SUBSTRING "${_cache_key}" 0 16 _cache_key)

  set(_std_out_keys
      "CC;CXX;AR;RANLIB;CFLAGS;CXXFLAGS;CPPFLAGS;LDFLAGS;LIBS;HOST;ENV_CMD;CACHE_KEY"
  )
  foreach(_v IN LISTS _std_out_keys)
    string(TOLOWER "${_v}" _lv)
    set(${out_prefix}_${_v} "${_${_lv}}" PARENT_SCOPE)
  endforeach()
endfunction()

# =============================================================================
# Level 2: Unified Cache-Checked Autotools ExternalProject Builder
# =============================================================================
function(asciichat_external_autotools_project name)
  set(_options
      "USE_WRAPPER;STATIC_LINK;OMIT_STD_LIBS_FROM_LDFLAGS;NO_DEFAULT_AUTOTOOLS_ARGS;PASS_ENV_TO_BUILD;SINGLE_ARCH;ISOLATE_PKG_CONFIG"
  )
  set(_one_value
      "TARGET_NAME;CACHE_NAME;LANGUAGE;URL;URL_HASH;SOURCE_DIR;BINARY_DIR;PREFIX;PREFIX_VAR;BUILD_DIR_VAR;CONFIGURE_SCRIPT;MAKE_PROGRAM;MIN_VERSION;AUTOCONF_HOST_ARM;IMPORTED_TARGET"
  )
  set(_multi_value
      "INCLUDE_DIRS;LIB_DIRS;EXTRA_CFLAGS;EXTRA_CXXFLAGS;EXTRA_CPPFLAGS;EXTRA_LDFLAGS;EXTRA_LIBS;PKG_CONFIG_DIRS;EXTRA_ENV;CACHE_INPUTS;CONFIGURE_ARGS;BUILD_COMMAND;BUILD_ARGS;INSTALL_COMMAND;INSTALL_ARGS;DEPENDS;ARCHIVES;READY_FILES;IMPORTED_LINK_LIBRARIES"
  )
  cmake_parse_arguments(PARSE_ARGV 1 _ap "${_options}" "${_one_value}"
                        "${_multi_value}")

  if(NOT _ap_TARGET_NAME)
    set(_ap_TARGET_NAME "${name}-build")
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

  # Prepare platform environment and deterministic cache key.
  set(_env_args)
  set(_env_opts
      "USE_WRAPPER;STATIC_LINK;OMIT_STD_LIBS_FROM_LDFLAGS;SINGLE_ARCH;ISOLATE_PKG_CONFIG"
  )
  foreach(_opt IN LISTS _env_opts)
    if(_ap_${_opt})
      list(APPEND _env_args ${_opt})
    endif()
  endforeach()
  foreach(_ov IN ITEMS LANGUAGE MIN_VERSION AUTOCONF_HOST_ARM)
    if(_ap_${_ov})
      list(APPEND _env_args ${_ov} "${_ap_${_ov}}")
    endif()
  endforeach()
  set(_env_mv
      "INCLUDE_DIRS;LIB_DIRS;EXTRA_CFLAGS;EXTRA_CXXFLAGS;EXTRA_CPPFLAGS;EXTRA_LDFLAGS;EXTRA_LIBS;PKG_CONFIG_DIRS;EXTRA_ENV"
  )
  foreach(_mv IN LISTS _env_mv)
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

  asciichat_external_prepare_env(_ap_env ${_env_args})

  if(NOT _ap_MAKE_PROGRAM)
    if(DEFINED EMSCRIPTEN AND CMAKE_HOST_WIN32)
      set(_ap_MAKE_PROGRAM "${MSYS2_MAKE_EXECUTABLE}")
    else()
      set(_ap_MAKE_PROGRAM "make")
    endif()
  endif()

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

  # Resolve archive & ready-check paths (relative paths live under ${_prefix}).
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

  if(USE_MUSL)
    set(_platform_label "musl")
  elseif(PLATFORM_IOS)
    set(_platform_label "iOS")
  elseif(DEFINED EMSCRIPTEN)
    set(_platform_label "WASM")
  elseif(CMAKE_SYSTEM_NAME)
    set(_platform_label "${CMAKE_SYSTEM_NAME}")
  else()
    set(_platform_label "native")
  endif()

  if(_cached)
    add_custom_target(${_ap_TARGET_NAME})
    if(_ap_DEPENDS)
      add_dependencies(${_ap_TARGET_NAME} ${_ap_DEPENDS})
    endif()
    message(
      STATUS
        "  ${BoldGreen}${name}${ColorReset} (${_platform_label}) found in cache: ${BoldMagenta}${_prefix}${ColorReset}"
    )
  else()
    # Guard against empty source dirs left behind by a cancelled download.
    if(_ap_URL AND IS_DIRECTORY "${_ap_SOURCE_DIR}")
      file(GLOB _src_entries "${_ap_SOURCE_DIR}/*")
      if(NOT _src_entries)
        file(REMOVE_RECURSE "${_ap_SOURCE_DIR}")
      endif()
    endif()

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

    set(_configure_cmd "${_ap_CONFIGURE_SCRIPT}")
    if(DEFINED EMSCRIPTEN AND CMAKE_HOST_WIN32)
      # Autoconf treats the drive colon in a Windows source path as a VPATH
      # path-list separator; invoke via MSYS2 Bash with a POSIX cygpath.
      string(REPLACE "<SOURCE_DIR>" "${_ap_SOURCE_DIR}" _win_cfg_script
             "${_ap_CONFIGURE_SCRIPT}")
      execute_process(
        COMMAND
          "${ASCIICHAT_MSYS2_ROOT}/usr/bin/cygpath.exe" -u "${_win_cfg_script}"
        OUTPUT_VARIABLE _msys_cfg_script OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
      set(_configure_cmd "${MSYS2_BASH_EXECUTABLE}" --noprofile --norc
          "${_msys_cfg_script}")
    endif()

    set(_default_cfg_args)
    if(NOT _ap_NO_DEFAULT_AUTOTOOLS_ARGS)
      if(_ap_env_HOST)
        list(APPEND _default_cfg_args "${_ap_env_HOST}")
      endif()
      list(APPEND _default_cfg_args "--prefix=${_prefix}"
           "--libdir=${_prefix}/lib" --enable-static --disable-shared)
    endif()

    set(_resolved_cfg_args)
    foreach(_arg IN LISTS _ap_CONFIGURE_ARGS)
      string(REPLACE "<PREFIX>" "${_prefix}" _arg "${_arg}")
      string(REPLACE "<CC>" "${_ap_env_CC}" _arg "${_arg}")
      string(REPLACE "<CFLAGS>" "${_ap_env_CFLAGS}" _arg "${_arg}")
      string(REPLACE "<LDFLAGS>" "${_ap_env_LDFLAGS}" _arg "${_arg}")
      string(REPLACE "<LIBS>" "${_ap_env_LIBS}" _arg "${_arg}")
      string(REPLACE "<HOST>" "${_ap_env_HOST}" _arg "${_arg}")
      if(NOT _arg STREQUAL "")
        list(APPEND _resolved_cfg_args "${_arg}")
      endif()
    endforeach()

    if(_ap_BUILD_COMMAND)
      set(_build_cmd ${_ap_BUILD_COMMAND})
    else()
      set(_build_cmd "${_ap_MAKE_PROGRAM}" -j ${_ap_BUILD_ARGS})
    endif()
    if(_ap_PASS_ENV_TO_BUILD OR DEFINED EMSCRIPTEN)
      set(_build_cmd ${_ap_env_ENV_CMD} ${_build_cmd})
    endif()

    if(_ap_INSTALL_COMMAND)
      set(_install_cmd ${_ap_INSTALL_COMMAND})
    elseif(_ap_INSTALL_ARGS)
      set(_install_cmd "${_ap_MAKE_PROGRAM}" ${_ap_INSTALL_ARGS})
    else()
      set(_install_cmd "${_ap_MAKE_PROGRAM}" install)
    endif()
    if(_ap_PASS_ENV_TO_BUILD OR DEFINED EMSCRIPTEN)
      set(_install_cmd ${_ap_env_ENV_CMD} ${_install_cmd})
    endif()

    set(_binary_dir_args)
    if(_ap_BINARY_DIR)
      string(REPLACE "<BUILD_DIR>" "${_build_dir}" _resolved_binary_dir
             "${_ap_BINARY_DIR}")
      set(_binary_dir_args BINARY_DIR "${_resolved_binary_dir}")
    endif()

    set(_depends_args)
    if(_ap_DEPENDS)
      set(_depends_args DEPENDS ${_ap_DEPENDS})
    endif()

    set(_byproduct_args)
    if(_byproducts)
      set(_byproduct_args INSTALL_BYPRODUCTS ${_byproducts})
    endif()

    externalproject_add(
      ${_ap_TARGET_NAME} ${_download_args}
      SOURCE_DIR "${_ap_SOURCE_DIR}" ${_binary_dir_args}
      PREFIX "${_build_dir}"
      STAMP_DIR "${_build_dir}/stamps"
      UPDATE_DISCONNECTED 1
      BUILD_ALWAYS 0
      CONFIGURE_COMMAND
        ${_ap_env_ENV_CMD} ${_configure_cmd} ${_default_cfg_args}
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

  if(_ap_IMPORTED_TARGET)
    if(NOT _byproducts)
      message(
        FATAL_ERROR
          "asciichat_external_autotools_project(${name}): IMPORTED_TARGET requires ARCHIVES"
      )
    endif()
    list(GET _byproducts 0 _primary_archive)
    if(NOT TARGET ${_ap_IMPORTED_TARGET})
      add_library(${_ap_IMPORTED_TARGET} STATIC IMPORTED GLOBAL)
      set_target_properties(
        ${_ap_IMPORTED_TARGET}
        PROPERTIES
          IMPORTED_LOCATION "${_primary_archive}" INTERFACE_INCLUDE_DIRECTORIES
          "${_prefix}/include")
      if(_ap_IMPORTED_LINK_LIBRARIES)
        target_link_libraries(
          ${_ap_IMPORTED_TARGET}
          INTERFACE ${_ap_IMPORTED_LINK_LIBRARIES})
      endif()
    endif()
    add_dependencies(${_ap_IMPORTED_TARGET} ${_ap_TARGET_NAME})
  endif()

  if(_ap_PREFIX_VAR)
    set(${_ap_PREFIX_VAR} "${_prefix}" PARENT_SCOPE)
  endif()
  if(_ap_BUILD_DIR_VAR)
    set(${_ap_BUILD_DIR_VAR} "${_build_dir}" PARENT_SCOPE)
  endif()
endfunction()
