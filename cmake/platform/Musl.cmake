# =============================================================================
# musl libc Configuration Module
# =============================================================================
# Single authority for Linux musl libc configuration:
#   - configure_musl_pre_project():  Declares USE_MUSL and wires the toolchain
#   - asciichat_musl_stage_kernel_headers(): Stages Linux UAPI kernel headers
#   - asciichat_musl_generate_wrappers():    Generates shared musl-cc/cxx.sh
#   - configure_musl_post_project(): Finalizes SDK paths, runtimes, linker,
#                                    flags, wrappers, and cache identity
#   - link_alpine_libcxx():          Links static musl C++ runtime to exes
# =============================================================================

include(CMakeDependentOption)

# =============================================================================
# Part 1: Pre-project() Configuration
# =============================================================================

function(configure_musl_pre_project BUILD_TYPE_PARAM)
  set(_default OFF)
  execute_process(
    COMMAND uname -m
    OUTPUT_VARIABLE _host_arch OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(_host_arch STREQUAL "x86_64"
     AND BUILD_TYPE_PARAM MATCHES "^(Release|RelWithDebInfo)$")
    set(_default ON)
  endif()

  cmake_dependent_option(
    USE_MUSL "Build against musl libc (static-PIE)" ${_default}
    "CMAKE_HOST_SYSTEM_NAME STREQUAL Linux" OFF)
  if(USE_MUSL AND NOT CMAKE_TOOLCHAIN_FILE)
    get_filename_component(
      _musl_toolchain
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../toolchains/Musl.cmake"
      ABSOLUTE)
    set(CMAKE_TOOLCHAIN_FILE "${_musl_toolchain}"
        CACHE FILEPATH "musl static-PIE toolchain" FORCE)
  endif()
endfunction()

# =============================================================================
# Part 2: Reusable SDK Staging Helpers
# =============================================================================

# Stage Linux kernel UAPI headers (needed for ALSA, V4L2, etc.) once into the
# shared dependency source cache so musl builds never search host /usr/include.
function(asciichat_musl_stage_kernel_headers)
  set(_kernel_dir "${DEPENDENCY_CACHE_SRC_DIR}/linux-headers")
  set(KERNEL_HEADERS_DIR "${_kernel_dir}"
      CACHE PATH "Staged Linux kernel headers for musl" FORCE)

  set(_found FALSE)
  foreach(
    _header_path
    IN
    ITEMS
    "/usr/include/linux"
    "/usr/include/x86_64-linux-gnu/asm"
    "/usr/include/aarch64-linux-gnu/asm"
    "/usr/include/asm"
    "/usr/include/asm-generic")
    if(EXISTS "${_header_path}")
      set(_found TRUE)
      break()
    endif()
  endforeach()

  if(NOT _found)
    message(
      WARNING
        "Kernel headers not found in common locations. Install linux-libc-dev or kernel-headers package."
    )
    return()
  endif()

  file(MAKE_DIRECTORY "${_kernel_dir}")
  file(LOCK "${_kernel_dir}/.populate.lock" GUARD FUNCTION TIMEOUT 1200)
  if(NOT EXISTS "${_kernel_dir}/.complete")
    message(STATUS "Copying kernel headers to ${_kernel_dir}...")

    if(EXISTS "/usr/include/linux")
      file(COPY "/usr/include/linux" DESTINATION "${_kernel_dir}")
    endif()

    if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
      set(_asm_arch_path "/usr/include/aarch64-linux-gnu/asm")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|AMD64")
      set(_asm_arch_path "/usr/include/x86_64-linux-gnu/asm")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "i686|i386")
      set(_asm_arch_path "/usr/include/i386-linux-gnu/asm")
    else()
      set(_asm_arch_path "")
    endif()

    if(_asm_arch_path AND EXISTS "${_asm_arch_path}")
      file(COPY "${_asm_arch_path}" DESTINATION "${_kernel_dir}")
    elseif(EXISTS "/usr/include/asm")
      file(COPY "/usr/include/asm" DESTINATION "${_kernel_dir}")
    else()
      message(
        STATUS
          "No arch-specific asm headers found, creating symlink to asm-generic")
      file(CREATE_LINK "${_kernel_dir}/asm-generic" "${_kernel_dir}/asm"
           SYMBOLIC)
    endif()

    if(EXISTS "/usr/include/asm-generic")
      file(COPY "/usr/include/asm-generic" DESTINATION "${_kernel_dir}")
    endif()

    file(WRITE "${_kernel_dir}/.complete" "kernel headers staged\n")
    message(STATUS "Kernel headers copied successfully")
  else()
    message(
      STATUS
        "Using cached ${BoldBlue}kernel headers${ColorReset} from ${BoldMagenta}${_kernel_dir}${ColorReset}"
    )
  endif()
