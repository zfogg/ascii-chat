# =============================================================================
# FindPrograms.cmake - Centralized Program Discovery
# =============================================================================
# This module finds all external programs used by the build system ONCE.
# Other modules should use the cached variables instead of calling find_program.
#
# Naming convention: ASCIICHAT_<NAME>_EXECUTABLE
#
# Programs found:
#   - ASCIICHAT_CCACHE_EXECUTABLE: ccache compiler cache
#   - ASCIICHAT_LLVM_CONFIG_EXECUTABLE: llvm-config for LLVM toolchain info
#   - ASCIICHAT_CLANG_EXECUTABLE: clang C compiler
#   - ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE: clang++ C++ compiler
#   - ASCIICHAT_CLANG_TIDY_EXECUTABLE: clang-tidy static analyzer
#   - ASCIICHAT_CPPCHECK_EXECUTABLE: cppcheck static analyzer
#   - ASCIICHAT_BASH_EXECUTABLE: bash shell (Git Bash on Windows)
#   - ASCIICHAT_MAKE_EXECUTABLE: GNU Make (MSYS2/Unix)
#   - ASCIICHAT_STRIP_EXECUTABLE: strip for removing symbols
#   - ASCIICHAT_OBJCOPY_EXECUTABLE: objcopy for binary manipulation
#   - ASCIICHAT_PYTHON3_EXECUTABLE: Python 3 interpreter
#   - ASCIICHAT_NINJA_EXECUTABLE: Ninja build system
#   - ASCIICHAT_SCAN_BUILD_EXECUTABLE: scan-build static analyzer wrapper
#   - ASCIICHAT_ZIP_EXECUTABLE: zip archiver
#   - ASCIICHAT_LLVM_AR_EXECUTABLE: llvm-ar archiver
#   - ASCIICHAT_LLVM_RANLIB_EXECUTABLE: llvm-ranlib archive indexer
#   - ASCIICHAT_LLVM_NM_EXECUTABLE: llvm-nm symbol table viewer
#   - ASCIICHAT_LLVM_READELF_EXECUTABLE: llvm-readelf for ELF binary analysis
#   - ASCIICHAT_LLVM_READOBJ_EXECUTABLE: llvm-readobj for PE import analysis
# - ASCIICHAT_LLVM_OBJDUMP_EXECUTABLE: llvm-objdump for binary
# disassembly/analysis
#   - ASCIICHAT_LLVM_STRIP_EXECUTABLE: llvm-strip for removing symbols
#   - ASCIICHAT_LLD_EXECUTABLE: LLD linker
#   - ASCIICHAT_GMAKE_EXECUTABLE: GNU Make (macOS)
# - ASCIICHAT_CLANG_CL_EXECUTABLE: clang-cl MSVC-compatible compiler (Windows
# only)
# - ASCIICHAT_LLVM_LIB_EXECUTABLE: llvm-lib library archive tool (Windows only)
#   - ASCIICHAT_BREW_EXECUTABLE: Homebrew package manager (macOS/Linux)
#
# Exported paths (for modules that need to find additional LLVM tools):
#   - ASCIICHAT_LLVM_BINDIR: LLVM bin directory from llvm-config --bindir
# - ASCIICHAT_LLVM_TOOL_SEARCH_PATHS: Search paths for LLVM tools (bindir first)
#   - ASCIICHAT_LLVM_SEARCH_PATHS: Fallback LLVM search paths
#
# Prerequisites:
#   - Colors.cmake must be included first (for status messages)
#   - Can run before or after project() - uses CMAKE_HOST_SYSTEM_NAME
#
# Usage in other modules:
#   if(ASCIICHAT_CCACHE_EXECUTABLE)
#       set(CMAKE_C_COMPILER_LAUNCHER "${ASCIICHAT_CCACHE_EXECUTABLE}")
#   endif()
#
#   # Finding additional LLVM tools:
#   find_program(MY_TOOL my-tool HINTS ${ASCIICHAT_LLVM_TOOL_SEARCH_PATHS})
# =============================================================================

# Guard against multiple inclusions
if(DEFINED _ASCIICHAT_FIND_PROGRAMS_INCLUDED)
  return()
endif()
set(_ASCIICHAT_FIND_PROGRAMS_INCLUDED TRUE)

# =============================================================================
# Homebrew detection (must run before other search paths)
# =============================================================================
# Find brew first so we can use HOMEBREW_PREFIX in all subsequent search hints.
# This sets HOMEBREW_PREFIX as a CACHE INTERNAL variable for use by all cmake
# files.
set(HOMEBREW_PREFIX "" CACHE INTERNAL "Homebrew installation prefix")
if(NOT WIN32)
  find_program(
    ASCIICHAT_BREW_EXECUTABLE
    NAMES brew
    HINTS /opt/homebrew/bin /home/linuxbrew/.linuxbrew/bin /usr/local/bin
    DOC "Homebrew package manager")
  if(ASCIICHAT_BREW_EXECUTABLE)
    execute_process(
      COMMAND ${ASCIICHAT_BREW_EXECUTABLE} --prefix
      OUTPUT_VARIABLE
        _BREW_PREFIX_OUTPUT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
      RESULT_VARIABLE _BREW_PREFIX_RESULT)
    if(_BREW_PREFIX_RESULT EQUAL 0 AND _BREW_PREFIX_OUTPUT)
      set(HOMEBREW_PREFIX "${_BREW_PREFIX_OUTPUT}"
          CACHE INTERNAL "Homebrew installation prefix")
    endif()
    unset(_BREW_PREFIX_OUTPUT)
    unset(_BREW_PREFIX_RESULT)
  endif()
endif()

# =============================================================================
# Convert PATH environment variable from colon-separated to CMake list format
# =============================================================================
# On Unix systems, PATH is colon-separated. CMake requires semicolon-separated
# lists.
# This conversion allows find_program to properly search all PATH directories.
if(WIN32)
  # Windows PATH is already semicolon-separated. Replacing colons here splits
  # drive prefixes such as C:\LLVM into invalid entries like C and /LLVM.
  set(_CMAKE_PATH_LIST "$ENV{PATH}")
else()
  string(REPLACE ":" ";" _CMAKE_PATH_LIST "$ENV{PATH}")
endif()

