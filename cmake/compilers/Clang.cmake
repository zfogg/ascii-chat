# =============================================================================
# Clang Toolchain Configuration Module
# =============================================================================
# Determines LLVM root directory in ONE place using llvm-config.
# Trusts the PATH ordering: user ensures desired llvm-config is found first.
# All platforms (Windows, macOS, Linux) use the same approach.
#
# This module handles:
# - Compiler detection and selection via llvm-config
# - Clang resource directory configuration
# - macOS SDK path configuration
# - LLVM library paths and linking
# - LLVM tools (llvm-ar, llvm-ranlib)
#
# Functions:
#   - configure_clang_pre_project(): Sets up compiler before project()
#   - configure_clang_post_project(): Sets up library paths after project()
#   - find_llvm_tools(): Finds llvm-ar and llvm-ranlib
# - fix_clang_ranlib(): Fixes the Clang archive tool not being called
# automatically (after project())
#
# Prerequisites:
#   - configure_clang_pre_project() must run before project()
#   - configure_clang_post_project() must run after project()
#   - fix_clang_ranlib() must run after project()
# =============================================================================

# =============================================================================
# Part 1: Pre-project() Configuration (Compiler Selection)
# =============================================================================
# SINGLE SOURCE OF TRUTH: Use llvm-config to determine LLVM root directory
# Trust the PATH: user ensures desired llvm-config is in PATH first
# =============================================================================