endfunction()

# Shell-quote each token in a CMake-parsed flag string for safe embedding into
# a POSIX /bin/sh wrapper script.
function(_asciichat_musl_shell_quote_flags flag_string out_var)
  separate_arguments(_tokens UNIX_COMMAND "${flag_string}")
  set(_quoted "")
  foreach(_tok IN LISTS _tokens)
    string(REPLACE "'" "'\"'\"'" _esc "${_tok}")
    string(APPEND _quoted " '${_esc}'")
  endforeach()
  set(${out_var} "${_quoted}" PARENT_SCOPE)
endfunction()

# Write a file only when its contents differ (preserving mtime for build
# caches).
function(_asciichat_musl_write_exec_if_changed path content)
  set(_existing "")
  if(EXISTS "${path}")
    file(READ "${path}" _existing)
  endif()
  if(NOT _existing STREQUAL content)
    get_filename_component(_dir "${path}" DIRECTORY)
    file(MAKE_DIRECTORY "${_dir}")
    file(WRITE "${path}" "${content}")
  endif()
  file(
    CHMOD
    "${path}"
    PERMISSIONS
    OWNER_READ
    OWNER_WRITE
    OWNER_EXECUTE
    GROUP_READ
    GROUP_EXECUTE
    WORLD_READ
    WORLD_EXECUTE)
endfunction()