# =============================================================================
# Platform-specific search paths
# =============================================================================
if(WIN32)
  set(_LLVM_SEARCH_PATHS
      # CI installs vovkos LLVM with dev libraries here
      "C:/LLVM/bin"
      # Scoop global install (--global flag installs to ProgramData)
      "C:/ProgramData/scoop/apps/llvm/current/bin"
      "C:/ProgramData/scoop/shims"
      # Scoop user install
      "$ENV{USERPROFILE}/scoop/apps/llvm/current/bin"
      "$ENV{USERPROFILE}/scoop/shims"
      # Official LLVM installer locations (usually lacks dev libraries)
      "$ENV{PROGRAMFILES}/LLVM/bin"
      "$ENV{LOCALAPPDATA}/Programs/LLVM/bin"
      "C:/Program Files/LLVM/bin")
  set(_BASH_SEARCH_PATHS
      # CI exports the MSYS2 installation used by autotools dependencies.
      "$ENV{MSYS2_ROOT}/usr/bin"
      "$ENV{MSYS2_ROOT}/bin"
      # Git for Windows (64-bit)
      "C:/Program Files/Git/usr/bin"
      "C:/Program Files/Git/bin"
      "C:/Program Files/Git/cmd"
      "$ENV{ProgramFiles}/Git/usr/bin"
      "$ENV{ProgramFiles}/Git/bin"
      "$ENV{ProgramFiles}/Git/cmd"
      "$ENV{ProgramW6432}/Git/usr/bin"
      "$ENV{ProgramW6432}/Git/bin"
      "$ENV{ProgramW6432}/Git/cmd"
      # Git for Windows (user install)
      "$ENV{LOCALAPPDATA}/Programs/Git/usr/bin"
      "$ENV{LOCALAPPDATA}/Programs/Git/bin"
      "$ENV{LOCALAPPDATA}/Programs/Git/cmd"
      # WSL bash (last resort)
      "$ENV{SystemRoot}/system32")
elseif(APPLE)
  set(_LLVM_SEARCH_PATHS ${HOMEBREW_PREFIX}/opt/llvm/bin ${HOMEBREW_PREFIX}/bin
      /usr/local/bin /usr/bin)
  set(_BASH_SEARCH_PATHS /bin /usr/bin /usr/local/bin)
else()
  # Linux
  set(_LLVM_SEARCH_PATHS
      /root/.nix-profile/bin
      /nix/var/nix/profiles/default/bin
      /usr/local/bin
      /usr/lib/llvm/bin
      /usr/lib/llvm-23/bin
      /usr/lib/llvm-22/bin
      /usr/lib/llvm-21/bin
      /usr/lib/llvm-20/bin
      /usr/lib/llvm-19/bin
      /usr/lib/llvm-18/bin
      /usr/lib/llvm-17/bin
      /usr/lib/llvm-16/bin
      /usr/lib/llvm-15/bin
      /usr/bin
      /usr/sbin)
  set(_BASH_SEARCH_PATHS /bin /usr/bin /usr/sbin)
endif()

# Export LLVM search paths for use by other modules (e.g., Clang.cmake)
set(ASCIICHAT_LLVM_SEARCH_PATHS "${_LLVM_SEARCH_PATHS}"
    CACHE INTERNAL "LLVM search paths")
unset(_LLVM_SEARCH_PATHS)

# =============================================================================
# ccache - Compiler cache for faster rebuilds
# =============================================================================
if(WIN32)
  set(_CCACHE_HINTS "$ENV{USERPROFILE}/scoop/shims"
      "$ENV{LOCALAPPDATA}/Programs/ccache")
elseif(APPLE)
  set(_CCACHE_HINTS ${HOMEBREW_PREFIX}/bin /usr/local/bin)
else()
  set(_CCACHE_HINTS /usr/lib/ccache /usr/local/bin)
endif()
if(ASCIICHAT_DISABLE_CCACHE)
  set(ASCIICHAT_CCACHE_EXECUTABLE "ASCIICHAT_CCACHE_EXECUTABLE-NOTFOUND"
      CACHE FILEPATH "ccache compiler cache" FORCE)
else()
  find_program(
    ASCIICHAT_CCACHE_EXECUTABLE ccache
    HINTS ${_CCACHE_HINTS}
    DOC "ccache compiler cache")
endif()
unset(_CCACHE_HINTS)

# =============================================================================
# LLVM Version Configuration
# =============================================================================
# Supported LLVM versions (newest first for priority)
set(_LLVM_SUPPORTED_VERSIONS 23 22 21 20 19 18)

# =============================================================================
# llvm-config - LLVM toolchain configuration (MUST BE FIRST)
# =============================================================================
# llvm-config is the SINGLE SOURCE OF TRUTH for which LLVM installation to use.
# All other LLVM tools (clang, clang++, llvm-ar, etc.) are discovered from
# the same installation via `llvm-config --bindir`.
#
# Detection strategy:
#   1. Trust the PATH: find_program will search user's PATH first
#   2. Fallback to known LLVM locations if not in PATH
#
# To use a specific LLVM installation, set ASCIICHAT_LLVM_CONFIG_EXECUTABLE:
#   cmake -B build -DASCIICHAT_LLVM_CONFIG_EXECUTABLE=/usr/bin/llvm-config

# Build versioned names list for llvm-config
set(_llvm_config_names)
foreach(_ver IN LISTS _LLVM_SUPPORTED_VERSIONS)
  list(APPEND _llvm_config_names llvm-config-${_ver})
endforeach()
list(APPEND _llvm_config_names llvm-config llvm-config.exe)

# A CMake cache can outlive a Homebrew LLVM upgrade.  Validate an existing
# value before reusing it; otherwise CMake can keep invoking an old
# llvm-config whose dylib dependencies no longer exist.
if(ASCIICHAT_LLVM_CONFIG_EXECUTABLE)
  execute_process(
    COMMAND "${ASCIICHAT_LLVM_CONFIG_EXECUTABLE}" --version
    RESULT_VARIABLE _llvm_config_cached_result
    OUTPUT_QUIET ERROR_QUIET)
  if(NOT _llvm_config_cached_result EQUAL 0)
    message(
      STATUS
        "Cached llvm-config is not executable; rediscovering the selected LLVM toolchain"
    )
    unset(ASCIICHAT_LLVM_CONFIG_EXECUTABLE CACHE)
    unset(ASCIICHAT_LLVM_CONFIG_EXECUTABLE)
  endif()
  unset(_llvm_config_cached_result)
endif()

