# =============================================================================
# Post-Build Processing for Release Builds
# =============================================================================
# Handles post-build optimization steps for Release builds:
#   - Symbol stripping (removes debug info and reduces binary size)
#   - Path removal (removes embedded source paths for privacy)
#   - .comment section cleanup (Linux ELF only)
#   - DLL copying (Windows dynamic builds only)
#   - Symbol validation (verifies required symbols exist in libraries)
#
# Prerequisites (must be set before including this file):
#   - CMAKE_BUILD_TYPE: Build type
#   - TARGET: Name of the target to process (must exist before calling)
#   - CMAKE_SOURCE_DIR, CMAKE_BINARY_DIR: Project paths
#   - WIN32, UNIX, APPLE: Platform detection
#   - ASCIICHAT_LLVM_NM_EXECUTABLE: llvm-nm for symbol validation (optional)
#
# Tools required:
#   - Linux: strip, objcopy, bash (for path removal)
#   - Windows: strip, bash (for path removal - Git Bash or WSL)
#   - macOS: strip
#   - All platforms: llvm-nm (for symbol validation)
# =============================================================================

# Keep the CLI and library on the same dependency prefix.
function(asciichat_vcpkg_runtime_prefix output)
  if(DEFINED _VCPKG_INSTALLED_DIR)
    set(${output} "${_VCPKG_INSTALLED_DIR}" PARENT_SCOPE)
  elseif(DEFINED VCPKG_INSTALLED_DIR)
    set(${output} "${VCPKG_INSTALLED_DIR}" PARENT_SCOPE)
  elseif(DEFINED ENV{VCPKG_ROOT})
    set(${output} "$ENV{VCPKG_ROOT}/installed" PARENT_SCOPE)
  else()
    unset(${output} PARENT_SCOPE)
  endif()
endfunction()