# Generate ONE shared pair of link-aware compiler wrappers (musl-cc.sh and
# musl-cxx.sh) for non-CMake dependencies (Autotools, GMP, x264, Fontconfig,
# libgpg-error, etc.) whose configure link probes ignore $LDFLAGS/$LIBS or fail
# with shell-quoted flag strings.
function(asciichat_musl_generate_wrappers)
  if(NOT DEPENDENCY_CACHE_BUILD_DIR)
    return()
  endif()
  set(_wrapper_dir "${DEPENDENCY_CACHE_BUILD_DIR}/musl-toolchain")
  file(MAKE_DIRECTORY "${_wrapper_dir}")

  asciichat_musl_target_flag(_target_flag)
  set(_target_quoted "")
  if(_target_flag)
    _asciichat_musl_shell_quote_flags("${_target_flag}" _target_quoted)
  endif()

  set(_linker_quoted "")
  if(ASCIICHAT_LINKER_FLAG)
    _asciichat_musl_shell_quote_flags("${ASCIICHAT_LINKER_FLAG}" _linker_quoted)
  endif()

  asciichat_musl_link_flags(_exe_link _shared_link _c_std_libs _cxx_std_libs
                            INCLUDE_LINKER_FLAG)
  _asciichat_musl_shell_quote_flags("${_exe_link}" _exe_link_quoted)

  # Runtime libraries placed AFTER user objects/libs in link mode.
  _asciichat_musl_is_gcc(_is_gcc)
  set(_c_tail_raw "-Wl,--start-group")
  set(_cxx_tail_raw "-Wl,--start-group")
  if(_is_gcc)
    if(MUSL_LIBSTDCPP_PATH)
      string(APPEND _cxx_tail_raw " \"${MUSL_LIBSTDCPP_PATH}\"")
    endif()
    if(MUSL_LIBSUPCXX_PATH)
      string(APPEND _cxx_tail_raw " \"${MUSL_LIBSUPCXX_PATH}\"")
    endif()
    if(ALPINE_LIBUNWIND_STATIC)
      string(APPEND _cxx_tail_raw " \"${ALPINE_LIBUNWIND_STATIC}\"")
    endif()
    if(MUSL_LIBGCC_PATH)
      string(APPEND _c_tail_raw " \"${MUSL_LIBGCC_PATH}\"")
      string(APPEND _cxx_tail_raw " \"${MUSL_LIBGCC_PATH}\"")
    endif()
  else()
    if(ALPINE_LIBCXX_STATIC)
      string(APPEND _cxx_tail_raw " \"${ALPINE_LIBCXX_STATIC}\"")
    endif()
    if(ALPINE_LIBCXXABI_STATIC)
      string(APPEND _cxx_tail_raw " \"${ALPINE_LIBCXXABI_STATIC}\"")
    endif()
    if(ALPINE_LIBUNWIND_STATIC)
      string(APPEND _cxx_tail_raw " \"${ALPINE_LIBUNWIND_STATIC}\"")
    endif()
    if(MUSL_COMPILER_RT_PATH)
      string(APPEND _c_tail_raw " \"${MUSL_COMPILER_RT_PATH}\"")
      string(APPEND _cxx_tail_raw " \"${MUSL_COMPILER_RT_PATH}\"")
    endif()
  endif()
  string(
    APPEND _c_tail_raw " -lc -lm -Wl,--end-group \"${MUSL_LIBDIR}/crtn.o\"")
  string(APPEND _cxx_tail_raw
         " -lc -lm -Wl,--end-group \"${MUSL_LIBDIR}/crtn.o\"")
  _asciichat_musl_shell_quote_flags("${_c_tail_raw}" _c_tail_quoted)
  _asciichat_musl_shell_quote_flags("${_cxx_tail_raw}" _cxx_tail_quoted)

  string(REPLACE "'" "'\"'\"'" _cc_esc "${CMAKE_C_COMPILER}")
  string(REPLACE "'" "'\"'\"'" _cxx_esc "${CMAKE_CXX_COMPILER}")

  foreach(_lang IN ITEMS c cxx)
    if(_lang STREQUAL "c")
      set(_comp_esc "${_cc_esc}")
      set(_tail_quoted "${_c_tail_quoted}")
      set(_out_path "${_wrapper_dir}/musl-cc.sh")
      set(_out_var ASCIICHAT_MUSL_CC_WRAPPER)
    else()
      set(_comp_esc "${_cxx_esc}")
      set(_tail_quoted "${_cxx_tail_quoted}")
      set(_out_path "${_wrapper_dir}/musl-cxx.sh")
      set(_out_var ASCIICHAT_MUSL_CXX_WRAPPER)
    endif()

    set(_script
        "#!/bin/sh
set -eu
is_compile=0
has_nostdlib=0
has_linker=0
for arg in \"\$@\"; do
  case \"\$arg\" in
    -c|-E|-S|-M|-MM|--version|-v|-dumpversion|-dumpmachine|-print-*)
      is_compile=1
      ;;
    -nostdlib)
      has_nostdlib=1
      ;;
    -fuse-ld=*|--ld-path=*)
      has_linker=1
      ;;
  esac