# When the compiler is explicitly selected, keep llvm-config in the same LLVM
# installation.  This avoids choosing an unrelated stale PATH entry and is
# especially important for cross-compiles, where llvm-config is host tooling.
if(NOT ASCIICHAT_LLVM_CONFIG_EXECUTABLE AND CMAKE_C_COMPILER)
  get_filename_component(_selected_compiler_dir "${CMAKE_C_COMPILER}" DIRECTORY)
  foreach(_llvm_config_name IN LISTS _llvm_config_names)
    if(EXISTS "${_selected_compiler_dir}/${_llvm_config_name}")
      execute_process(
        COMMAND "${_selected_compiler_dir}/${_llvm_config_name}" --version
        RESULT_VARIABLE _llvm_config_candidate_result
        OUTPUT_QUIET ERROR_QUIET)
      if(_llvm_config_candidate_result EQUAL 0)
        set(ASCIICHAT_LLVM_CONFIG_EXECUTABLE
            "${_selected_compiler_dir}/${_llvm_config_name}" CACHE FILEPATH
              "llvm-config for LLVM toolchain info (determines which LLVM installation to use)"
              FORCE)
        break()
      endif()
      unset(_llvm_config_candidate_result)
    endif()
  endforeach()
  unset(_selected_compiler_dir)
endif()

# Fall back to PATH and the configured LLVM search paths when no valid
# compiler-adjacent tool was found.
if(NOT ASCIICHAT_LLVM_CONFIG_EXECUTABLE)
  find_program(
    ASCIICHAT_LLVM_CONFIG_EXECUTABLE
    NAMES ${_llvm_config_names}
    PATHS ${_CMAKE_PATH_LIST} ${ASCIICHAT_LLVM_SEARCH_PATHS} NO_DEFAULT_PATH
    DOC
      "llvm-config for LLVM toolchain info (determines which LLVM installation to use)"
  )
endif()
unset(_llvm_config_names)

# Get the LLVM bindir from llvm-config - ALL LLVM tools MUST come from this
# directory
# This ensures clang, clang++, clang-tidy, llvm-ar, llvm-ranlib,
# LLD
# all come from the same LLVM installation for ABI compatibility.
set(_llvm_bindir_result "")
if(ASCIICHAT_LLVM_CONFIG_EXECUTABLE)
  execute_process(
    COMMAND "${ASCIICHAT_LLVM_CONFIG_EXECUTABLE}" --bindir
    OUTPUT_VARIABLE
      _llvm_bindir_result OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
    RESULT_VARIABLE _llvm_config_exit_code)
  if(NOT _llvm_config_exit_code EQUAL 0)
    set(_llvm_bindir_result "")
    message(WARNING "Failed to get LLVM bindir from llvm-config")
  endif()
  unset(_llvm_config_exit_code)
endif()
# Cache it for use by other modules (use FORCE to update on reconfigure)
set(ASCIICHAT_LLVM_BINDIR "${_llvm_bindir_result}"
    CACHE INTERNAL "LLVM bin directory from llvm-config" FORCE)
unset(_llvm_bindir_result)

# Debug output for LLVM discovery (helps diagnose CI issues)
if(WIN32)
  if(ASCIICHAT_LLVM_CONFIG_EXECUTABLE)
    message(
      STATUS "[DEBUG] llvm-config found: ${ASCIICHAT_LLVM_CONFIG_EXECUTABLE}")
  else()
    message(
      STATUS "[DEBUG] llvm-config NOT found - will use fallback search paths")
  endif()
  if(ASCIICHAT_LLVM_BINDIR)
    message(
      STATUS "[DEBUG] LLVM bindir from llvm-config: ${ASCIICHAT_LLVM_BINDIR}")
  else()
    message(
      STATUS
        "[DEBUG] LLVM bindir NOT set - tools will be searched in fallback paths"
    )
  endif()
endif()

# Build unified LLVM tool search paths for fallback searches
if(ASCIICHAT_LLVM_BINDIR)
  set(ASCIICHAT_LLVM_TOOL_SEARCH_PATHS "${ASCIICHAT_LLVM_BINDIR}"
      ${ASCIICHAT_LLVM_SEARCH_PATHS})
else()
  set(ASCIICHAT_LLVM_TOOL_SEARCH_PATHS ${ASCIICHAT_LLVM_SEARCH_PATHS})
endif()
set(ASCIICHAT_LLVM_TOOL_SEARCH_PATHS "${ASCIICHAT_LLVM_TOOL_SEARCH_PATHS}"
    CACHE INTERNAL "LLVM tool search paths" FORCE)

# =============================================================================
# Helper macro to find LLVM tools from the correct installation
# =============================================================================
# When ASCIICHAT_LLVM_BINDIR is set, we ONLY search there (NO_DEFAULT_PATH)
# to ensure all tools come from the same LLVM installation.
# This prevents ABI mismatches when multiple LLVM versions are installed.
#
# Usage: _find_llvm_tool(VAR_NAME base_name [base_name2 ...])
# Example: _find_llvm_tool(ASCIICHAT_CLANG_EXECUTABLE clang)
# -> searches for: clang, clang-23, clang-22, clang-21, clang-20, clang-19,
# clang-18
macro(_find_llvm_tool VAR_NAME)
  # Build list of names: base names first, then versioned variants
  set(_tool_names ${ARGN})
  foreach(_base IN ITEMS ${ARGN})
    foreach(_ver IN LISTS _LLVM_SUPPORTED_VERSIONS)
      list(APPEND _tool_names ${_base}-${_ver})
    endforeach()
  endforeach()

  if(ASCIICHAT_LLVM_BINDIR)
    # Strict mode: ONLY search in the llvm-config bindir
    find_program(
      ${VAR_NAME}
      NAMES ${_tool_names}
      PATHS "${ASCIICHAT_LLVM_BINDIR}" NO_DEFAULT_PATH
      DOC "LLVM tool from ${ASCIICHAT_LLVM_BINDIR}")

    # If strict search fails, fall back to PATH search (useful for Nix where
    # store paths may not be accessible)
    if(NOT ${VAR_NAME})
      find_program(
        ${VAR_NAME}
        NAMES ${_tool_names}
        PATHS
          ${_CMAKE_PATH_LIST} ${ASCIICHAT_LLVM_TOOL_SEARCH_PATHS}
          NO_DEFAULT_PATH
        DOC "LLVM tool (fallback from PATH)")
    endif()
    # Some distributions package the linker separately from LLVM and
    # expose it only through PATH (for example, lld-21 in /usr/bin while
    # llvm-config reports /usr/lib/llvm-23/bin).  Accept only that linker
    # fallback; all other LLVM tools must remain from one installation.
    if(VAR_NAME STREQUAL "ASCIICHAT_LLD_EXECUTABLE" AND NOT ${VAR_NAME})
      if(UNIX AND NOT APPLE)
        find_program(
          ${VAR_NAME}
          NAMES ${_tool_names}
          PATHS /usr/bin /usr/local/bin NO_DEFAULT_PATH
          DOC "LLVM linker from the system tool directories")
      else()
        find_program(
          ${VAR_NAME}
          NAMES ${_tool_names}
          DOC "LLVM linker from the system PATH")
      endif()
    endif()
  else()
    # Fallback mode: search PATH (from environment) first, then known locations
    find_program(
      ${VAR_NAME}
      NAMES ${_tool_names}
      PATHS
        ${_CMAKE_PATH_LIST} ${ASCIICHAT_LLVM_TOOL_SEARCH_PATHS} NO_DEFAULT_PATH
      DOC "LLVM tool")
  endif()
  # Finally honor the process PATH.  This is the source of truth for tools
  # such as llvm-nm when LLVM was installed by the user's environment.
  if(NOT ${VAR_NAME})
    find_program(${VAR_NAME} NAMES ${_tool_names} DOC "LLVM tool from PATH")
  endif()
  unset(_tool_names)