function(stage_windows_vcpkg_runtime TARGET_NAME)
  if(WIN32)
    include(${CMAKE_SOURCE_DIR}/cmake/utils/CopyDLL.cmake)
    asciichat_vcpkg_runtime_prefix(VCPKG_INSTALLED)
    if(DEFINED VCPKG_INSTALLED AND DEFINED VCPKG_TARGET_TRIPLET)
      set(DLL_SOURCE_DIR "${VCPKG_INSTALLED}/${VCPKG_TARGET_TRIPLET}/bin")
      if(
        CMAKE_BUILD_TYPE MATCHES "^(Debug|Dev)$" AND IS_DIRECTORY
        "${VCPKG_INSTALLED}/${VCPKG_TARGET_TRIPLET}/debug/bin")
        set(DLL_SOURCE_DIR
            "${VCPKG_INSTALLED}/${VCPKG_TARGET_TRIPLET}/debug/bin")
      endif()

      # Copy every vcpkg runtime DLL. Keeping a hand-written list misses
      # transitive dependencies (for example FreeType's PNG/Brotli DLLs).
      file(GLOB VCPKG_DLLS RELATIVE "${DLL_SOURCE_DIR}"
           "${DLL_SOURCE_DIR}/*.dll")

      set(_runtime_dir_ids "")
      foreach(_runtime IN LISTS ASCIICHAT_WEBRTC_RUNTIME_DLLS
              ASCIICHAT_ICU_RUNTIME_DLLS)
        get_filename_component(_runtime_name "${_runtime}" NAME)
        list(REMOVE_ITEM VCPKG_DLLS "${_runtime_name}")
        get_filename_component(_runtime_dir "${_runtime}" DIRECTORY)
        string(MD5 _runtime_dir_id "${_runtime_dir}")
        list(APPEND _runtime_dir_ids "${_runtime_dir_id}")
        set(_runtime_dir_${_runtime_dir_id} "${_runtime_dir}")
        list(APPEND _runtime_names_${_runtime_dir_id} "${_runtime_name}")
      endforeach()
      list(REMOVE_DUPLICATES _runtime_dir_ids)
      foreach(_runtime_dir_id IN LISTS _runtime_dir_ids)
        stage_dlls_for_target(
          TARGET
          ${TARGET_NAME}
          NAMES
          ${_runtime_names_${_runtime_dir_id}}
          ALWAYS
          SOURCE_DIR
          "${_runtime_dir_${_runtime_dir_id}}"
          COMMENT
          "matching dependency runtime")
      endforeach()

      file(GLOB VCPKG_PDBS RELATIVE "${DLL_SOURCE_DIR}"
           "${DLL_SOURCE_DIR}/*.pdb")

      stage_dlls_for_target(
        TARGET
        ${TARGET_NAME}
        NAMES
        ${VCPKG_DLLS}
        SOURCE_DIR
        "${DLL_SOURCE_DIR}"
        COMMENT
        "from vcpkg")

      if(VCPKG_PDBS)
        stage_dlls_for_target(
          TARGET
          ${TARGET_NAME}
          NAMES
          ${VCPKG_PDBS}
          SOURCE_DIR
          "${DLL_SOURCE_DIR}"
          COMMENT
          "from vcpkg")
      endif()

      message(
        STATUS
          "DLL/PDB staging: using ${BoldCyan}cmake -E copy${ColorReset} from ${BoldBlue}${DLL_SOURCE_DIR}${ColorReset}"
      )

      # vcpkg Debug DLLs use the MSVC Debug CRT, which is not on PATH.
      if(CMAKE_BUILD_TYPE MATCHES "^(Debug|Dev)$"
         AND NOT VCPKG_BUILD_TYPE STREQUAL "release")
        if(VCPKG_TARGET_TRIPLET MATCHES "^arm64-")
          set(_debug_crt_arch arm64)
        else()
          set(_debug_crt_arch x64)
        endif()

        if(ASCIICHAT_NMAKE_EXECUTABLE)
          string(REGEX REPLACE "/VC/.*" "" _vs_install_dir
                 "${ASCIICHAT_NMAKE_EXECUTABLE}")
          file(
            GLOB _msvc_debug_crt_dirs
            "${_vs_install_dir}/VC/Redist/MSVC/*/debug_nonredist/${_debug_crt_arch}/Microsoft.VC*.DebugCRT"
          )
          if(_msvc_debug_crt_dirs)
            list(SORT _msvc_debug_crt_dirs COMPARE NATURAL ORDER DESCENDING)
            list(GET _msvc_debug_crt_dirs 0 _msvc_debug_crt_dir)
            stage_dlls_for_target(
              TARGET
              ${TARGET_NAME}
              NAMES
              msvcp140d.dll
              vcruntime140d.dll
              vcruntime140_1d.dll
              SOURCE_DIR
              "${_msvc_debug_crt_dir}"
              COMMENT
              "from MSVC Debug CRT")
          endif()
        endif()

        set(_ucrt_debug_dir
            "${WINDOWS_KITS_DIR}/bin/${WINDOWS_SDK_VERSION}/${_debug_crt_arch}/ucrt"
        )
        if(EXISTS "${_ucrt_debug_dir}/ucrtbased.dll")
          stage_dlls_for_target(
            TARGET
            ${TARGET_NAME}
            NAMES
            ucrtbased.dll
            SOURCE_DIR
            "${_ucrt_debug_dir}"
            COMMENT
            "from Windows SDK Debug UCRT")
        endif()
      endif()
    else()
      message(
        STATUS
          "DLL/PDB staging: ${BoldYellow}skipped${ColorReset} (vcpkg not configured)"
      )
    endif()
  endif()
endfunction()