done
if [ \"\$is_compile\" -eq 1 ]; then
  exec '${_comp_esc}'${_target_quoted} \"\$@\"
fi
if [ \"\$has_nostdlib\" -eq 1 ]; then
  if [ \"\$has_linker\" -eq 1 ]; then
    exec '${_comp_esc}'${_target_quoted} \"\$@\"${_tail_quoted}
  fi
  exec '${_comp_esc}'${_target_quoted}${_linker_quoted} \"\$@\"${_tail_quoted}
fi
exec '${_comp_esc}'${_target_quoted}${_exe_link_quoted} \"\$@\"${_tail_quoted}
")
    _asciichat_musl_write_exec_if_changed("${_out_path}" "${_script}")
    set(${_out_var} "${_out_path}"
        CACHE FILEPATH "Shared link-aware musl ${_lang} wrapper" FORCE)
  endforeach()
endfunction()

# =============================================================================
# Part 3: Post-project() Configuration
# =============================================================================

function(configure_musl_post_project)
  if(NOT USE_MUSL)
    return()
  endif()
  include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../toolchains/MuslFlags.cmake")

  # Re-run linker resolution post-project so ASCIICHAT_LINKER_* cache variables
  # reflect the final compiler/linker choice.
  asciichat_musl_select_linker()

  if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    execute_process(
      COMMAND "${CMAKE_C_COMPILER}" -print-libgcc-file-name
      OUTPUT_VARIABLE MUSL_LIBGCC_PATH OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
    if(NOT EXISTS "${MUSL_LIBGCC_PATH}")
      message(
        FATAL_ERROR
          "GCC musl runtime archive was not found: ${MUSL_LIBGCC_PATH}")
    endif()
    set(MUSL_LIBGCC_PATH "${MUSL_LIBGCC_PATH}"
        CACHE FILEPATH "GCC libgcc.a runtime archive for musl" FORCE)
  endif()

  # Legacy alias preserved for callers/tests inspecting MUSL_DEPS_DIR_STATIC.
  set(MUSL_DEPS_DIR_STATIC "${DEPENDENCY_CACHE_BUILD_DIR}"
      CACHE PATH "Musl dependency build directory" FORCE)

  if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    execute_process(
      COMMAND
        "${CMAKE_C_COMPILER}" "${ASCIICHAT_MUSL_TARGET_FLAG}" -rtlib=compiler-rt
        -print-libgcc-file-name
      OUTPUT_VARIABLE CLANG_BUILTINS_PATH OUTPUT_STRIP_TRAILING_WHITESPACE
      RESULT_VARIABLE _clang_builtins_result)
    if(NOT _clang_builtins_result EQUAL 0
       OR NOT EXISTS "${CLANG_BUILTINS_PATH}")
      message(
        FATAL_ERROR
          "Clang did not return an existing target compiler-rt builtins archive: '${CLANG_BUILTINS_PATH}'"
      )
    endif()
    set(MUSL_COMPILER_RT_PATH "${CLANG_BUILTINS_PATH}"
        CACHE
          FILEPATH
          "Clang compiler-rt builtins archive for musl static executables" FORCE
    )
    if(NOT CMAKE_C_COMPILER_TARGET STREQUAL MUSL_TARGET)
      message(
        FATAL_ERROR
          "The musl compiler toolchain was not loaded. Configure a fresh build tree with cmake --fresh."
      )
    endif()
  endif()

  # Stage Linux kernel headers once before synthesizing final compile flags.
  asciichat_musl_stage_kernel_headers()

  target_compile_definitions(project-options INTERFACE USE_MUSL)
  target_compile_options(project-options INTERFACE -U_FORTIFY_SOURCE)

  # Retention and hardening policy for static-PIE musl binaries.
  target_link_options(
    project-options
    INTERFACE
      "LINKER:--undefined=ascii_chat_custom_section"
      "LINKER:--undefined=ascii_chat_comment_string"
      "LINKER:--undefined=ascii_chat_version_string" "LINKER:-z,relro"
      "LINKER:-z,now")
  if(ASCIICHAT_LINKER_TYPE STREQUAL "WILD" OR CMAKE_LINKER_TYPE STREQUAL "WILD")
    # wild omits NT_GNU_BUILD_ID by default unless requested explicitly.
    target_link_options(project-options INTERFACE "LINKER:--build-id=sha1")
  endif()

  # Download/reuse musl-native libc++, libc++abi, libunwind from Alpine Linux
  # (avoids Ubuntu/glibc fortify ABI mismatches).
  set(ALPINE_LIBCXX_DIR "${DEPENDENCY_CACHE_SRC_DIR}/libcxx")
  set(ALPINE_VERSION "3.21")
  set(ALPINE_MIRROR "https://dl-cdn.alpinelinux.org/alpine")

  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    set(ALPINE_ARCH "x86_64")
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
    set(ALPINE_ARCH "aarch64")
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(armv7|armhf)$")
    set(ALPINE_ARCH "armv7")
  else()
    message(
      FATAL_ERROR
        "Unsupported architecture for Alpine libc++: ${CMAKE_SYSTEM_PROCESSOR}")
  endif()

  file(MAKE_DIRECTORY "${ALPINE_LIBCXX_DIR}")
  file(LOCK "${ALPINE_LIBCXX_DIR}/.populate.lock" GUARD FUNCTION TIMEOUT 1200)
  if(
    NOT
    EXISTS
    "${ALPINE_LIBCXX_DIR}/usr/lib/libc++.a"
    OR
    NOT
    EXISTS
    "${ALPINE_LIBCXX_DIR}/usr/lib/libc++abi.a"
    OR
    NOT
    EXISTS
    "${ALPINE_LIBCXX_DIR}/usr/lib/libunwind.a"
    OR
    NOT
    EXISTS
    "${ALPINE_LIBCXX_DIR}/usr/include/c++/v1")
    message(STATUS "Downloading musl-compatible libc++ from Alpine Linux...")
    foreach(_apk IN ITEMS "libc++-static-19.1.4-r1.apk"
            "llvm-libunwind-static-19.1.4-r1.apk" "libc++-dev-19.1.4-r1.apk")
      set(_url "${ALPINE_MIRROR}/v${ALPINE_VERSION}/main/${ALPINE_ARCH}/${_apk}"
      )
      message(STATUS "  Downloading ${_url}")
      file(DOWNLOAD "${_url}" "${ALPINE_LIBCXX_DIR}/${_apk}" STATUS _dl_status
           SHOW_PROGRESS)
      list(GET _dl_status 0 _dl_code)
      if(NOT _dl_code EQUAL 0)
        list(GET _dl_status 1 _dl_err)
        message(FATAL_ERROR "Failed to download Alpine ${_apk}: ${_dl_err}")
      endif()
      execute_process(
        COMMAND "${CMAKE_COMMAND}" -E tar xzf "${_apk}"
        WORKING_DIRECTORY "${ALPINE_LIBCXX_DIR}"
        RESULT_VARIABLE _extract_rc)
      if(NOT _extract_rc EQUAL 0)
        message(FATAL_ERROR "Failed to extract Alpine ${_apk}")
      endif()
    endforeach()
    message(
      STATUS
        "  Extracted Alpine libc++, libunwind, and headers to ${ALPINE_LIBCXX_DIR}"
    )
  endif()

  if(EXISTS "${ALPINE_LIBCXX_DIR}/usr/lib/libc++.a"
     AND EXISTS "${ALPINE_LIBCXX_DIR}/usr/lib/libc++abi.a")
    set(LIBCXX_PATH "${ALPINE_LIBCXX_DIR}/usr/lib/libc++.a")
    set(LIBCXXABI_PATH "${ALPINE_LIBCXX_DIR}/usr/lib/libc++abi.a")
    if(EXISTS "${ALPINE_LIBCXX_DIR}/usr/lib/libunwind.a")
      set(LIBUNWIND_PATH "${ALPINE_LIBCXX_DIR}/usr/lib/libunwind.a")
    endif()
    if(EXISTS "${ALPINE_LIBCXX_DIR}/usr/include/c++/v1")
      set(ALPINE_LIBCXX_INCLUDE_DIR "${ALPINE_LIBCXX_DIR}/usr/include/c++/v1"
          CACHE PATH "Alpine libc++ headers" FORCE)
      message(STATUS "  Alpine libc++ headers: ${ALPINE_LIBCXX_INCLUDE_DIR}")
    endif()
    set(LLVM_RUNTIME_SOURCE "Alpine Linux (musl-native)")
  else()
    message(
      FATAL_ERROR
        "Alpine musl libc++ archives are missing in ${ALPINE_LIBCXX_DIR}")
  endif()

  message(STATUS "Using LLVM runtime libraries (${LLVM_RUNTIME_SOURCE}):")
  message(STATUS "  libc++: ${LIBCXX_PATH}")
  message(STATUS "  libc++abi: ${LIBCXXABI_PATH}")
  if(LIBUNWIND_PATH)
    message(STATUS "  libunwind: ${LIBUNWIND_PATH}")
  endif()

  # Store Alpine libc++ paths for static executable linking via
  # link_alpine_libcxx().
  set(ALPINE_LIBCXX_STATIC "${LIBCXX_PATH}"
      CACHE FILEPATH "Alpine libc++ for static executables" FORCE)
  set(ALPINE_LIBCXXABI_STATIC "${LIBCXXABI_PATH}"
      CACHE FILEPATH "Alpine libc++abi for static executables" FORCE)
  if(LIBUNWIND_PATH)
    set(ALPINE_LIBUNWIND_STATIC "${LIBUNWIND_PATH}"
        CACHE FILEPATH "Alpine libunwind for static executables" FORCE)
  endif()

  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(_alpine_libstdcxx_dir "${DEPENDENCY_CACHE_SRC_DIR}/libstdcxx")
    set(_alpine_libstdcxx_version "14.2.0-r4")
    set(_alpine_libstdcxx_base
        "https://dl-cdn.alpinelinux.org/alpine/v3.21/main/${ALPINE_ARCH}")
    set(_alpine_libstdcxx_apk
        "${_alpine_libstdcxx_dir}/libstdc++-dev-${_alpine_libstdcxx_version}.apk"
    )
    set(_alpine_libstdcxx_archive "${_alpine_libstdcxx_dir}/usr/lib/libstdc++.a"
    )
    if(NOT EXISTS "${_alpine_libstdcxx_archive}")
      file(MAKE_DIRECTORY "${_alpine_libstdcxx_dir}")
      file(
        DOWNLOAD
        "${_alpine_libstdcxx_base}/libstdc++-dev-${_alpine_libstdcxx_version}.apk"
        "${_alpine_libstdcxx_apk}"
        STATUS
        _alpine_libstdcxx_download
        TLS_VERIFY
        ON)
      list(GET _alpine_libstdcxx_download 0 _alpine_libstdcxx_download_code)
      if(NOT _alpine_libstdcxx_download_code EQUAL 0)
        message(
          FATAL_ERROR
            "Failed to download Alpine musl libstdc++: ${_alpine_libstdcxx_download}"
        )
      endif()
      execute_process(
        COMMAND "${CMAKE_COMMAND}" -E tar xzf "${_alpine_libstdcxx_apk}"
        WORKING_DIRECTORY "${_alpine_libstdcxx_dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    endif()
    set(MUSL_LIBSTDCPP_PATH "${_alpine_libstdcxx_archive}"
        CACHE FILEPATH "musl-compatible GCC libstdc++ archive" FORCE)
    set(MUSL_LIBSUPCXX_PATH "${_alpine_libstdcxx_dir}/usr/lib/libsupc++.a"
        CACHE FILEPATH "musl-compatible GCC libsupc++ archive" FORCE)
    set(MUSL_LIBSTDCPP_INCLUDE_DIR
        "${_alpine_libstdcxx_dir}/usr/include/c++/14.2.0"
        CACHE PATH "musl-compatible GCC C++ headers" FORCE)
    file(GLOB _alpine_libstdcxx_target_dirs LIST_DIRECTORIES true
         "${MUSL_LIBSTDCPP_INCLUDE_DIR}/*-linux-musl")
    list(SORT _alpine_libstdcxx_target_dirs)
    list(GET _alpine_libstdcxx_target_dirs 0 _alpine_libstdcxx_target_dir)
    set(MUSL_LIBSTDCPP_TARGET_INCLUDE_DIR "${_alpine_libstdcxx_target_dir}"
        CACHE PATH "musl-compatible GCC target C++ headers" FORCE)
    if(NOT EXISTS "${MUSL_LIBSUPCXX_PATH}"
       OR NOT EXISTS "${MUSL_LIBSTDCPP_INCLUDE_DIR}/string")
      message(
        FATAL_ERROR
          "Alpine musl libstdc++ package is incomplete in ${_alpine_libstdcxx_dir}"
      )
    endif()
  endif()

  # Cleanly replace bootstrap toolchain flags with the finalized flags now that
  # kernel headers and Alpine C++ headers are staged (idempotent across
  # reconfigures; zero regex surgery).
  asciichat_musl_compile_flags(_final_c_flags _final_cxx_flags)
  set(_updated_c_flags "${CMAKE_C_FLAGS}")
  set(_updated_cxx_flags "${CMAKE_CXX_FLAGS}")
  if(ASCIICHAT_MUSL_APPLIED_C_FLAGS)
    string(REPLACE "${ASCIICHAT_MUSL_APPLIED_C_FLAGS}" "" _updated_c_flags
           "${_updated_c_flags}")
  endif()
  if(ASCIICHAT_MUSL_APPLIED_CXX_FLAGS)
    string(REPLACE "${ASCIICHAT_MUSL_APPLIED_CXX_FLAGS}" "" _updated_cxx_flags
           "${_updated_cxx_flags}")
  endif()
  string(REPLACE "${_final_c_flags}" "" _updated_c_flags "${_updated_c_flags}")
  string(REPLACE "${_final_cxx_flags}" "" _updated_cxx_flags
         "${_updated_cxx_flags}")
  string(APPEND _updated_c_flags " ${_final_c_flags}")
  string(APPEND _updated_cxx_flags " ${_final_cxx_flags}")
  string(STRIP "${_updated_c_flags}" _updated_c_flags)
  string(STRIP "${_updated_cxx_flags}" _updated_cxx_flags)
  set(ASCIICHAT_MUSL_APPLIED_C_FLAGS "${_final_c_flags}"
      CACHE INTERNAL "Final musl C flags applied to CMAKE_C_FLAGS" FORCE)
  set(ASCIICHAT_MUSL_APPLIED_CXX_FLAGS "${_final_cxx_flags}"
      CACHE INTERNAL "Final musl C++ flags applied to CMAKE_CXX_FLAGS" FORCE)
  set(CMAKE_C_FLAGS "${_updated_c_flags}" CACHE STRING "C compiler flags" FORCE)
  set(CMAKE_CXX_FLAGS "${_updated_cxx_flags}"
      CACHE STRING "C++ compiler flags" FORCE)
  set(CMAKE_C_FLAGS "${_updated_c_flags}" PARENT_SCOPE)
  set(CMAKE_CXX_FLAGS "${_updated_cxx_flags}" PARENT_SCOPE)

  # Define helper function to link Alpine libc++/libstdc++ to static
  # executables.
  function(link_alpine_libcxx TARGET_NAME)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
      target_link_libraries(
        ${TARGET_NAME}
        PRIVATE
          "${MUSL_LIBSTDCPP_PATH}" "${MUSL_LIBSUPCXX_PATH}"
          "${ALPINE_LIBUNWIND_STATIC}" "${MUSL_LIBGCC_PATH}")
      return()
    endif()
    if(ALPINE_LIBCXX_STATIC AND ALPINE_LIBCXXABI_STATIC)
      # Keep both archives whole on CMake 3.30 as well as newer versions.
      target_link_libraries(
        ${TARGET_NAME}
        PRIVATE
          "$<LINK_LIBRARY:WHOLE_ARCHIVE,${ALPINE_LIBCXX_STATIC},${ALPINE_LIBCXXABI_STATIC}>"
      )
      if(ALPINE_LIBUNWIND_STATIC)
        target_link_libraries(
          ${TARGET_NAME}
          PRIVATE "${ALPINE_LIBUNWIND_STATIC}")
      endif()
      if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|ARM64")
        target_link_libraries(${TARGET_NAME} PRIVATE "${MUSL_COMPILER_RT_PATH}")
      endif()
      # Static musl executables must search libc after all dependency
      # archives so AArch64 sigsetjmp can branch to setjmp in range.
      target_link_libraries(${TARGET_NAME} PRIVATE c)
    endif()
  endfunction()

  # Search the target runtime after all application and dependency archives.
  asciichat_musl_link_flags(_final_exe_link _final_shared_link _final_c_std_libs
                            _final_cxx_std_libs)
  set(CMAKE_C_STANDARD_LIBRARIES "${_final_c_std_libs}" PARENT_SCOPE)
  set(CMAKE_CXX_STANDARD_LIBRARIES "${_final_c_std_libs}" PARENT_SCOPE)
  set(CMAKE_C_STANDARD_LIBRARIES "${_final_c_std_libs}")
  set(CMAKE_CXX_STANDARD_LIBRARIES "${_final_c_std_libs}")

  # Generate ONE shared link-aware compiler wrapper pair for all external deps.
  asciichat_musl_generate_wrappers()

  # Canonical toolchain cache identity shared by all musl external deps.
  string(
    SHA256 _musl_toolchain_id
    "${CMAKE_C_COMPILER}|${CMAKE_C_COMPILER_ID}|${CMAKE_C_COMPILER_VERSION}|${CMAKE_CXX_COMPILER}|${MUSL_TARGET}|${MUSL_INCLUDE_DIR}|${MUSL_LIBDIR}|${KERNEL_HEADERS_DIR}|${ALPINE_LIBCXX_INCLUDE_DIR}|${ASCIICHAT_LINKER_TYPE}|${ASCIICHAT_LINKER_FLAG}|${_final_c_flags}|${_final_cxx_flags}|${_final_exe_link}|${_final_c_std_libs}|${CMAKE_BUILD_TYPE}"
  )
  string(SUBSTRING "${_musl_toolchain_id}" 0 16 _musl_toolchain_id)
  set(ASCIICHAT_MUSL_TOOLCHAIN_ID "${_musl_toolchain_id}"
      CACHE INTERNAL "Canonical musl toolchain cache key" FORCE)

  # Disable precompiled headers for musl builds.
  set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON
      CACHE BOOL "Disable PCH for musl" FORCE)

  message(
    STATUS
      "${BoldBlue}musl${ColorReset} C library enabled (static-PIE with ${BoldCyan}${CMAKE_C_COMPILER_ID}${ColorReset}, linker: ${BoldCyan}${ASCIICHAT_LINKER_NAME}${ColorReset})"
  )
  if(MUSL_COMPILER_RT_PATH)
    message(
      STATUS
        "Using Clang compiler-rt for musl: ${BoldMagenta}${MUSL_COMPILER_RT_PATH}${ColorReset}"
    )
  elseif(MUSL_LIBGCC_PATH)
    message(
      STATUS
        "Using GCC libgcc for musl: ${BoldMagenta}${MUSL_LIBGCC_PATH}${ColorReset}"
    )
  endif()
endfunction()