endmacro()

# =============================================================================
# Clang compilers - clang, clang++
# =============================================================================
# These MUST come from the same LLVM installation as llvm-config
_find_llvm_tool(ASCIICHAT_CLANG_EXECUTABLE clang)
_find_llvm_tool(ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE clang++)

# =============================================================================
# Clang tools - clang-tidy and scan-build
# =============================================================================
_find_llvm_tool(ASCIICHAT_CLANG_TIDY_EXECUTABLE clang-tidy)
_find_llvm_tool(ASCIICHAT_SCAN_BUILD_EXECUTABLE scan-build)

# clang-tidy must be from the same LLVM installation as the compiler. A
# mismatched tidy can reject that compiler's PCH format and break every Debug
# compile, so leave the optional analyzer disabled instead.
if(ASCIICHAT_LLVM_BINDIR AND ASCIICHAT_CLANG_TIDY_EXECUTABLE)
  file(REAL_PATH "${ASCIICHAT_CLANG_TIDY_EXECUTABLE}" _asciichat_tidy_real)
  file(REAL_PATH "${ASCIICHAT_LLVM_BINDIR}" _asciichat_llvm_bin_real)
  if(NOT _asciichat_tidy_real MATCHES "^${_asciichat_llvm_bin_real}([/\\\\]|$)")
    message(
      WARNING
        "Ignoring clang-tidy from a different LLVM installation: ${ASCIICHAT_CLANG_TIDY_EXECUTABLE}"
    )
    set(ASCIICHAT_CLANG_TIDY_EXECUTABLE ""
        CACHE FILEPATH "clang-tidy from the selected LLVM installation" FORCE)
  endif()
endif()

# =============================================================================
# cppcheck - Static analyzer
# =============================================================================
if(WIN32)
  set(_CPPCHECK_HINTS "$ENV{USERPROFILE}/scoop/shims"
      "$ENV{ProgramFiles}/Cppcheck" "C:/Program Files/Cppcheck")
elseif(APPLE)
  set(_CPPCHECK_HINTS ${HOMEBREW_PREFIX}/bin /usr/local/bin)
else()
  set(_CPPCHECK_HINTS /usr/bin /usr/local/bin)
endif()
find_program(
  ASCIICHAT_CPPCHECK_EXECUTABLE
  NAMES cppcheck
  HINTS ${_CPPCHECK_HINTS}
  DOC "cppcheck static analyzer")
unset(_CPPCHECK_HINTS)

# =============================================================================
# bash - Shell (Git Bash on Windows)
# =============================================================================
# On Windows, prefer Git Bash for consistent path handling
find_program(
  ASCIICHAT_BASH_EXECUTABLE
  NAMES bash bash.exe
  HINTS ${_BASH_SEARCH_PATHS} NO_DEFAULT_PATH
  DOC "bash shell")
if(NOT ASCIICHAT_BASH_EXECUTABLE)
  find_program(ASCIICHAT_BASH_EXECUTABLE NAMES bash bash.exe DOC "bash shell")
endif()

# GNU Make. On Windows, prefer the same exported MSYS2 installation as Bash so
# autotools dependencies do not mix tools from different environments.
if(WIN32)
  set(_MAKE_SEARCH_PATHS "$ENV{MSYS2_ROOT}/usr/bin" "$ENV{MSYS2_ROOT}/bin")
else()
  set(_MAKE_SEARCH_PATHS /usr/local/bin /usr/bin /bin)
endif()
find_program(
  ASCIICHAT_MAKE_EXECUTABLE
  NAMES make gmake make.exe gmake.exe
  HINTS ${_MAKE_SEARCH_PATHS} NO_DEFAULT_PATH
  DOC "GNU Make")
if(NOT ASCIICHAT_MAKE_EXECUTABLE)
  find_program(
    ASCIICHAT_MAKE_EXECUTABLE
    NAMES make gmake make.exe gmake.exe
    DOC "GNU Make")
endif()
unset(_MAKE_SEARCH_PATHS)
# Windows fallback: try direct path checking for common Git Bash locations
if(NOT ASCIICHAT_BASH_EXECUTABLE AND WIN32)
  set(_bash_candidate_paths
      "$ENV{SystemRoot}/system32/bash.exe"
      "$ENV{ProgramFiles}/Git/usr/bin/bash.exe"
      "$ENV{ProgramFiles}/Git/bin/bash.exe"
      "$ENV{ProgramW6432}/Git/usr/bin/bash.exe"
      "$ENV{ProgramW6432}/Git/bin/bash.exe"
      "$ENV{LOCALAPPDATA}/Programs/Git/usr/bin/bash.exe"
      "$ENV{LOCALAPPDATA}/Programs/Git/bin/bash.exe"
      "C:/Program Files/Git/usr/bin/bash.exe"
      "C:/Program Files/Git/bin/bash.exe")
  foreach(_bash_path IN LISTS _bash_candidate_paths)
    if(_bash_path AND EXISTS "${_bash_path}")
      set(ASCIICHAT_BASH_EXECUTABLE "${_bash_path}"
          CACHE FILEPATH "bash shell" FORCE)
      break()
    endif()
  endforeach()
  unset(_bash_candidate_paths)
endif()

# =============================================================================
# Binary manipulation tools - strip, objcopy
# =============================================================================
_find_llvm_tool(ASCIICHAT_STRIP_EXECUTABLE llvm-strip strip)
_find_llvm_tool(ASCIICHAT_OBJCOPY_EXECUTABLE llvm-objcopy objcopy)
_find_llvm_tool(ASCIICHAT_LLVM_STRIP_EXECUTABLE llvm-strip)