function(configure_clang_pre_project)
  # FindPrograms runs before project(), so CMAKE_C_COMPILER_ID is not
  # available yet.  Seed the centralized tool variables from the compiler
  # selected by the CMake preset when necessary.
  if(NOT ASCIICHAT_CLANG_EXECUTABLE AND CMAKE_C_COMPILER)
    find_program(_selected_clang NAMES "${CMAKE_C_COMPILER}")
    if(_selected_clang)
      set(ASCIICHAT_CLANG_EXECUTABLE "${_selected_clang}"
          CACHE FILEPATH "Selected Clang compiler" FORCE)
    elseif(EXISTS "${CMAKE_C_COMPILER}")
      set(ASCIICHAT_CLANG_EXECUTABLE "${CMAKE_C_COMPILER}"
          CACHE FILEPATH "Selected Clang compiler" FORCE)
    endif()
  endif()
  if(NOT ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE AND CMAKE_CXX_COMPILER)
    find_program(_selected_clangxx NAMES "${CMAKE_CXX_COMPILER}")
    if(_selected_clangxx)
      set(ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE "${_selected_clangxx}"
          CACHE FILEPATH "Selected Clang C++ compiler" FORCE)
    elseif(EXISTS "${CMAKE_CXX_COMPILER}")
      set(ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE "${CMAKE_CXX_COMPILER}"
          CACHE FILEPATH "Selected Clang C++ compiler" FORCE)
    endif()
  endif()

  # Check for ccache and use it if available (from centralized
  # FindPrograms.cmake)
  if(NOT CMAKE_C_COMPILER_LAUNCHER AND ASCIICHAT_CCACHE_EXECUTABLE)
    set(CMAKE_C_COMPILER_LAUNCHER "${ASCIICHAT_CCACHE_EXECUTABLE}"
        CACHE STRING "C compiler launcher" FORCE)
  else()
    if(DEFINED CMAKE_C_COMPILER_LAUNCHER
       AND CMAKE_C_COMPILER_LAUNCHER MATCHES "(^|[;/])ccache(\\.exe)?($|[; ])")
      message(
        STATUS
          "${BoldYellow}ccache${ColorReset} not found; clearing compiler launcher."
      )
      unset(CMAKE_C_COMPILER_LAUNCHER CACHE)
    endif()
  endif()

  # =============================================================================
  # SINGLE SOURCE OF TRUTH: Determine LLVM root directory via llvm-config or
  # clang path
  # Trust PATH: use FindPrograms.cmake result which respects user's PATH
  # =============================================================================
  set(LLVM_ROOT_PREFIX "")
  set(LLVM_CONFIG_EXECUTABLE "${ASCIICHAT_LLVM_CONFIG_EXECUTABLE}")

  # clang.exe defaults to the GNU Windows target on Windows hosts. The
  # project links against the MSVC CRT and Windows SDK, so select the MSVC
  # target before project() runs compiler checks and generates build rules.
  if(WIN32 AND NOT CMAKE_C_COMPILER_TARGET)
    if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "ARM64|aarch64"
       OR VCPKG_TARGET_TRIPLET MATCHES "^arm64-")
      set(_asciichat_windows_target "aarch64-pc-windows-msvc")
    else()
      set(_asciichat_windows_target "x86_64-pc-windows-msvc")
    endif()
    set(CMAKE_C_COMPILER_TARGET "${_asciichat_windows_target}"
        CACHE STRING "Windows Clang target")
    set(CMAKE_CXX_COMPILER_TARGET "${_asciichat_windows_target}"
        CACHE STRING "Windows Clang C++ target")
  endif()

  if(LLVM_CONFIG_EXECUTABLE)
    # Get LLVM root directory from llvm-config (Unix/macOS/Windows)
    execute_process(
      COMMAND ${LLVM_CONFIG_EXECUTABLE} --prefix
      OUTPUT_VARIABLE
        LLVM_ROOT_PREFIX OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)

    # Check for clang executable (with .exe on Windows)
    if(WIN32)
      set(_clang_check_path "${LLVM_ROOT_PREFIX}/bin/clang.exe")
    else()
      set(_clang_check_path "${LLVM_ROOT_PREFIX}/bin/clang")
    endif()

    if(NOT LLVM_ROOT_PREFIX)
      message(FATAL_ERROR "llvm-config --prefix returned empty result")
    endif()

    # Check if clang exists at the reported location, or use found
    # ASCIICHAT_CLANG_EXECUTABLE (useful for Nix)
    if(NOT EXISTS "${_clang_check_path}")
      if(ASCIICHAT_CLANG_EXECUTABLE)
        message(
          STATUS
            "clang not found at llvm-config path (${_clang_check_path}), using found clang: ${ASCIICHAT_CLANG_EXECUTABLE}"
        )
        # Derive LLVM root from the found clang executable for Nix compatibility
        get_filename_component(
          _clang_dir "${ASCIICHAT_CLANG_EXECUTABLE}"
          DIRECTORY)
        get_filename_component(LLVM_ROOT_PREFIX "${_clang_dir}" DIRECTORY)
        unset(_clang_dir)
      else()
        message(
          FATAL_ERROR
            "llvm-config reported LLVM at ${LLVM_ROOT_PREFIX}, but clang not found at ${_clang_check_path}\n"
            "Verify llvm-config is working correctly:\n"
            "  ${LLVM_CONFIG_EXECUTABLE} --prefix")
      endif()
    endif()
    unset(_clang_check_path)
  elseif((WIN32 OR APPLE) AND ASCIICHAT_CLANG_EXECUTABLE)
    # Official pre-built LLVM releases on Windows/macOS may omit llvm-config
    get_filename_component(_clang_dir "${ASCIICHAT_CLANG_EXECUTABLE}" DIRECTORY)
    get_filename_component(LLVM_ROOT_PREFIX "${_clang_dir}" DIRECTORY)
    unset(_clang_dir)

    if(WIN32)
      set(_clang_bin "${LLVM_ROOT_PREFIX}/bin/clang.exe")
    else()
      set(_clang_bin "${LLVM_ROOT_PREFIX}/bin/clang")
    endif()
    if(NOT EXISTS "${_clang_bin}")
      message(
        FATAL_ERROR
          "Failed to determine LLVM root directory from clang path: ${ASCIICHAT_CLANG_EXECUTABLE}\n"
          "Expected clang at: ${_clang_bin}")
    endif()
    unset(_clang_bin)
    message(
      STATUS
        "${BoldGreen}Detected LLVM${ColorReset} root from clang: ${BoldCyan}${LLVM_ROOT_PREFIX}${ColorReset}"
    )
  else()
    message(
      FATAL_ERROR
        "llvm-config not found in PATH. Install LLVM and ensure it's in PATH:\n"
        "  Windows: winget install LLVM.LLVM  OR  scoop install llvm\n"
        "  macOS: brew install llvm\n"
        "  Debian/Ubuntu: sudo apt install llvm\n"
        "  Fedora/RHEL: sudo dnf install llvm\n" "  Arch: sudo pacman -S llvm")
  endif()

  message(
    STATUS
      "${BoldGreen}Found LLVM${ColorReset} at: ${BoldCyan}${LLVM_ROOT_PREFIX}${ColorReset}"
  )

  # A selected Clang toolchain is a complete suite, not just a compiler.
  # Fail during configure if the archive, symbol, object, or archive-index
  # tools are missing instead of allowing a later link/package step to fail.
  asciichat_require_tool(ASCIICHAT_CLANG_EXECUTABLE "clang")
  asciichat_require_tool(ASCIICHAT_CLANG_PLUS_PLUS_EXECUTABLE "clang++")
  asciichat_require_tool(ASCIICHAT_LLVM_AR_EXECUTABLE "llvm-ar")
  asciichat_require_tool(ASCIICHAT_LLVM_RANLIB_EXECUTABLE "llvm-ranlib")
  asciichat_require_tool(ASCIICHAT_LLVM_NM_EXECUTABLE "llvm-nm")
  asciichat_require_tool(ASCIICHAT_LLVM_OBJDUMP_EXECUTABLE "llvm-objdump")

  # Get LLVM CMake directories for find_package()
  set(LLVM_CMAKEDIR "")
  if(LLVM_CONFIG_EXECUTABLE)
    execute_process(
      COMMAND ${LLVM_CONFIG_EXECUTABLE} --cmakedir
      OUTPUT_VARIABLE LLVM_CMAKEDIR OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
    )
  endif()

  if(LLVM_CMAKEDIR AND EXISTS "${LLVM_CMAKEDIR}")
    message(
      STATUS
        "${BoldGreen}Found LLVM CMake${ColorReset} directory: ${BoldCyan}${LLVM_CMAKEDIR}${ColorReset}"
    )
    list(APPEND CMAKE_PREFIX_PATH "${LLVM_ROOT_PREFIX}")
    list(APPEND CMAKE_PREFIX_PATH "${LLVM_CMAKEDIR}")
    set(CMAKE_PREFIX_PATH "${CMAKE_PREFIX_PATH}" PARENT_SCOPE)
  else()
    # Fallback: add LLVM root and common CMake paths
    list(APPEND CMAKE_PREFIX_PATH "${LLVM_ROOT_PREFIX}")
    if(EXISTS "${LLVM_ROOT_PREFIX}/lib/cmake/llvm")
      list(APPEND CMAKE_PREFIX_PATH "${LLVM_ROOT_PREFIX}/lib/cmake/llvm")
    endif()
    set(CMAKE_PREFIX_PATH "${CMAKE_PREFIX_PATH}" PARENT_SCOPE)
    if(LLVM_CONFIG_EXECUTABLE OR NOT WIN32)
      message(
        WARNING
          "${BoldYellow}Could not determine LLVM CMake directory${ColorReset}, using fallback paths"
      )
    endif()
  endif()

  # Add Clang cmake directory as well
  if(EXISTS "${LLVM_ROOT_PREFIX}/lib/cmake/clang")
    list(APPEND CMAKE_PREFIX_PATH "${LLVM_ROOT_PREFIX}/lib/cmake/clang")
    set(CMAKE_PREFIX_PATH "${CMAKE_PREFIX_PATH}" PARENT_SCOPE)
    message(
      STATUS
        "${BoldGreen}Found Clang CMake${ColorReset} directory: ${BoldCyan}${LLVM_ROOT_PREFIX}/lib/cmake/clang${ColorReset}"
    )
  endif()

  # Export LLVM_ROOT_PREFIX to parent scope for use throughout cmake config
  set(LLVM_ROOT_PREFIX "${LLVM_ROOT_PREFIX}" PARENT_SCOPE)

  # =============================================================================
  # Static libc++ libraries for portable macOS Release builds
  # =============================================================================
  # Homebrew's LLVM doesn't include static libraries. For CI builds, set
  # ASCIICHAT_LIBCXX_STATIC_ROOT to point to official LLVM release binaries.
  # If static libc++ is not available, skip this step and use dynamic linking.
  if(APPLE AND CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT BUILD_SHARED_LIBS)
    if(ASCIICHAT_LIBCXX_STATIC_ROOT)
      set(_libcxx_root "${ASCIICHAT_LIBCXX_STATIC_ROOT}")
    else()
      set(_libcxx_root "${LLVM_ROOT_PREFIX}")
    endif()

    # Check if static libc++ actually exists (Homebrew LLVM doesn't provide it)
    if(EXISTS "${_libcxx_root}/lib/libc++.a")
      set(ASCIICHAT_STATIC_LIBCXX "${_libcxx_root}/lib/libc++.a" PARENT_SCOPE)
      set(ASCIICHAT_STATIC_LIBCXXABI "${_libcxx_root}/lib/libc++abi.a"
          PARENT_SCOPE)
      set(ASCIICHAT_STATIC_LIBUNWIND "${_libcxx_root}/lib/libunwind.a"
          PARENT_SCOPE)
      set(ASCIICHAT_STATIC_LIBCXX_LIBS
          "${_libcxx_root}/lib/libc++.a" "${_libcxx_root}/lib/libc++abi.a"
          "${_libcxx_root}/lib/libunwind.a"
          PARENT_SCOPE)
      message(
        STATUS
          "${BoldGreen}Static libc++${ColorReset} from: ${BoldCyan}${_libcxx_root}/lib${ColorReset}"
      )
    else()
      message(
        STATUS
          "${BoldYellow}Static libc++ not found${ColorReset} at ${_libcxx_root}/lib/libc++.a"
      )
      message(
        STATUS
          "${BoldYellow}Homebrew LLVM detected${ColorReset} - using dynamic libc++ instead (set BUILD_SHARED_LIBS=ON for shared dependencies)"
      )
    endif()
  endif()

  # =============================================================================
  # Set LLVM Tools (ar, ranlib) before project()
  # Must happen here so archive rules use llvm-ar, not system ar
  # =============================================================================
  # ASCIICHAT_LLVM_AR_EXECUTABLE was found by FindPrograms.cmake
  if(WIN32
     AND CMAKE_C_COMPILER MATCHES "clang-cl" AND ASCIICHAT_LLVM_LIB_EXECUTABLE)
    set(CMAKE_AR "${ASCIICHAT_LLVM_LIB_EXECUTABLE}"
        CACHE FILEPATH "Archiver" FORCE)
    set(CMAKE_C_COMPILER_AR "${ASCIICHAT_LLVM_LIB_EXECUTABLE}"
        CACHE FILEPATH "C compiler archiver" FORCE)
    set(CMAKE_CXX_COMPILER_AR "${ASCIICHAT_LLVM_LIB_EXECUTABLE}"
        CACHE FILEPATH "CXX compiler archiver" FORCE)
    message(
      STATUS
        "${BoldGreen}Using${ColorReset} ${BoldBlue}llvm-lib${ColorReset} archiver: ${BoldCyan}${CMAKE_AR}${ColorReset}"
    )
  elseif(ASCIICHAT_LLVM_AR_EXECUTABLE)
    set(CMAKE_AR "${ASCIICHAT_LLVM_AR_EXECUTABLE}"
        CACHE FILEPATH "Archiver" FORCE)
    message(
      STATUS
        "${BoldGreen}Using${ColorReset} ${BoldBlue}llvm-ar${ColorReset} archiver: ${BoldCyan}${CMAKE_AR}${ColorReset}"
    )
  endif()

  if(NOT WIN32 AND ASCIICHAT_LLVM_RANLIB_EXECUTABLE)
    set(CMAKE_RANLIB "${ASCIICHAT_LLVM_RANLIB_EXECUTABLE}"
        CACHE FILEPATH "Ranlib" FORCE)
    message(
      STATUS
        "${BoldGreen}Using${ColorReset} ${BoldBlue}llvm-ranlib${ColorReset} archiver: ${BoldCyan}${CMAKE_RANLIB}${ColorReset}"
    )
  endif()

  # =============================================================================
  # Compiler Detection (before project())
  # Use the LLVM_ROOT_PREFIX determined above
  # =============================================================================
  if(NOT CMAKE_C_COMPILER)
    # Determine clang executable name based on platform
    if(WIN32)
      set(CLANG_EXECUTABLE "${LLVM_ROOT_PREFIX}/bin/clang.exe")
      set(CLANGXX_EXECUTABLE "${LLVM_ROOT_PREFIX}/bin/clang++.exe")
    else()
      set(CLANG_EXECUTABLE "${LLVM_ROOT_PREFIX}/bin/clang")
      set(CLANGXX_EXECUTABLE "${LLVM_ROOT_PREFIX}/bin/clang++")
    endif()

    # Verify clang executables exist
    if(NOT EXISTS "${CLANG_EXECUTABLE}")
      message(
        FATAL_ERROR
          "${BoldRed}Clang not found${ColorReset} at ${CLANG_EXECUTABLE}\n"
          "LLVM root: ${LLVM_ROOT_PREFIX}\n"
          "llvm-config: ${LLVM_CONFIG_EXECUTABLE}")
    endif()

    if(NOT EXISTS "${CLANGXX_EXECUTABLE}")
      message(
        FATAL_ERROR
          "${BoldRed}Clang++ not found${ColorReset} at ${CLANGXX_EXECUTABLE}\n"
          "LLVM root: ${LLVM_ROOT_PREFIX}\n"
          "llvm-config: ${LLVM_CONFIG_EXECUTABLE}")
    endif()

    # Set the compilers
    set(CMAKE_C_COMPILER "${CLANG_EXECUTABLE}"
        CACHE FILEPATH "C compiler" FORCE)
    set(CMAKE_CXX_COMPILER "${CLANGXX_EXECUTABLE}"
        CACHE FILEPATH "CXX compiler" FORCE)
    message(
      STATUS
        "Set ${BoldYellow}C${ColorReset} compiler: ${BoldCyan}${CLANG_EXECUTABLE}${ColorReset}"
    )
    message(
      STATUS
        "Set ${BoldYellow}C++${ColorReset} compiler: ${BoldCyan}${CLANGXX_EXECUTABLE}${ColorReset}"
    )
  else()
    # C compiler is already set, ensure CXX compiler is also set
    if(NOT CMAKE_CXX_COMPILER)
      message(
        STATUS
          "${BoldYellow}C${ColorReset} compiler already set: ${BoldCyan}${CMAKE_C_COMPILER}${ColorReset}"
      )

      # Derive CXX from the selected C compiler without assuming that a
      # version suffix follows clang++ (clang-23 pairs with clang++-23).
      get_filename_component(COMPILER_DIR "${CMAKE_C_COMPILER}" DIRECTORY)
      get_filename_component(COMPILER_NAME "${CMAKE_C_COMPILER}" NAME)
      if(COMPILER_NAME MATCHES "^clang(-[0-9]+)?$")
        set(CLANGXX_NAMES "clang++${CMAKE_MATCH_1}" clang++)
      elseif(COMPILER_NAME MATCHES "^clang\\.exe$")
        set(CLANGXX_NAMES clang++.exe clang++)
      else()
        set(CLANGXX_NAMES clang++ clang++.exe)
      endif()
      find_program(
        CLANGXX_EXECUTABLE
        NAMES ${CLANGXX_NAMES}
        HINTS "${COMPILER_DIR}" NO_DEFAULT_PATH)
      if(NOT CLANGXX_EXECUTABLE)
        find_program(CLANGXX_EXECUTABLE NAMES ${CLANGXX_NAMES})
      endif()

      if(CLANGXX_EXECUTABLE AND EXISTS "${CLANGXX_EXECUTABLE}")
        set(CMAKE_CXX_COMPILER "${CLANGXX_EXECUTABLE}"
            CACHE FILEPATH "CXX compiler" FORCE)
        message(
          STATUS
            "Auto-detected ${BoldYellow}C++${ColorReset} compiler: ${BoldCyan}${CLANGXX_EXECUTABLE}${ColorReset}"
        )
      else()
        message(
          FATAL_ERROR
            "Could not find clang++ compiler. Please install LLVM/Clang.")
      endif()
    endif()
  endif()