# Copy DLL dependencies and PDBs to bin directory on Windows
# The executable uses project staging for vcpkg and source dependencies.
function(copy_windows_dlls TARGET_NAME)
  if(WIN32)
    if(CMAKE_BUILD_TYPE STREQUAL "Release" AND ASCIICHAT_ENFORCE_STATIC_RELEASE)
      message(
        STATUS
          "Skipping runtime DLL copying for statically linked Release target ${TARGET_NAME}"
      )
      return()
    endif()

    # Dynamic builds need their runtime dependencies beside the executable.

    include(${CMAKE_SOURCE_DIR}/cmake/utils/CopyDLL.cmake)

    # Cached source-built DLLs live in their child build directories instead of
    # the application's bin directory. Stage imported shared targets after
    # their build dependencies have produced them.
    foreach(
      _cached_runtime_target
      IN
      ITEMS
      ctoon
      asciichat-yyjson-cached
      asciichat-libplatform-cached
      asciichat-vterm
      asciichat-rnp-cached
      asciichat-libflags-cached
      asciichat-sqlite3-cached
      asciichat-rnp-json-c
      asciichat-rnp-sexpp
      freetype
      zlib
      expat
      opus
      libzstd_shared
      libminiupnpc-shared
      pcre2-8-shared
      portaudio
      websockets_shared
      datachannel
      mimalloc)
      if(TARGET ${_cached_runtime_target})
        get_target_property(_cached_runtime_imported ${_cached_runtime_target}
                            IMPORTED)
        get_target_property(_cached_runtime_type ${_cached_runtime_target} TYPE)
        if(_cached_runtime_imported
           AND _cached_runtime_type STREQUAL "SHARED_LIBRARY")
          add_custom_command(
            TARGET ${TARGET_NAME}
            POST_BUILD
            COMMAND
              "${CMAKE_COMMAND}" -E copy_if_different
              "$<TARGET_FILE:${_cached_runtime_target}>"
              "$<TARGET_FILE_DIR:${TARGET_NAME}>"
            COMMENT "Staging cached ${_cached_runtime_target} runtime"
            VERBATIM)
        endif()
      endif()
    endforeach()

    foreach(_abseil_target IN LISTS ASCIICHAT_ABSEIL_TARGETS)
      if(TARGET ${_abseil_target})
        get_target_property(_abseil_type ${_abseil_target} TYPE)
        if(_abseil_type STREQUAL "SHARED_LIBRARY")
          add_custom_command(
            TARGET ${TARGET_NAME}
            POST_BUILD
            COMMAND
              "${CMAKE_COMMAND}" -E copy_if_different
              "$<TARGET_FILE:${_abseil_target}>"
              "$<TARGET_FILE_DIR:${TARGET_NAME}>"
            COMMENT "Staging cached Abseil runtime"
            VERBATIM)
        endif()
      endif()
    endforeach()

    foreach(_catch2_target IN LISTS ASCIICHAT_CATCH2_TARGETS)
      if(TARGET ${_catch2_target})
        get_target_property(_catch2_type ${_catch2_target} TYPE)
        if(_catch2_type STREQUAL "SHARED_LIBRARY")
          add_custom_command(
            TARGET ${TARGET_NAME}
            POST_BUILD
            COMMAND
              "${CMAKE_COMMAND}" -E copy_if_different
              "$<TARGET_FILE:${_catch2_target}>"
              "$<TARGET_FILE_DIR:${TARGET_NAME}>"
            COMMENT "Staging cached Catch2 runtime"
            VERBATIM)
        endif()
      endif()
    endforeach()

    # Telemetry libraries are built outside the application's bin directory.
    foreach(_telemetry_target IN ITEMS gotel gotel_cxx otlp_c sequel)
      if(TARGET ${_telemetry_target})
        get_target_property(_telemetry_type ${_telemetry_target} TYPE)
        if(_telemetry_type STREQUAL "SHARED_LIBRARY")
          add_custom_command(
            TARGET ${TARGET_NAME}
            POST_BUILD
            COMMAND
              "${CMAKE_COMMAND}" -E copy_if_different
              "$<TARGET_FILE:${_telemetry_target}>"
              "$<TARGET_FILE_DIR:${TARGET_NAME}>"
            VERBATIM)
        endif()
      endif()
    endforeach()

    # Source-built shared dependencies do not pass through vcpkg's
    # applocal/PDB staging.  Keep their PDBs beside the runtime DLLs too,
    # so the debugger can load symbols for the complete process.  Static
    # libraries contribute their symbols to the executable PDB and do not
    # need a separate runtime PDB.
    if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
      foreach(
        _source_runtime_target
        IN
        ITEMS
        ${TARGET_NAME}
        ascii-chat-shared
        gotel
        gotel_cxx
        otlp_c
        libplatform
        sequel
        flags
        libflags-tomlc17
        bearssl
        bearssl-shared
        BearSSL::bearssl
        BearSSL::shared)
        if(TARGET ${_source_runtime_target})
          get_target_property(_source_runtime_type ${_source_runtime_target}
                              TYPE)
          get_target_property(_source_runtime_imported ${_source_runtime_target}
                              IMPORTED)
          if(
            NOT _source_runtime_imported AND
            (_source_runtime_type STREQUAL "SHARED_LIBRARY"
              OR _source_runtime_type STREQUAL "EXECUTABLE"))
            add_custom_command(
              TARGET ${TARGET_NAME}
              POST_BUILD
              COMMAND
                ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_PDB_FILE:${_source_runtime_target}>"
                "$<TARGET_FILE_DIR:${TARGET_NAME}>"
              COMMENT "Staging ${_source_runtime_target} PDB"
              VERBATIM)
          endif()
        endif()
      endforeach()
    endif()

    # BearSSL is normally built by its Make/NMake project and may not
    # appear as a CMake target.  If that build exposes a DLL directory,
    # stage its DLL and matching PDB just like the CMake-built runtimes.
    if(DEFINED BEARSSL_LIBRARY_DIRS)
      list(GET BEARSSL_LIBRARY_DIRS 0 _bearssl_library_dir)
      get_filename_component(
        _bearssl_prefix "${_bearssl_library_dir}"
        DIRECTORY)
      foreach(_bearssl_bin_dir IN ITEMS "${_bearssl_library_dir}"
              "${_bearssl_prefix}/bin")
        file(GLOB _bearssl_dlls "${_bearssl_bin_dir}/bearssl*.dll"
             "${_bearssl_bin_dir}/bearss*.dll")
        if(_bearssl_dlls)
          foreach(_bearssl_dll IN LISTS _bearssl_dlls)
            get_filename_component(_bearssl_name "${_bearssl_dll}" NAME)
            stage_dlls_for_target(
              TARGET
              ${TARGET_NAME}
              NAMES
              ${_bearssl_name}
              SOURCE_DIR
              "${_bearssl_bin_dir}"
              COMMENT
              "BearSSL runtime")
            get_filename_component(_bearssl_stem "${_bearssl_name}" NAME_WE)
            if(EXISTS "${_bearssl_bin_dir}/${_bearssl_stem}.pdb")
              stage_dlls_for_target(
                TARGET
                ${TARGET_NAME}
                NAMES
                "${_bearssl_stem}.pdb"
                SOURCE_DIR
                "${_bearssl_bin_dir}"
                COMMENT
                "BearSSL symbols")
            endif()
          endforeach()
          break()
        endif()
      endforeach()
    endif()

    # QUIC dependencies are built outside vcpkg and must be staged too.
    if(TARGET asciichat-ngtcp2
       AND TARGET asciichat-ngtcp2-crypto AND TARGET asciichat-nghttp3)
      get_target_property(_quic_runtime_type asciichat-ngtcp2 TYPE)
      if(_quic_runtime_type STREQUAL "SHARED_LIBRARY")
        foreach(_quic_runtime asciichat-ngtcp2 asciichat-ngtcp2-crypto
                asciichat-nghttp3)
          add_custom_command(
            TARGET ${TARGET_NAME}
            POST_BUILD
            COMMAND
              "${CMAKE_COMMAND}" -E copy_if_different
              "$<TARGET_FILE:${_quic_runtime}>"
              "$<TARGET_FILE_DIR:${TARGET_NAME}>"
            VERBATIM)
        endforeach()
      endif()
    endif()

    stage_windows_vcpkg_runtime(${TARGET_NAME})
    asciichat_vcpkg_runtime_prefix(VCPKG_INSTALLED)

    # Stage FFmpeg separately only when it came from outside vcpkg. When
    # vcpkg supplied it, the active configuration's DLLs were included in
    # the complete runtime batch above.
    if(DEFINED DEPENDENCY_CACHE_DIR)
      # Copy the runtime matching the libraries selected at configure time.
      get_target_property(_ffmpeg_link_dirs asciichat-ffmpeg
                          INTERFACE_LINK_DIRECTORIES)
      if(NOT _ffmpeg_link_dirs
         OR _ffmpeg_link_dirs STREQUAL "_ffmpeg_link_dirs-NOTFOUND")
        set(_ffmpeg_link_dirs "")
      endif()
      if(_ffmpeg_link_dirs)
        list(GET _ffmpeg_link_dirs 0 _ffmpeg_library_dir)
        get_filename_component(
          _ffmpeg_prefix "${_ffmpeg_library_dir}"
          DIRECTORY)
      else()
        set(_ffmpeg_prefix "")
      endif()
      set(FFMPEG_DLL_DIR "${_ffmpeg_prefix}/bin")
      set(_ffmpeg_is_from_vcpkg FALSE)
      if(DEFINED VCPKG_INSTALLED)
        cmake_path(
          IS_PREFIX VCPKG_INSTALLED "${FFMPEG_DLL_DIR}"
          NORMALIZE _ffmpeg_is_from_vcpkg)
      endif()
      if(_ffmpeg_is_from_vcpkg)
        message(STATUS "FFmpeg DLLs: included in vcpkg runtime staging")
      elseif(EXISTS "${FFMPEG_DLL_DIR}")
        file(GLOB FFMPEG_DLL_PATHS "${FFMPEG_DLL_DIR}/av*.dll"
             "${FFMPEG_DLL_DIR}/sw*.dll")
        set(FFMPEG_DLLS "")
        foreach(FFMPEG_DLL_PATH IN LISTS FFMPEG_DLL_PATHS)
          get_filename_component(FFMPEG_DLL_NAME "${FFMPEG_DLL_PATH}" NAME)
          list(APPEND FFMPEG_DLLS "${FFMPEG_DLL_NAME}")
        endforeach()
        stage_dlls_for_target(
          TARGET
          ${TARGET_NAME}
          NAMES
          ${FFMPEG_DLLS}
          SOURCE_DIR
          "${FFMPEG_DLL_DIR}"
          COMMENT
          "from deps-cache FFmpeg")
        message(
          STATUS "FFmpeg DLLs: from ${BoldBlue}${FFMPEG_DLL_DIR}${ColorReset}")
      else()
        message(
          STATUS
            "FFmpeg DLLs: ${BoldYellow}skipped${ColorReset} (not found in deps-cache)"
        )
      endif()
    endif()
  endif()