# =============================================================================
# LLVM archiver and analysis tools
# =============================================================================
_find_llvm_tool(ASCIICHAT_LLVM_AR_EXECUTABLE llvm-ar)
_find_llvm_tool(ASCIICHAT_LLVM_RANLIB_EXECUTABLE llvm-ranlib)
_find_llvm_tool(ASCIICHAT_LLVM_NM_EXECUTABLE llvm-nm)
_find_llvm_tool(ASCIICHAT_LLVM_READELF_EXECUTABLE llvm-readelf readelf)
_find_llvm_tool(ASCIICHAT_LLVM_READOBJ_EXECUTABLE llvm-readobj)
_find_llvm_tool(ASCIICHAT_LLVM_OBJDUMP_EXECUTABLE llvm-objdump objdump)
_find_llvm_tool(ASCIICHAT_LLVM_STRINGS_EXECUTABLE llvm-strings strings)

# LLVM's binary-analysis utilities are not shipped by every Clang package.
# The platform tools are ABI-compatible for these read-only inspections, so
# retain the LLVM tool when present and fall back to the system implementation
# when a valid LLVM installation does not provide it.
if(NOT ASCIICHAT_LLVM_READELF_EXECUTABLE AND UNIX AND NOT APPLE)
  find_program(
    ASCIICHAT_LLVM_READELF_EXECUTABLE
    NAMES readelf
    DOC "ELF reader for binary validation")
endif()
if(NOT ASCIICHAT_LLVM_STRINGS_EXECUTABLE AND UNIX)
  find_program(
    ASCIICHAT_LLVM_STRINGS_EXECUTABLE
    NAMES strings
    DOC "String extractor for binary path validation")
endif()

# =============================================================================
# Windows-specific LLVM tools - clang-cl, llvm-lib
# =============================================================================
if(WIN32)
  _find_llvm_tool(ASCIICHAT_CLANG_CL_EXECUTABLE clang-cl)
  _find_llvm_tool(ASCIICHAT_LLVM_LIB_EXECUTABLE llvm-lib)

  # GitHub's windows-latest image and local developer machines may have a
  # newer Visual Studio release whose tools are not on PATH. Use vswhere to
  # discover the active installation instead of assuming a specific year.
  if(NOT ASCIICHAT_NMAKE_EXECUTABLE)
    find_program(
      _ASCIICHAT_VSWHERE_EXECUTABLE
      NAMES vswhere vswhere.exe
      PATHS
        "$ENV{ProgramFiles}/Microsoft Visual Studio/Installer"
        "C:/Program Files (x86)/Microsoft Visual Studio/Installer"
      DOC "Visual Studio installation locator")
    if(_ASCIICHAT_VSWHERE_EXECUTABLE)
      execute_process(
        COMMAND
          "${_ASCIICHAT_VSWHERE_EXECUTABLE}" -latest -products * -property
          installationPath
        OUTPUT_VARIABLE
          _ASCIICHAT_VS_INSTALL_DIR OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
      )
      if(_ASCIICHAT_VS_INSTALL_DIR)
        if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "ARM64|arm64|aarch64"
           OR VCPKG_TARGET_TRIPLET MATCHES "^arm64-")
          set(_ASCIICHAT_NMAKE_SUFFIXES "Hostarm64/arm64" "Hostx64/arm64"
              "Hostarm64/x64")
        else()
          set(_ASCIICHAT_NMAKE_SUFFIXES "Hostx64/x64" "Hostx86/x64")
        endif()
        foreach(_ASCIICHAT_NMAKE_SUFFIX IN LISTS _ASCIICHAT_NMAKE_SUFFIXES)
          file(
            GLOB _ASCIICHAT_NMAKE_CANDIDATES LIST_DIRECTORIES FALSE
            "${_ASCIICHAT_VS_INSTALL_DIR}/VC/Tools/MSVC/*/bin/${_ASCIICHAT_NMAKE_SUFFIX}/nmake.exe"
          )
          if(_ASCIICHAT_NMAKE_CANDIDATES)
            break()
          endif()
        endforeach()
        if(NOT _ASCIICHAT_NMAKE_CANDIDATES)
          file(GLOB_RECURSE _ASCIICHAT_NMAKE_CANDIDATES LIST_DIRECTORIES FALSE
               "${_ASCIICHAT_VS_INSTALL_DIR}/VC/Tools/MSVC/*/bin/*/*/nmake.exe")
        endif()
        if(_ASCIICHAT_NMAKE_CANDIDATES)
          list(
            SORT _ASCIICHAT_NMAKE_CANDIDATES COMPARE NATURAL ORDER DESCENDING)
          list(GET _ASCIICHAT_NMAKE_CANDIDATES 0 ASCIICHAT_NMAKE_EXECUTABLE)
          set(ASCIICHAT_NMAKE_EXECUTABLE "${ASCIICHAT_NMAKE_EXECUTABLE}"
              CACHE FILEPATH "Microsoft NMAKE" FORCE)
        endif()
      endif()
    endif()
    unset(_ASCIICHAT_NMAKE_CANDIDATES)
    unset(_ASCIICHAT_NMAKE_SUFFIX)
    unset(_ASCIICHAT_NMAKE_SUFFIXES)
    unset(_ASCIICHAT_VS_INSTALL_DIR)
    unset(_ASCIICHAT_VSWHERE_EXECUTABLE CACHE)
  endif()

  # Debug output for Windows LLVM tools (helps diagnose CI issues)
  message(STATUS "[DEBUG] clang-cl found: ${ASCIICHAT_CLANG_CL_EXECUTABLE}")
  message(STATUS "[DEBUG] llvm-lib found: ${ASCIICHAT_LLVM_LIB_EXECUTABLE}")
  message(
    STATUS "[DEBUG] LLVM tool search paths: ${ASCIICHAT_LLVM_TOOL_SEARCH_PATHS}"
  )

  # MSVC lib.exe - native Windows archiver, more reliable than llvm-lib for
  # nmake builds
  # Look in the same directory as nmake (they're both in VS VC tools bin)
  if(ASCIICHAT_NMAKE_EXECUTABLE)
    get_filename_component(_nmake_dir "${ASCIICHAT_NMAKE_EXECUTABLE}" DIRECTORY)
    set(_MSVC_LIB_HINTS "${_nmake_dir}")
    unset(_nmake_dir)
  endif()
  find_program(
    ASCIICHAT_MSVC_LIB_EXECUTABLE
    NAMES lib.exe
    HINTS ${_MSVC_LIB_HINTS}
    PATHS
      "$ENV{VCToolsInstallDir}/bin/Hostx64/x64"
      "$ENV{ProgramFiles}/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "C:/Program Files/Microsoft Visual Studio/2022/Enterprise/VC/Tools/MSVC/14.42.34433/bin/Hostx64/x64"
      "C:/Program Files/Microsoft Visual Studio/2022/Enterprise/VC/Tools/MSVC/14.29.30133/bin/Hostx64/x64"
    DOC "MSVC lib.exe archiver")
  message(STATUS "[DEBUG] nmake found: ${ASCIICHAT_NMAKE_EXECUTABLE}")
  message(STATUS "[DEBUG] MSVC lib.exe found: ${ASCIICHAT_MSVC_LIB_EXECUTABLE}")
  unset(_MSVC_LIB_HINTS)