endfunction()

# =============================================================================
# Part 2: Post-project() Configuration (Library Paths)
# =============================================================================
# This section must run after project() to configure linking
# =============================================================================

function(configure_clang_post_project)
  # Keep Clang's unwinder selection tied to the LLVM installation selected
  # above. Do not silently pick an unrelated library from the host search
  # path when the compiler is Clang.
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND UNIX AND NOT APPLE)
    find_library(
      ASCIICHAT_LLVM_LIBUNWIND
      NAMES unwind
      PATHS "${LLVM_ROOT_PREFIX}/lib" NO_DEFAULT_PATH)
    if(ASCIICHAT_LLVM_LIBUNWIND)
      set(ASCIICHAT_LLVM_LIBUNWIND "${ASCIICHAT_LLVM_LIBUNWIND}" PARENT_SCOPE)
      message(
        STATUS
          "${BoldGreen}Using LLVM libunwind${ColorReset}: ${BoldCyan}${ASCIICHAT_LLVM_LIBUNWIND}${ColorReset}"
      )
    endif()
  endif()

  if(NOT APPLE)
    return()
  endif()

  # Determine LLVM_ROOT_PREFIX from CMAKE_C_COMPILER or from LLVM_ROOT_PREFIX
  # cache
  set(LLVM_ROOT_PREFIX "")
  if(CMAKE_C_COMPILER)
    get_filename_component(COMPILER_DIR "${CMAKE_C_COMPILER}" DIRECTORY)
    get_filename_component(LLVM_ROOT_PREFIX "${COMPILER_DIR}" DIRECTORY)
  endif()

  if(NOT LLVM_ROOT_PREFIX OR NOT EXISTS "${LLVM_ROOT_PREFIX}/bin/clang")
    message(
      WARNING
        "Could not determine LLVM root directory from compiler path: ${CMAKE_C_COMPILER}"
    )
    return()
  endif()

  # Determine LLVM source name for display purposes only
  # (all sources are detected via LLVM_ROOT_PREFIX from llvm-config)
  set(LLVM_SOURCE_NAME "LLVM")
  if(HOMEBREW_PREFIX
     AND LLVM_ROOT_PREFIX MATCHES "${HOMEBREW_PREFIX}/(opt|Cellar)/llvm")
    set(LLVM_SOURCE_NAME "Homebrew LLVM")
  elseif(LLVM_ROOT_PREFIX MATCHES "/usr/local$")
    set(LLVM_SOURCE_NAME "git-built LLVM")
  endif()

  # Configure resource directory
  # First, get the CORRECT clang major version for our installed clang
  execute_process(
    COMMAND "${LLVM_ROOT_PREFIX}/bin/clang" --version
    OUTPUT_VARIABLE CLANG_VERSION_OUTPUT OUTPUT_STRIP_TRAILING_WHITESPACE)
  string(REGEX MATCH "clang version ([0-9]+)\\.([0-9]+)" CLANG_VERSION_MATCH
         "${CLANG_VERSION_OUTPUT}")
  set(CLANG_MAJOR_VERSION "${CMAKE_MATCH_1}")
  set(CLANG_RESOURCE_DIR "${LLVM_ROOT_PREFIX}/lib/clang/${CLANG_MAJOR_VERSION}")

  # Verify it exists, fallback to -print-resource-dir if not
  if(NOT EXISTS "${CLANG_RESOURCE_DIR}/include")
    execute_process(
      COMMAND "${LLVM_ROOT_PREFIX}/bin/clang" -print-resource-dir
      OUTPUT_VARIABLE
        CLANG_RESOURCE_DIR OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  endif()

  if(EXISTS "${CLANG_RESOURCE_DIR}/include")
    message(
      STATUS
        "${BoldGreen}Found${ColorReset} ${BoldBlue}Clang${ColorReset} resource directory: ${CLANG_RESOURCE_DIR}"
    )
    # Set -resource-dir so clang uses the correct built-in headers.
    # Self-contained compilers (Homebrew, git-built) find system headers
    # via their own driver — no -isysroot needed.
    string(APPEND CMAKE_C_FLAGS " -resource-dir ${CLANG_RESOURCE_DIR}")
    string(APPEND CMAKE_CXX_FLAGS " -resource-dir ${CLANG_RESOURCE_DIR}")
    string(APPEND CMAKE_OBJC_FLAGS " -resource-dir ${CLANG_RESOURCE_DIR}")
    if(LLVM_SOURCE_NAME STREQUAL "Homebrew LLVM")
      string(APPEND CMAKE_C_FLAGS " --no-default-config")
      string(APPEND CMAKE_CXX_FLAGS " --no-default-config")
      string(APPEND CMAKE_OBJC_FLAGS " --no-default-config")
      if(ASCIICHAT_MACOS_SDK_FOR_TOOLS)
        string(APPEND CMAKE_C_FLAGS
               " -isysroot ${ASCIICHAT_MACOS_SDK_FOR_TOOLS}")
        string(APPEND CMAKE_CXX_FLAGS
               " -isysroot ${ASCIICHAT_MACOS_SDK_FOR_TOOLS}")
        string(APPEND CMAKE_OBJC_FLAGS
               " -isysroot ${ASCIICHAT_MACOS_SDK_FOR_TOOLS}")
      endif()
    endif()
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS}" PARENT_SCOPE)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}" PARENT_SCOPE)
    set(CMAKE_OBJC_FLAGS "${CMAKE_OBJC_FLAGS}" PARENT_SCOPE)
  else()
    message(
      WARNING
        "${BoldYellow}Could not find Clang resource directory${ColorReset} at: ${CLANG_RESOURCE_DIR}"
    )
  endif()

  # macOS SDK handling:
  # - Self-contained LLVM (Homebrew, git-built): clang finds headers
  # automatically, don't use -isysroot
  # - System clang: needs Apple's SDK path to find system headers
  # Save SDK path BEFORE clearing CMAKE_OSX_SYSROOT, so compilation database
  # generation can use it
  include(${CMAKE_SOURCE_DIR}/cmake/utils/DetectMacOSSDK.cmake)
  asciichat_detect_macos_sdk(_macos_sdk_for_tools)

  if(_macos_sdk_for_tools)
    set(ASCIICHAT_MACOS_SDK_FOR_TOOLS "${_macos_sdk_for_tools}"
        CACHE INTERNAL "Saved macOS SDK path for tools (defer, panic, etc.)")
  endif()

  # For self-contained LLVM (Homebrew, git-built), clear CMAKE_OSX_SYSROOT.
  # CMake's project() auto-sets it via xcrun, but these compilers find system
  # headers on their own. The extra -isysroot breaks include ordering.
  if(
    NOT PLATFORM_IOS AND
    (LLVM_SOURCE_NAME MATCHES "Homebrew"
          OR LLVM_SOURCE_NAME MATCHES "git-built"))
    if(CMAKE_OSX_SYSROOT)
      message(
        STATUS
          "${BoldGreen}Clearing${ColorReset} ${BoldBlue}CMAKE_OSX_SYSROOT${ColorReset} for self-contained ${LLVM_SOURCE_NAME} (was: ${CMAKE_OSX_SYSROOT})"
      )
      unset(CMAKE_OSX_SYSROOT CACHE)
      set(CMAKE_OSX_SYSROOT "" PARENT_SCOPE)
    endif()
  endif()

  # Add library paths and linking for the detected LLVM installation
  # (determined via LLVM_ROOT_PREFIX from llvm-config)
  # Release executables must not retain a dependency on Homebrew's LLVM runtime.
  # On Linux with musl, this is handled separately in Musl.cmake.
  set(_need_llvm_libs FALSE)
  if(PLATFORM_IOS)
    # Never link macOS Homebrew libc++/libunwind into iOS Simulator/Device
    # binaries
    set(_need_llvm_libs FALSE)
  elseif(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
    set(_need_llvm_libs TRUE)
  elseif(APPLE AND BUILD_SHARED_LIBS)
    # macOS Release with shared libraries: need LLVM library paths for dynamic
    # linking
    set(_need_llvm_libs TRUE)
    message(
      STATUS
        "${BoldGreen}Including${ColorReset} LLVM library paths for macOS Release with shared libraries (LLVM libc++ for ABI compatibility)"
    )
  elseif(APPLE AND NOT BUILD_SHARED_LIBS)
    # macOS Release without shared dependencies uses the platform runtimes.
    set(_need_llvm_libs FALSE)
    message(
      STATUS
        "${BoldYellow}Skipping${ColorReset} Homebrew LLVM runtime paths for static macOS Release build"
    )
  elseif(APPLE)
    set(_need_llvm_libs TRUE)
    message(
      STATUS
        "${BoldGreen}Including${ColorReset} LLVM library paths for macOS Release build (static libc++ unavailable)"
    )
  elseif(BUILD_SHARED_LIBS)
    set(_need_llvm_libs TRUE)
    message(
      STATUS
        "${BoldGreen}Including${ColorReset} LLVM library paths for Release with shared libraries (Homebrew libc++ for ABI compatibility)"
    )
  endif()

  if(_need_llvm_libs)
    set(DETECTED_LLVM_LINK_FLAGS "")

    # Check library layout: Homebrew uses subdirectories, git-built and others
    # use flat lib/
    if(EXISTS "${LLVM_ROOT_PREFIX}/lib/unwind"
       AND EXISTS "${LLVM_ROOT_PREFIX}/lib/c++")
      # Homebrew layout: lib/unwind/ and lib/c++/
      set(DETECTED_LLVM_LINK_DIRS
          "-L${LLVM_ROOT_PREFIX}/lib/unwind -L${LLVM_ROOT_PREFIX}/lib/c++")
      message(
        STATUS
          "${BoldGreen}Detected${ColorReset} Homebrew library layout (lib/unwind + lib/c++)"
      )
    elseif(EXISTS "${LLVM_ROOT_PREFIX}/lib/libunwind.a"
           OR EXISTS "${LLVM_ROOT_PREFIX}/lib/libunwind.dylib")
      # Git-built or other layout: lib/ (flat)
      set(DETECTED_LLVM_LINK_DIRS "-L${LLVM_ROOT_PREFIX}/lib")
      message(
        STATUS "${BoldGreen}Detected${ColorReset} flat library layout (lib/)")
    else()
      message(
        WARNING
          "Could not detect LLVM library layout, defaulting to ${LLVM_ROOT_PREFIX}/lib"
      )
      set(DETECTED_LLVM_LINK_DIRS "-L${LLVM_ROOT_PREFIX}/lib")
    endif()

    set(DETECTED_LLVM_LINK_FLAGS "${DETECTED_LLVM_LINK_DIRS} -lunwind")

    if(DETECTED_LLVM_LINK_FLAGS
       AND (NOT DEFINED ENV{LDFLAGS} OR NOT "$ENV{LDFLAGS}" MATCHES "-L.*llvm"))
      if(NOT CMAKE_EXE_LINKER_FLAGS MATCHES "-lunwind")
        # Add to executable linker flags for console apps and shared library
        # consumers
        set(CMAKE_EXE_LINKER_FLAGS
            "${CMAKE_EXE_LINKER_FLAGS} ${DETECTED_LLVM_LINK_FLAGS}"
            CACHE STRING "Linker flags" FORCE)
        # Add only directory flags to shared library, not -lunwind (to avoid
        # duplicate linker warnings)
        # The executable linking against the shared library will provide
        # -lunwind
        if(NOT CMAKE_SHARED_LINKER_FLAGS MATCHES "-L.*llvm")
          set(CMAKE_SHARED_LINKER_FLAGS
              "${CMAKE_SHARED_LINKER_FLAGS} ${DETECTED_LLVM_LINK_DIRS}"
              CACHE STRING "Shared linker flags" FORCE)
        endif()
        message(
          STATUS
            "${BoldGreen}Added${ColorReset} ${BoldBlue}${LLVM_SOURCE_NAME}${ColorReset} library paths and -lunwind"
        )
      else()
        message(
          STATUS
            "${BoldYellow}${LLVM_SOURCE_NAME}${ColorReset} library paths and -lunwind already present in linker flags"
        )
      endif()
    else()
      message(
        STATUS
          "${BoldBlue}${LLVM_SOURCE_NAME}${ColorReset} library paths ${BoldGreen}already present${ColorReset} in LDFLAGS environment variable"
      )
    endif()
  else()
    message(
      STATUS
        "${BoldYellow}Skipping${ColorReset} LLVM library paths for Release build (using system libc++/libunwind)"
    )
  endif()

  # Add LLVM library paths to rpath for Debug/Dev builds or shared-library
  # builds (for dynamic linking)
  if(_need_llvm_libs)
    set(LLVM_RPATH_UNWIND "")
    set(LLVM_RPATH_CXX "")

    if(EXISTS "${LLVM_ROOT_PREFIX}/lib/unwind"
       AND EXISTS "${LLVM_ROOT_PREFIX}/lib/c++")
      set(LLVM_RPATH_UNWIND "${LLVM_ROOT_PREFIX}/lib/unwind")
      set(LLVM_RPATH_CXX "${LLVM_ROOT_PREFIX}/lib/c++")
    elseif(EXISTS "${LLVM_ROOT_PREFIX}/lib/libunwind.dylib")
      set(LLVM_RPATH_UNWIND "${LLVM_ROOT_PREFIX}/lib")
      set(LLVM_RPATH_CXX "${LLVM_ROOT_PREFIX}/lib")
    endif()

    set(_asciichat_existing_rpath_flags
        "${CMAKE_EXE_LINKER_FLAGS} ${CMAKE_SHARED_LINKER_FLAGS} $ENV{LDFLAGS}")

    if(LLVM_RPATH_UNWIND)
      string(FIND "${_asciichat_existing_rpath_flags}"
             "-rpath,${LLVM_RPATH_UNWIND}" _unwind_rpath_comma)
      string(FIND "${_asciichat_existing_rpath_flags}"
             "-rpath ${LLVM_RPATH_UNWIND}" _unwind_rpath_space)
      if(_unwind_rpath_comma EQUAL -1 AND _unwind_rpath_space EQUAL -1)
        if(NOT "${LLVM_RPATH_UNWIND}" IN_LIST CMAKE_BUILD_RPATH)
          list(APPEND CMAKE_BUILD_RPATH "${LLVM_RPATH_UNWIND}")
          set(CMAKE_BUILD_RPATH "${CMAKE_BUILD_RPATH}"
              CACHE INTERNAL "Build RPATH" FORCE)
          message(
            STATUS
              "${BoldGreen}Added${ColorReset} ${BoldBlue}LLVM unwind${ColorReset} to build rpath: ${BoldCyan}${LLVM_RPATH_UNWIND}${ColorReset}"
          )
        endif()
      elseif("${LLVM_RPATH_UNWIND}" IN_LIST CMAKE_BUILD_RPATH)
        # Avoid duplicate LC_RPATH entries under ld64.mold when LDFLAGS already
        # supplies this rpath (macOS dyld aborts on duplicate LC_RPATH).
        list(REMOVE_ITEM CMAKE_BUILD_RPATH "${LLVM_RPATH_UNWIND}")
        set(CMAKE_BUILD_RPATH "${CMAKE_BUILD_RPATH}"
            CACHE INTERNAL "Build RPATH" FORCE)
      endif()
    endif()

    if(LLVM_RPATH_CXX AND NOT LLVM_RPATH_CXX STREQUAL LLVM_RPATH_UNWIND)
      string(FIND "${_asciichat_existing_rpath_flags}"
             "-rpath,${LLVM_RPATH_CXX}" _cxx_rpath_comma)
      string(FIND "${_asciichat_existing_rpath_flags}"
             "-rpath ${LLVM_RPATH_CXX}" _cxx_rpath_space)
      if(_cxx_rpath_comma EQUAL -1 AND _cxx_rpath_space EQUAL -1)
        if(NOT "${LLVM_RPATH_CXX}" IN_LIST CMAKE_BUILD_RPATH)
          list(APPEND CMAKE_BUILD_RPATH "${LLVM_RPATH_CXX}")
          set(CMAKE_BUILD_RPATH "${CMAKE_BUILD_RPATH}"
              CACHE INTERNAL "Build RPATH" FORCE)
          message(
            STATUS
              "${BoldGreen}Added${ColorReset} ${BoldBlue}LLVM c++${ColorReset} to build rpath: ${BoldCyan}${LLVM_RPATH_CXX}${ColorReset}"
          )
        endif()
      elseif("${LLVM_RPATH_CXX}" IN_LIST CMAKE_BUILD_RPATH)
        list(REMOVE_ITEM CMAKE_BUILD_RPATH "${LLVM_RPATH_CXX}")
        set(CMAKE_BUILD_RPATH "${CMAKE_BUILD_RPATH}"
            CACHE INTERNAL "Build RPATH" FORCE)
      endif()
    endif()
    unset(_asciichat_existing_rpath_flags)
  endif()

  message(
    STATUS
      "${BoldGreen}Applied${ColorReset} ${BoldBlue}${LLVM_SOURCE_NAME}${ColorReset} toolchain flags:"
  )
  message(STATUS "  Include: -resource-dir ${CLANG_RESOURCE_DIR}")
  if(HOMEBREW_LLVM_LINK_FLAGS
     AND (NOT DEFINED ENV{LDFLAGS} OR NOT "$ENV{LDFLAGS}" MATCHES "-L.*llvm"))
    message(
      STATUS "  Link: ${BoldCyan}${HOMEBREW_LLVM_LINK_FLAGS}${ColorReset}")
  else()
    message(
      STATUS
        "  Link: from ${BoldCyan}LDFLAGS${ColorReset}=${BoldYellow}$ENV{LDFLAGS}${ColorReset} environment variable"
    )
  endif()
endfunction()

# =============================================================================
# Helper Function: Find LLVM Tools (llvm-ar, llvm-ranlib)
# =============================================================================
# This function finds llvm-ar and llvm-ranlib using llvm-config or common paths.
# Can be called from any module that needs LLVM tools.
#
# Outputs:
#   - CMAKE_AR set to llvm-ar if found
#   - CMAKE_RANLIB set to llvm-ranlib if found
# =============================================================================

function(find_llvm_tools)
  # Use centralized LLVM tools from FindPrograms.cmake
  # These were already found during early initialization
  #
  # NOTE: CMAKE_AR and CMAKE_RANLIB are auto-detected by CMake during project(),
  # and cache entries are created. We must set them WITHOUT the CACHE keyword to
  # override the cached values, then update the cache variables manually.

  if(WIN32
     AND CMAKE_C_COMPILER MATCHES "clang-cl" AND ASCIICHAT_LLVM_LIB_EXECUTABLE)
    # clang-cl uses MSVC archive syntax; llvm-ar is GNU-style and rejects
    # the /out and /machine flags emitted by CMake's MSVC platform rules.
    set(CMAKE_AR "${ASCIICHAT_LLVM_LIB_EXECUTABLE}")
    set(CMAKE_AR "${ASCIICHAT_LLVM_LIB_EXECUTABLE}"
        CACHE FILEPATH "Archiver" FORCE)
    set(CMAKE_C_COMPILER_AR "${ASCIICHAT_LLVM_LIB_EXECUTABLE}"
        CACHE FILEPATH "C compiler archiver" FORCE)
    set(CMAKE_CXX_COMPILER_AR "${ASCIICHAT_LLVM_LIB_EXECUTABLE}"
        CACHE FILEPATH "CXX compiler archiver" FORCE)
    message(
      STATUS
        "${BoldGreen}Using${ColorReset} ${BoldBlue}llvm-lib${ColorReset} archiver: ${BoldCyan}${CMAKE_AR}${ColorReset}"
    )
  elseif(ASCIICHAT_LLVM_AR_EXECUTABLE)
    # Set CMAKE_AR both as regular variable AND update cache
    set(CMAKE_AR "${ASCIICHAT_LLVM_AR_EXECUTABLE}")
    set(CMAKE_AR "${ASCIICHAT_LLVM_AR_EXECUTABLE}"
        CACHE FILEPATH "Archiver" FORCE)
    message(
      STATUS
        "${BoldGreen}Using${ColorReset} ${BoldBlue}llvm-ar${ColorReset} archiver: ${BoldCyan}${CMAKE_AR}${ColorReset}"
    )
  endif()

  if(NOT WIN32 AND ASCIICHAT_LLVM_RANLIB_EXECUTABLE)
    # Set CMAKE_RANLIB both as regular variable AND update cache
    set(CMAKE_RANLIB "${ASCIICHAT_LLVM_RANLIB_EXECUTABLE}")
    set(CMAKE_RANLIB "${ASCIICHAT_LLVM_RANLIB_EXECUTABLE}"
        CACHE FILEPATH "Ranlib" FORCE)
    message(
      STATUS
        "${BoldGreen}Using${ColorReset} ${BoldBlue}llvm-ranlib${ColorReset} archiver: ${BoldCyan}${CMAKE_RANLIB}${ColorReset}"
    )
  endif()
endfunction()

# =============================================================================
# Helper Function: Fix LLVM Ranlib Not Being Called Automatically
# =============================================================================
# This function fixes LLVM ranlib not being called automatically (must be after
# project()).
# This prevents "archive has no index" link errors.
#
# Prerequisites:
#   - Must run after project()
# =============================================================================

function(fix_clang_ranlib)
  if(WIN32
     AND CMAKE_C_COMPILER MATCHES "clang-cl" AND ASCIICHAT_LLVM_LIB_EXECUTABLE)
    # llvm-lib creates the COFF archive and index in one invocation.
    set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> /nologo /out:<TARGET> <OBJECTS>")
    set(CMAKE_C_ARCHIVE_APPEND "<CMAKE_AR> /nologo /out:<TARGET> <OBJECTS>")
    set(CMAKE_C_ARCHIVE_FINISH "")
    set(CMAKE_CXX_ARCHIVE_CREATE "<CMAKE_AR> /nologo /out:<TARGET> <OBJECTS>")
    set(CMAKE_CXX_ARCHIVE_APPEND "<CMAKE_AR> /nologo /out:<TARGET> <OBJECTS>")
    set(CMAKE_CXX_ARCHIVE_FINISH "")
  elseif(CMAKE_RANLIB)
    set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> qc <TARGET> <LINK_FLAGS> <OBJECTS>")
    set(CMAKE_C_ARCHIVE_APPEND "<CMAKE_AR> q <TARGET> <LINK_FLAGS> <OBJECTS>")
    set(CMAKE_C_ARCHIVE_FINISH "<CMAKE_RANLIB> <TARGET>")
    set(CMAKE_CXX_ARCHIVE_CREATE "<CMAKE_AR> qc <TARGET> <LINK_FLAGS> <OBJECTS>"
    )
    set(CMAKE_CXX_ARCHIVE_APPEND "<CMAKE_AR> q <TARGET> <LINK_FLAGS> <OBJECTS>")
    set(CMAKE_CXX_ARCHIVE_FINISH "<CMAKE_RANLIB> <TARGET>")
  endif()
endfunction()