endfunction()

# =============================================================================
# Path Validation Function (Release builds only)
# =============================================================================
# Validates that Release binaries don't contain developer paths like:
#   - C:\Users\*  (Windows)
#   - /home/*     (Linux)
#   - /Users/*    (macOS)
#
# This is a security/privacy measure to ensure release binaries don't leak
# information about the build environment.
#
# Parameters:
#   TARGET_NAME - The executable target to validate
#
# Example:
#   validate_no_developer_paths(ascii-chat)
# =============================================================================
function(validate_no_developer_paths TARGET_NAME)
  if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
    return()
  endif()

  if(ASCIICHAT_SKIP_HARDENING_VALIDATION)
    message(
      STATUS "Path validation skipped: ASCIICHAT_SKIP_HARDENING_VALIDATION=ON")
    return()
  endif()

  if(NOT ASCIICHAT_LLVM_STRINGS_EXECUTABLE)
    message(STATUS "Path validation skipped: llvm-strings not found")
    return()
  endif()

  add_custom_command(
    TARGET ${TARGET_NAME}
    POST_BUILD
    COMMAND
      ${CMAKE_COMMAND} -DLLVM_STRINGS=${ASCIICHAT_LLVM_STRINGS_EXECUTABLE}
      -DBINARY=$<TARGET_FILE:${TARGET_NAME}> -P
      ${CMAKE_SOURCE_DIR}/cmake/utils/ValidatePaths.cmake
    COMMENT "Validating no developer paths in ${TARGET_NAME}"
    VERBATIM)