endif()

# Python is optional for developer-only tooling such as clang-tidy. Search PATH
# so native builds do not depend on a Python installation or hard-coded paths.
find_program(
  ASCIICHAT_PYTHON3_EXECUTABLE
  NAMES python3 python
  DOC "Optional Python 3 interpreter for developer tooling")

# =============================================================================
# Ninja - Build system
# =============================================================================
if(WIN32)
  set(_NINJA_HINTS
      "$ENV{USERPROFILE}/scoop/apps/ninja/current"
      "$ENV{ProgramData}/scoop/apps/ninja/current"
      "$ENV{USERPROFILE}/scoop/shims" "$ENV{LOCALAPPDATA}/Programs/Ninja"
      "$ENV{ProgramFiles}/Ninja")
elseif(APPLE)
  set(_NINJA_HINTS ${HOMEBREW_PREFIX}/bin /usr/local/bin)
else()
  set(_NINJA_HINTS /usr/bin /usr/local/bin)
endif()
find_program(
  ASCIICHAT_NINJA_EXECUTABLE
  NAMES ninja ninja-build
  HINTS ${_NINJA_HINTS}
  DOC "Ninja build system")
unset(_NINJA_HINTS)

# =============================================================================
# zip - Archive creation
# =============================================================================
if(WIN32)
  set(_ZIP_HINTS "$ENV{USERPROFILE}/scoop/shims"
      "$ENV{ProgramFiles}/Git/usr/bin" "C:/Program Files/Git/usr/bin")
elseif(APPLE)
  set(_ZIP_HINTS /usr/bin ${HOMEBREW_PREFIX}/bin)
else()
  set(_ZIP_HINTS /usr/bin /usr/local/bin)
endif()
find_program(
  ASCIICHAT_ZIP_EXECUTABLE
  NAMES zip
  HINTS ${_ZIP_HINTS}
  DOC "zip archiver")
unset(_ZIP_HINTS)

# =============================================================================
# Doxygen - Documentation generator
# =============================================================================
if(WIN32)
  set(_DOXYGEN_HINTS "$ENV{USERPROFILE}/scoop/shims"
      "$ENV{ProgramFiles}/doxygen/bin" "C:/Program Files/doxygen/bin")
elseif(APPLE)
  set(_DOXYGEN_HINTS ${HOMEBREW_PREFIX}/bin /usr/local/bin
      /Applications/Doxygen.app/Contents/Resources)
else()
  set(_DOXYGEN_HINTS /usr/bin /usr/local/bin)
endif()
find_program(
  ASCIICHAT_DOXYGEN_EXECUTABLE
  NAMES doxygen
  HINTS ${_DOXYGEN_HINTS}
  DOC "Doxygen documentation generator")
unset(_DOXYGEN_HINTS)

# =============================================================================
# gmake - GNU Make (macOS)
# =============================================================================
if(APPLE)
  find_program(
    ASCIICHAT_GMAKE_EXECUTABLE
    NAMES gmake
    HINTS ${HOMEBREW_PREFIX}/bin /usr/local/bin
    DOC "GNU Make")
endif()

# =============================================================================
# LLD linker (platform-specific names)
# =============================================================================
# LLD has different "flavors" for different platforms:
#   - ld.lld    : ELF linker (Linux)
#   - ld64.lld  : Mach-O linker (macOS) - mimics Apple's ld64
#   - lld-link  : COFF/PE linker (Windows)
# Clang's -fuse-ld=lld automatically selects the right flavor.
if(APPLE)
  _find_llvm_tool(ASCIICHAT_LLD_EXECUTABLE ld64.lld lld)
elseif(WIN32)
  _find_llvm_tool(ASCIICHAT_LLD_EXECUTABLE lld-link lld)
else()
  # Linux/Unix
  _find_llvm_tool(ASCIICHAT_LLD_EXECUTABLE ld.lld lld)
  # The LLVM helper may not run during the early compiler/bootstrap phase,
  # while musl still requires a linker during that same configure.  Probe
  # the standard installation directories directly as a final LLD-only
  # fallback.
  if(NOT ASCIICHAT_LLD_EXECUTABLE)
    find_program(
      ASCIICHAT_LLD_EXECUTABLE
      NAMES
        ld.lld
        lld
        ld.lld-23
        ld.lld-22
        ld.lld-21
        ld.lld-20
        ld.lld-19
      PATHS /usr/bin /usr/local/bin NO_DEFAULT_PATH
      DOC "System LLD linker")
  endif()
endif()

# =============================================================================
# Packaging tools (platform-specific)
# =============================================================================

# Windows packaging tools
if(WIN32)
  # NSIS - Nullsoft Scriptable Install System
  find_program(
    ASCIICHAT_NSIS_EXECUTABLE
    NAMES makensis
    PATHS
      "$ENV{ProgramFiles}/NSIS" "$ENV{ProgramFiles\(x86\)}/NSIS"
      "C:/Program Files/NSIS" "C:/Program Files (x86)/NSIS" PATH_SUFFIXES bin
    DOC "NSIS makensis installer creator")

  # WiX v4+ (.NET tool)
  find_program(
    ASCIICHAT_WIX_EXECUTABLE
    NAMES wix
    HINTS
      "$ENV{USERPROFILE}/.dotnet/tools" "$ENV{ProgramFiles}/dotnet/tools"
      "$ENV{ProgramFiles}/WiX Toolset v6.0/bin"
      "$ENV{ProgramFiles}/WiX Toolset v5.0/bin"
      "$ENV{ProgramFiles}/WiX Toolset v4.0/bin"
    DOC "WiX v4+ .NET tool")

  # WiX v3 tools (candle and light)
  find_program(
    ASCIICHAT_WIX_CANDLE_EXECUTABLE
    NAMES candle.exe candle
    PATHS
      "$ENV{WIX}/bin" "C:/Program Files (x86)/WiX Toolset v3.14/bin"
      "C:/Program Files/WiX Toolset v3.14/bin"
      "C:/Program Files (x86)/WiX Toolset v3.11/bin"
      "C:/Program Files/WiX Toolset v3.11/bin"
    DOC "WiX v3 candle compiler")

  find_program(
    ASCIICHAT_WIX_LIGHT_EXECUTABLE
    NAMES light.exe light
    PATHS
      "$ENV{WIX}/bin" "C:/Program Files (x86)/WiX Toolset v3.14/bin"
      "C:/Program Files/WiX Toolset v3.14/bin"
      "C:/Program Files (x86)/WiX Toolset v3.11/bin"
      "C:/Program Files/WiX Toolset v3.11/bin"
    DOC "WiX v3 light linker")

  # NMAKE - for building BearSSL on Windows
  # Search common Visual Studio installation paths
  find_program(
    ASCIICHAT_NMAKE_EXECUTABLE
    NAMES nmake
    HINTS
      "$ENV{VCToolsInstallDir}/bin/Hostx64/x64"
      "$ENV{VSINSTALLDIR}/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles}/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles}/Microsoft Visual Studio/2022/Professional/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles}/Microsoft Visual Studio/2022/Enterprise/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles}/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/2022/Professional/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/2022/Enterprise/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"
      "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/2019/Community/VC/Tools/MSVC/*/bin/Hostx64/x64"
    DOC "Microsoft NMAKE")
endif()

# macOS packaging tools
if(APPLE)
  find_program(
    ASCIICHAT_PRODUCTBUILD_EXECUTABLE
    NAMES productbuild
    HINTS /usr/bin
    DOC "macOS productbuild installer creator")
endif()

# Linux packaging tools
if(UNIX AND NOT APPLE)
  find_program(
    ASCIICHAT_DPKG_DEB_EXECUTABLE
    NAMES dpkg-deb
    HINTS /usr/bin /usr/local/bin
    DOC "Debian dpkg-deb package builder")

  find_program(
    ASCIICHAT_RPMBUILD_EXECUTABLE
    NAMES rpmbuild
    HINTS /usr/bin /usr/local/bin
    DOC "RPM rpmbuild package builder")

endif()

# =============================================================================
# Cleanup temporary variables
# =============================================================================
unset(_BASH_SEARCH_PATHS)

# =============================================================================
# Status summary (optional, controlled by ASCIICHAT_VERBOSE_FIND_PROGRAMS)
# =============================================================================
if(ASCIICHAT_VERBOSE_FIND_PROGRAMS)
  message(
    STATUS "FindPrograms: ASCIICHAT_LLVM_BINDIR = ${ASCIICHAT_LLVM_BINDIR}")
  message(
    STATUS
      "FindPrograms: ASCIICHAT_CCACHE_EXECUTABLE = ${ASCIICHAT_CCACHE_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_LLVM_CONFIG_EXECUTABLE = ${ASCIICHAT_LLVM_CONFIG_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_CLANG_EXECUTABLE = ${ASCIICHAT_CLANG_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE = ${ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_CLANG_TIDY_EXECUTABLE = ${ASCIICHAT_CLANG_TIDY_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_BASH_EXECUTABLE = ${ASCIICHAT_BASH_EXECUTABLE}")
  message(
    STATUS
      "FindPrograms: ASCIICHAT_STRIP_EXECUTABLE = ${ASCIICHAT_STRIP_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_PYTHON3_EXECUTABLE = ${ASCIICHAT_PYTHON3_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_NINJA_EXECUTABLE = ${ASCIICHAT_NINJA_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_ZIP_EXECUTABLE = ${ASCIICHAT_ZIP_EXECUTABLE}")
  message(
    STATUS
      "FindPrograms: ASCIICHAT_LLD_EXECUTABLE = ${ASCIICHAT_LLD_EXECUTABLE}")
  message(
    STATUS
      "FindPrograms: ASCIICHAT_LLVM_AR_EXECUTABLE = ${ASCIICHAT_LLVM_AR_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_LLVM_RANLIB_EXECUTABLE = ${ASCIICHAT_LLVM_RANLIB_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_LLVM_NM_EXECUTABLE = ${ASCIICHAT_LLVM_NM_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_LLVM_STRINGS_EXECUTABLE = ${ASCIICHAT_LLVM_STRINGS_EXECUTABLE}"
  )
  message(
    STATUS
      "FindPrograms: ASCIICHAT_DOXYGEN_EXECUTABLE = ${ASCIICHAT_DOXYGEN_EXECUTABLE}"
  )
  if(WIN32)
    message(
      STATUS
        "FindPrograms: ASCIICHAT_CLANG_CL_EXECUTABLE = ${ASCIICHAT_CLANG_CL_EXECUTABLE}"
    )
    message(
      STATUS
        "FindPrograms: ASCIICHAT_LLVM_LIB_EXECUTABLE = ${ASCIICHAT_LLVM_LIB_EXECUTABLE}"
    )
    message(
      STATUS
        "FindPrograms: ASCIICHAT_NSIS_EXECUTABLE = ${ASCIICHAT_NSIS_EXECUTABLE}"
    )
    message(
      STATUS
        "FindPrograms: ASCIICHAT_WIX_EXECUTABLE = ${ASCIICHAT_WIX_EXECUTABLE}")
    message(
      STATUS
        "FindPrograms: ASCIICHAT_WIX_CANDLE_EXECUTABLE = ${ASCIICHAT_WIX_CANDLE_EXECUTABLE}"
    )
    message(
      STATUS
        "FindPrograms: ASCIICHAT_WIX_LIGHT_EXECUTABLE = ${ASCIICHAT_WIX_LIGHT_EXECUTABLE}"
    )
    message(
      STATUS
        "FindPrograms: ASCIICHAT_NMAKE_EXECUTABLE = ${ASCIICHAT_NMAKE_EXECUTABLE}"
    )
  endif()
  if(APPLE)
    message(
      STATUS
        "FindPrograms: ASCIICHAT_PRODUCTBUILD_EXECUTABLE = ${ASCIICHAT_PRODUCTBUILD_EXECUTABLE}"
    )
    message(
      STATUS
        "FindPrograms: ASCIICHAT_GMAKE_EXECUTABLE = ${ASCIICHAT_GMAKE_EXECUTABLE}"
    )
  endif()
  if(UNIX AND NOT APPLE)
    message(
      STATUS
        "FindPrograms: ASCIICHAT_DPKG_DEB_EXECUTABLE = ${ASCIICHAT_DPKG_DEB_EXECUTABLE}"
    )
    message(
      STATUS
        "FindPrograms: ASCIICHAT_RPMBUILD_EXECUTABLE = ${ASCIICHAT_RPMBUILD_EXECUTABLE}"
    )
  endif()
endif()