endfunction()

# Check if Release build is statically linked (warns if not)
# - Linux: Uses ldd to verify binary has no dynamic dependencies (must be
# "statically linked")
# - Windows: Checks that only system DLLs are linked (ntdll, kernel32, etc.)
# - macOS: Uses otool to verify only system frameworks are linked
function(check_static_linking TARGET_NAME)
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    if(BUILD_SHARED_LIBS AND NOT USE_MUSL)
      message(STATUS "Static linking audit skipped for shared Release build")
      return()
    endif()
    if(NOT ASCIICHAT_ENFORCE_STATIC_RELEASE)
      message(STATUS "Static linking enforcement disabled for Release builds")
      return()
    endif()
    if(UNIX AND NOT APPLE)
      set(PLATFORM "linux")
      set(STATIC_AUDIT_TOOL "${ASCIICHAT_LLVM_READELF_EXECUTABLE}")
      if(NOT STATIC_AUDIT_TOOL)
        find_program(STATIC_AUDIT_TOOL NAMES llvm-readelf readelf)
      endif()
    elseif(WIN32)
      set(PLATFORM "windows")
      set(STATIC_AUDIT_TOOL "${ASCIICHAT_LLVM_READOBJ_EXECUTABLE}")
    elseif(APPLE)
      set(PLATFORM "macos")
      set(STATIC_AUDIT_TOOL "")
    endif()

    if(NOT ASCIICHAT_BASH_EXECUTABLE)
      message(FATAL_ERROR "Static Release audit requires bash")
    endif()
    if((PLATFORM STREQUAL "linux" OR PLATFORM STREQUAL "windows")
       AND NOT STATIC_AUDIT_TOOL)
      message(
        FATAL_ERROR "Static Release audit tool is missing for ${PLATFORM}")
    endif()

    add_custom_command(
      TARGET ${TARGET_NAME}
      POST_BUILD
      COMMAND
        ${ASCIICHAT_BASH_EXECUTABLE}
        "${CMAKE_SOURCE_DIR}/cmake/utils/check_static_linking.sh"
        "$<TARGET_FILE:${TARGET_NAME}>" "${PLATFORM}" "${STATIC_AUDIT_TOOL}"
      COMMENT "Verifying static linking for Release build"
      VERBATIM)
  endif()