# =============================================================================
# Required Programs Validation
# =============================================================================
# Check for programs that are required for all builds.
# See docs/topics/build.dox for complete requirements documentation.
#
# Required for ALL builds:
#   - clang: C compiler (ascii-chat is Clang-only)
#   - clang++: C++ compiler for project dependencies and tooling
#   - llvm-config: identifies LLVM paths on Unix
#   - llvm-ar: static library archiver
#   - llvm-ranlib: static library indexer
#
# Required for Windows only:
#   - llvm-lib: for BearSSL static library build
#
# Required for Linux Release builds with USE_MUSL=ON:
#   - clang: Clang compiler targeting musl for application and dependencies
#   - lld: LLVM linker (for static-PIE linking)
#   (Validated in MuslDependencies.cmake when USE_MUSL is enabled)
#
# Required for panic builds:
#   - bash: runs panic instrumentation scripts
# =============================================================================

# clang is required for all builds (ascii-chat is a Clang-only project)
if(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND NOT ASCIICHAT_CLANG_EXECUTABLE)
  message(
    FATAL_ERROR
      "clang not found. Install LLVM/Clang:\n"
      "  Windows: winget install LLVM.LLVM  OR  scoop install llvm\n"
      "  macOS:   brew install llvm\n"
      "  Linux:   sudo apt install clang  OR  sudo pacman -S clang")
endif()

# clang++ is required for C++ dependencies and tooling
if(CMAKE_C_COMPILER_ID STREQUAL "Clang"
   AND NOT ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE)
  message(
    FATAL_ERROR
      "clang++ not found. Required for C++ dependencies and tooling. Install LLVM/Clang:\n"
      "  Windows: winget install LLVM.LLVM  OR  scoop install llvm\n"
      "  macOS:   brew install llvm\n"
      "  Linux:   sudo apt install clang  OR  sudo pacman -S clang")
endif()

# llvm-config identifies the LLVM installation on Unix. Windows binaries can
# be located from the compiler path when llvm-config.exe is unavailable.
if(CMAKE_C_COMPILER_ID STREQUAL "Clang"
   AND NOT WIN32 AND NOT ASCIICHAT_LLVM_CONFIG_EXECUTABLE)
  message(
    FATAL_ERROR
      "llvm-config not found. Required to identify LLVM on Unix. Install LLVM:\n"
      "  macOS:   brew install llvm\n"
      "  Linux:   sudo apt install llvm  OR  sudo pacman -S llvm")
endif()

# llvm-ar is required for static library archiving
if(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND NOT ASCIICHAT_LLVM_AR_EXECUTABLE)
  message(
    FATAL_ERROR
      "llvm-ar not found. Install LLVM:\n"
      "  Windows: winget install LLVM.LLVM  OR  scoop install llvm\n"
      "  macOS:   brew install llvm\n"
      "  Linux:   sudo apt install llvm  OR  sudo pacman -S llvm")
endif()

# llvm-ranlib is required for static library indexing
if(CMAKE_C_COMPILER_ID STREQUAL "Clang"
   AND NOT ASCIICHAT_LLVM_RANLIB_EXECUTABLE)
  message(
    FATAL_ERROR
      "llvm-ranlib not found. Install LLVM:\n"
      "  Windows: winget install LLVM.LLVM  OR  scoop install llvm\n"
      "  macOS:   brew install llvm\n"
      "  Linux:   sudo apt install llvm  OR  sudo pacman -S llvm")
endif()

# Windows-specific: llvm-lib is required for BearSSL static library
if(CMAKE_C_COMPILER_ID STREQUAL "Clang"
   AND WIN32 AND NOT ASCIICHAT_LLVM_LIB_EXECUTABLE)
  message(
    FATAL_ERROR
      "llvm-lib not found (required for BearSSL on Windows). Install LLVM:\n"
      "  winget install LLVM.LLVM  OR  scoop install llvm")
endif()

# Windows-specific: clang-cl is required for BearSSL build
if(CMAKE_C_COMPILER_ID STREQUAL "Clang"
   AND WIN32 AND NOT ASCIICHAT_CLANG_CL_EXECUTABLE)
  message(
    FATAL_ERROR
      "clang-cl not found (required for BearSSL on Windows). Install LLVM:\n"
      "  winget install LLVM.LLVM  OR  scoop install llvm")
endif()

# Windows-specific: nmake is required for BearSSL build
if(WIN32 AND NOT ASCIICHAT_NMAKE_EXECUTABLE)
  message(
    FATAL_ERROR
      "nmake not found (required for BearSSL on Windows). Install Visual Studio Build Tools:\n"
      "  winget install Microsoft.VisualStudio.2022.BuildTools\n"
      "  OR download from: https://visualstudio.microsoft.com/visual-cpp-build-tools/"
  )
endif()

# =============================================================================
# Optional Programs Validation Function
# =============================================================================
# This function validates programs that are only required when specific options
# are enabled. Call it after project() and after setting options like
# ASCIICHAT_ENABLE_ANALYZERS, ASCIICHAT_BUILD_WITH_PANIC, USE_MUSL, etc.
#
# Usage in CMakeLists.txt (after project() and option definitions):
#   asciichat_validate_optional_programs()
# =============================================================================
function(asciichat_validate_optional_programs)
  # ASCIICHAT_ENABLE_ANALYZERS requires clang-tidy
  if(ASCIICHAT_ENABLE_ANALYZERS AND NOT ASCIICHAT_CLANG_TIDY_EXECUTABLE)
    message(
      WARNING
        "Disabling analyzers because a clang-tidy matching the selected LLVM compiler was not found. Install clang-tidy:\n"
        "  Windows: winget install LLVM.LLVM  OR  scoop install llvm\n"
        "  macOS:   brew install llvm\n"
        "  Linux:   sudo apt install clang-tidy  OR  sudo pacman -S clang")
    set(ASCIICHAT_ENABLE_ANALYZERS OFF
        CACHE BOOL "Run clang-tidy and cppcheck during builds" FORCE)
  endif()

  # ASCIICHAT_BUILD_WITH_PANIC requires bash for panic scripts
  if(ASCIICHAT_BUILD_WITH_PANIC AND NOT ASCIICHAT_BASH_EXECUTABLE)
    message(
      FATAL_ERROR
        "ASCIICHAT_BUILD_WITH_PANIC=ON but bash not found.\n"
        "  Windows: Install Git for Windows (includes Git Bash)\n"
        "  macOS/Linux: bash should be available at /bin/bash")
  endif()

  # USE_MUSL uses Clang's compiler-rt; no GCC runtime compiler is required.
  # Note: More detailed validation happens in MuslDependencies.cmake
  if(USE_MUSL)
    if(NOT ASCIICHAT_LLD_EXECUTABLE)
      message(
        FATAL_ERROR
          "USE_MUSL=ON but lld not found (required for static-PIE linking). Install LLVM:\n"
          "  Debian/Ubuntu: sudo apt install lld\n" "  Arch: sudo pacman -S lld"
      )
    endif()
  endif()
endfunction()