endfunction()

# Strip symbols in Release builds and clean .comment section
# Note: .comment section is ELF-specific (Linux only)
# Windows uses PE format (no .comment section)
# macOS uses Mach-O format (no .comment section)
# Also ensure no debug info paths are embedded
# Coverage runtimes need embedded counter paths to write their gcda files.
if(CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT ASCIICHAT_ENABLE_COVERAGE)
  # Use centralized executables from FindPrograms.cmake
  set(STRIP_EXECUTABLE "${ASCIICHAT_STRIP_EXECUTABLE}")
  set(OBJCOPY_EXECUTABLE "${ASCIICHAT_OBJCOPY_EXECUTABLE}")
  # On Windows, ensure tool paths have drive letter prefix for timeout command
  if(WIN32 AND STRIP_EXECUTABLE)
    file(TO_CMAKE_PATH "${STRIP_EXECUTABLE}" STRIP_EXECUTABLE)
    cmake_path(ABSOLUTE_PATH STRIP_EXECUTABLE NORMALIZE)
  endif()
  if(WIN32 AND OBJCOPY_EXECUTABLE)
    file(TO_CMAKE_PATH "${OBJCOPY_EXECUTABLE}" OBJCOPY_EXECUTABLE)
    cmake_path(ABSOLUTE_PATH OBJCOPY_EXECUTABLE NORMALIZE)
  endif()
  if(STRIP_EXECUTABLE AND OBJCOPY_EXECUTABLE)
    # Only run .comment cleaning on Linux (ELF format)
    # Windows (PE) and macOS (Mach-O) don't have .comment sections
    if(UNIX AND NOT APPLE AND NOT WIN32)
      add_custom_command(
        TARGET ascii-chat
        POST_BUILD
          # Clean .comment section BEFORE stripping (remove duplicates, keep
          # version string)
        COMMAND
          ${CMAKE_SOURCE_DIR}/cmake/utils/clean_comment.sh
          $<TARGET_FILE:ascii-chat>
          # Strip symbols but keep custom sections
          # Use --strip-debug instead of --strip-unneeded to preserve custom
          # sections
        COMMAND
          timeout
          60
          ${STRIP_EXECUTABLE}
          --strip-debug
          --keep-section=.comment
          --keep-section=.ascii_chat
          --keep-section=.version
          $<TARGET_FILE:ascii-chat>
        COMMENT "Deduplicating .comment section and stripping debug symbols")
      # Remove embedded file paths from binary using bash script (much faster
      # than PowerShell)
      # Note: DEPENDS is not supported for TARGET form, but the script path is
      # explicit in COMMAND
      add_custom_command(
        TARGET ascii-chat
        POST_BUILD
        COMMAND
          bash "${CMAKE_SOURCE_DIR}/cmake/utils/remove_paths.sh"
          "$<TARGET_FILE:ascii-chat>" "${CMAKE_SOURCE_DIR}"
          "${CMAKE_BINARY_DIR}"
        COMMENT "Removing embedded file paths from ascii-chat binary")

      # Validate no debug sections AFTER stripping (Release builds only)
      if(CMAKE_BUILD_TYPE STREQUAL "Release"
         AND ASCIICHAT_LLVM_READELF_EXECUTABLE)
        add_custom_command(
          TARGET ascii-chat
          POST_BUILD
          COMMAND
            ${CMAKE_COMMAND} -DMODE=no_debug -DBINARY=$<TARGET_FILE:ascii-chat>
            -DLLVM_READELF=${ASCIICHAT_LLVM_READELF_EXECUTABLE} -P
            ${CMAKE_SOURCE_DIR}/cmake/utils/ValidateBinary.cmake
          COMMENT "Validating no debug sections"
          VERBATIM)
      endif()
    else()
      # On Windows, use strip to remove debug info and paths
      # Note: Windows PE format doesn't have .comment sections
      if(WIN32)
        # Strip symbols first
        # Note: no `timeout` wrapper - Windows timeout.exe is a wait command,
        # not a command runner
        add_custom_command(
          TARGET ascii-chat
          POST_BUILD
          COMMAND ${STRIP_EXECUTABLE} --strip-all $<TARGET_FILE:ascii-chat>
          COMMENT "Stripping symbols and debug info from ascii-chat")
        # Then remove embedded file paths from binary using bash script (much
        # faster than PowerShell)
        # Use centralized ASCIICHAT_BASH_EXECUTABLE from FindPrograms.cmake
        if(ASCIICHAT_BASH_EXECUTABLE)
          # Helper function to convert Windows paths to bash compatible format
          # Auto-detects WSL vs Git Bash/MSYS - the script will do runtime
          # detection
          # We'll pass Windows paths as-is and let the script handle conversion
          # This avoids CMake needing to know which bash is being used
          function(convert_windows_to_wsl_path WINDOWS_PATH OUTPUT_VAR)
            # Just pass through - the bash script will detect and convert
            set(${OUTPUT_VAR} "${WINDOWS_PATH}" PARENT_SCOPE)
          endfunction()

          # Convert script path
          if(CMAKE_SOURCE_DIR MATCHES "^[A-Za-z]:")
            convert_windows_to_wsl_path(
              "${CMAKE_SOURCE_DIR}/cmake/utils/remove_paths.sh" SCRIPT_PATH_BASH
            )
          else()
            set(SCRIPT_PATH_BASH
                "${CMAKE_SOURCE_DIR}/cmake/utils/remove_paths.sh")
          endif()

          # Convert binary path, source dir, and build dir for bash to access
          # files
          # Note: We need to use generator expressions, so we'll convert in the
          # script itself
          # But for the script path, we can convert it here
          # The script will handle path conversion internally for its arguments

          # Note: DEPENDS is not supported for TARGET form, but the script path
          # is explicit in COMMAND
          add_custom_command(
            TARGET ascii-chat
            POST_BUILD
            COMMAND
              ${ASCIICHAT_BASH_EXECUTABLE} "${SCRIPT_PATH_BASH}"
              "$<TARGET_FILE:ascii-chat>" "${CMAKE_SOURCE_DIR}"
              "${CMAKE_BINARY_DIR}"
            COMMENT "Removing embedded file paths from ascii-chat binary")
        else()
          message(
            WARNING
              "Bash not found (ASCIICHAT_BASH_EXECUTABLE) - cannot remove embedded paths from binary"
          )
        endif()
      else()
        # macOS: strip symbols then codesign (must strip BEFORE codesigning)
        add_custom_command(
          TARGET ascii-chat
          POST_BUILD
          COMMAND ${STRIP_EXECUTABLE} $<TARGET_FILE:ascii-chat>
          COMMENT "Stripping symbols from ascii-chat")
        # Code sign after stripping (codesign_target is defined in
        # CodeSigning.cmake)
        codesign_target(ascii-chat)
      endif()
    endif()
  elseif(STRIP_EXECUTABLE)
    # Fallback: just strip symbols if objcopy not available
    if(APPLE)
      add_custom_command(
        TARGET ascii-chat
        POST_BUILD
        COMMAND ${STRIP_EXECUTABLE} $<TARGET_FILE:ascii-chat>
        COMMENT "Stripping symbols from ascii-chat")
      # Code sign after stripping (codesign_target is defined in
      # CodeSigning.cmake)
      codesign_target(ascii-chat)
    else()
      add_custom_command(
        TARGET ascii-chat
        POST_BUILD
        COMMAND
          timeout 60 ${STRIP_EXECUTABLE} --strip-all $<TARGET_FILE:ascii-chat>
        COMMENT "Stripping symbols from ascii-chat")
    endif()
  endif()

  # Validate no developer paths remain in the final binary
  # This runs AFTER stripping and path removal to validate the final result
  validate_no_developer_paths(ascii-chat)
endif()
