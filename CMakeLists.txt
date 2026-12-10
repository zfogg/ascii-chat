cmake_minimum_required(VERSION 3.30)
cmake_policy(SET CMP0131 NEW)

# The project has intentionally forced cache assignments for platform and
# dependency setup. Keep those assignments from making every Ninja build
# re-run CMake; reconfigure explicitly with the selected preset.
set(CMAKE_SUPPRESS_REGENERATION ON)

if(POLICY CMP0174)
  cmake_policy(SET CMP0174 NEW)
endif()

# =============================================================================
# CMake Build Types
# =============================================================================
include(${CMAKE_SOURCE_DIR}/cmake/compilers/ProjectSettings.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/init/BuildTypes.cmake)
# INFO: CMAKE_BUILD_TYPE is now configured.

# =============================================================================
# Dependency Cache (must come early in the configuration process)
# =============================================================================
# Platform roots, configuration directories, and FetchContent share one owner.
include(${CMAKE_SOURCE_DIR}/cmake/init/DependencyCache.cmake)

# Web-specific build-type cache directory for WASM/Emscripten builds
# Keeps web dependencies separate from native build dependencies
if(NOT DEFINED WEB_DEPS_CACHE_DIR OR WEB_DEPS_CACHE_DIR STREQUAL "")
  set(WEB_DEPS_CACHE_DIR "${ASCIICHAT_DEPS_CACHE_ROOT}/wasm/${CMAKE_BUILD_TYPE}"
      CACHE PATH "WASM dependency cache for current build type" FORCE)
endif()

# Keep FetchContent population stamps with the build type's sources.
if(
  NOT
  DEFINED
  WEB_FETCHCONTENT_BASE_DIR
  OR
  WEB_FETCHCONTENT_BASE_DIR
  STREQUAL
  ""
  OR
  WEB_FETCHCONTENT_BASE_DIR
  STREQUAL
  "${ASCIICHAT_DEPS_CACHE_ROOT}/wasm/src")
  set(WEB_FETCHCONTENT_BASE_DIR "${WEB_DEPS_CACHE_DIR}/fetchcontent"
      CACHE PATH "WASM FetchContent population cache" FORCE)
endif()

# Validate paths are not empty (which would create directories at root /)
if(
  NOT
  ASCIICHAT_DEPS_CACHE_ROOT
  OR
  ASCIICHAT_DEPS_CACHE_ROOT
  STREQUAL
  ""
  OR
  ASCIICHAT_DEPS_CACHE_ROOT
  STREQUAL
  "/")
  message(
    FATAL_ERROR
      "ASCIICHAT_DEPS_CACHE_ROOT is invalid: '${ASCIICHAT_DEPS_CACHE_ROOT}'\n"
      "CMAKE_SOURCE_DIR: '${CMAKE_SOURCE_DIR}'\n"
      "This should not happen - please report this bug.")
endif()
if(
  NOT
  ASCIICHAT_DEPS_CACHE_DIR
  OR
  ASCIICHAT_DEPS_CACHE_DIR
  STREQUAL
  ""
  OR
  ASCIICHAT_DEPS_CACHE_DIR
  MATCHES
  "^/$"
  OR
  ASCIICHAT_DEPS_CACHE_DIR
  MATCHES
  "^/[^/]+$")
  message(
    FATAL_ERROR
      "ASCIICHAT_DEPS_CACHE_DIR is invalid: '${ASCIICHAT_DEPS_CACHE_DIR}'\n"
      "ASCIICHAT_DEPS_CACHE_ROOT: '${ASCIICHAT_DEPS_CACHE_ROOT}'\n"
      "CMAKE_BUILD_TYPE: '${CMAKE_BUILD_TYPE}'\n"
      "This should not happen - please report this bug.")
endif()

# Note: ASCIICHAT_DEPS_CACHE_MUSL is set in Musl.cmake's
# configure_musl_post_project()
# after USE_MUSL is properly defined. Don't set it here as USE_MUSL isn't
# defined yet.

# Print dependency cache message (after Init.cmake defines colors)
message(
  STATUS
    "Using dependency cache: ${BoldCyan}${ASCIICHAT_DEPS_CACHE_DIR}${ColorReset}"
)

# =============================================================================
# Initialization
# =============================================================================
if(NOT ASCIICHAT_FORMAT_ONLY)
  include("${CMAKE_SOURCE_DIR}/cmake/init/SubmoduleCheck.cmake")
  include("${CMAKE_SOURCE_DIR}/deps/raplace/cmake/Raplace.cmake")
  set(ASCIICHAT_RAPLACE_EXECUTABLE ""
      CACHE FILEPATH "Path to a prebuilt host Raplace executable")
  if(ASCIICHAT_RAPLACE_EXECUTABLE)
    set(RAPLACE_EXECUTABLE "${ASCIICHAT_RAPLACE_EXECUTABLE}")
  endif()
  if(ASCIICHAT_CARGO_EXECUTABLE AND NOT RAPLACE_CARGO_EXECUTABLE)
    set(RAPLACE_CARGO_EXECUTABLE "${ASCIICHAT_CARGO_EXECUTABLE}")
  endif()
  set(_raplace_verify)
  if(ASCIICHAT_RAPLACE_VERIFY_CONTENT OR DEFINED ENV{CI})
    set(_raplace_verify VERIFY_CONTENT)
  endif()
  raplace_configure_templates(
    ascii-chat-template
    SOURCE_DIR
    "${CMAKE_SOURCE_DIR}"
    PACKAGE_DIR
    "${CMAKE_SOURCE_DIR}/deps/raplace"
    OUTPUT_VARIABLE
    ASCIICHAT_OPTION_OUTPUT
    EXECUTABLE_VARIABLE
    ASCIICHAT_RAPLACE_HOST
    INCLUDE_OUTPUT_DIR
    CONFIG_TYPES
    project
    ${_raplace_verify})
  include("${ASCIICHAT_OPTION_OUTPUT}/service.cmake")
  include("${ASCIICHAT_OPTION_OUTPUT}/brand.cmake")
endif()
include(${CMAKE_SOURCE_DIR}/cmake/ProjectConstants.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/init/Init.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/init/Options.cmake)

if(ASCIICHAT_FORMAT_ONLY)
  set(CMAKE_PROJECT_NAME ascii-chat-format
      CACHE INTERNAL "Format-only project name")
  include(${CMAKE_SOURCE_DIR}/cmake/tools/CustomTargets.cmake)
  return()
endif()

include(${CMAKE_SOURCE_DIR}/cmake/install/Version.cmake)
version_detect() # Sets PROJECT_VERSION_FROM_GIT and PROJECT_VERSION_DATE
library_version_detect() # Sets ASCIICHAT_LIB_VERSION (library version from
                         # lib/v* tags)
include(${CMAKE_SOURCE_DIR}/cmake/init/BuildConfiguration.cmake)

# =============================================================================
# Pre project() Configuration
# =============================================================================
# Enable experimental SPDX_LICENSE support in project() command (CMake 4.2+)
# This UUID is defined by CMake to gate experimental features - it must match
# exactly.
# See: https://github.com/Kitware/CMake/blob/master/Help/dev/experimental.rst
# If CMake changes the UUID in a future version, update this value accordingly.
# set(CMAKE_EXPERIMENTAL_EXPORT_PACKAGE_INFO
# "b80be207-778e-46ba-8080-b23bba22639e")

include(${CMAKE_SOURCE_DIR}/cmake/platform/Musl.cmake)
configure_musl_pre_project("${CMAKE_BUILD_TYPE}")

# =============================================================================
# iOS Platform Configuration (must come before project())
# =============================================================================
include(${CMAKE_SOURCE_DIR}/cmake/platform/iOS.cmake)

configure_selected_compiler_pre_project()

# Enable C++ for project dependencies and source instrumentation
if(APPLE)
  set(PROJECT_LANGUAGES C CXX OBJC)
else()
  set(PROJECT_LANGUAGES C CXX)
endif()

# =============================================================================
# Project Declaration
# =============================================================================
#SPDX_LICENSE "${PROJECT_LICENSE_SPDX}"
project(
  ${PROJECT_NAME_FULL}
  VERSION ${PROJECT_VERSION_FROM_GIT}
  DESCRIPTION "${PROJECT_DESCRIPTION_ONELINE}"
  HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}"
  LANGUAGES ${PROJECT_LANGUAGES})

# Import the shared cache-launcher implementation after project() and before
# any project or dependency targets are created.
include(${CMAKE_SOURCE_DIR}/deps/cmake-utils/CacheLauncher.cmake)

# Configure the shared compiler cache launcher after project() has enabled the
# languages, before any project or dependency targets are created.
cmake_utils_configure_cache_launcher()
include(${CMAKE_SOURCE_DIR}/cmake/compilers/Sccache.cmake)
configure_worktree_sccache()

# This codebase has no C++ module units. Avoid scheduling module dependency
# scans for ordinary C++ sources, which fail on the Windows Clang toolchain.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# =============================================================================
# Post-project() Config (code that must be run after project())
# =============================================================================

# Find Threads early - required for abseil and other dependencies
# On macOS, explicitly set pthread flag to help FindThreads module
# On Windows with Clang: prevent FindThreads from detecting pthreads-win32
# (vcpkg)
# and adding -lpthreads. Windows uses native Win32 threads, no extra lib needed.
if(WIN32)
  set(CMAKE_THREAD_LIBS_INIT "" CACHE STRING "")
  set(CMAKE_HAVE_THREADS_LIBRARY 1 CACHE BOOL "")
  set(CMAKE_USE_WIN32_THREADS_INIT 1 CACHE BOOL "")
  set(CMAKE_USE_PTHREADS_INIT 0 CACHE BOOL "")
  if(NOT TARGET Threads::Threads)
    add_library(Threads::Threads INTERFACE IMPORTED)
  endif()
else()
  find_package(Threads REQUIRED)
endif()

# Musl release build optimization adjustment
# Use -O2 instead of -O3 for musl release builds to avoid TPOFF32 relocation
# errors
# The -O2 flag will override the default -O3 from CMAKE_C_FLAGS_RELEASE
if(
  USE_MUSL AND
  (CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
)
  string(REPLACE "-O3" "-O2" CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE}")
  string(REPLACE "-O3" "-O2" CMAKE_CXX_FLAGS_RELEASE
         "${CMAKE_CXX_FLAGS_RELEASE}")
  message(
    STATUS
      "Musl release build: using -O2 optimization instead of -O3 to avoid TPOFF32 relocations"
  )
endif()

# Interprocedural optimization (LTO) support detection
# MUST be after project() when languages are enabled
message(STATUS "DEBUG IPO setup: USE_MUSL=${USE_MUSL}")
include(CheckIPOSupported)
set(ASCIICHAT_ENABLE_IPO FALSE
    CACHE
      INTERNAL "IPO is enabled only for supported project configurations" FORCE)
if(CMAKE_BUILD_TYPE STREQUAL "Release"
   OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
  # Musl builds disable LTO to prevent TPOFF32 relocations. macOS also
  # needs a working LLD linker for ThinLTO.
  if(NOT USE_MUSL AND NOT (APPLE AND NOT EXISTS "${ASCIICHAT_LLD_EXECUTABLE}"))
    check_ipo_supported(RESULT IPO_SUPPORTED OUTPUT IPO_ERROR)
    if(IPO_SUPPORTED)
      set(ASCIICHAT_ENABLE_IPO TRUE
          CACHE INTERNAL "Enable IPO for release builds" FORCE)
      message(
        STATUS
          "Interprocedural optimization ${BoldGreen}enabled${ColorReset} for ${CMAKE_BUILD_TYPE} builds"
      )
    else()
      message(
        STATUS
          "Interprocedural optimization ${BoldYellow}disabled${ColorReset}: ${IPO_ERROR}"
      )
    endif()
  else()
    set(ASCIICHAT_ENABLE_IPO FALSE
        CACHE INTERNAL "Disable IPO when its linker is unavailable" FORCE)
  endif()
endif()

include(${CMAKE_SOURCE_DIR}/cmake/init/PlatformDetection.cmake)
version_setup_targets()

# =============================================================================
# Install Prefix Configuration (must come after project() call)
# =============================================================================
# Default install prefix is /usr/local (CMake default)
# Homebrew formulas will override this with their own prefix during installation
# (e.g., /opt/homebrew for ARM Mac, /usr/local for Intel Mac)
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  message(
    STATUS
      "Install prefix: ${BoldCyan}${CMAKE_INSTALL_PREFIX}${ColorReset} (default)"
  )
endif()

# =============================================================================
# Generate paths.h with baked-in install prefix
# =============================================================================
configure_file(
  "${CMAKE_SOURCE_DIR}/include/ascii-chat/paths.h.in"
  "${CMAKE_BINARY_DIR}/generated/paths.h"
  @ONLY)
message(
  STATUS
    "Generated paths.h with ASCIICHAT_INSTALL_PREFIX=${BoldYellow}${CMAKE_INSTALL_PREFIX}${ColorReset}"
)

include(${PROJECT_SOURCE_DIR}/cmake/utils/SourceRoot.cmake)
asciichat_configure_source_root("${PROJECT_SOURCE_DIR}" "${PROJECT_BINARY_DIR}")

if(ASCIICHAT_FORMAT_ONLY)
  include(${CMAKE_SOURCE_DIR}/cmake/tools/CustomTargets.cmake)
  return()
endif()

# Only Ninja generator is supported - enforce this requirement
#if(NOT CMAKE_GENERATOR MATCHES "Ninja")
#    message(FATAL_ERROR
# "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n"
#        "  ❌ Non-ninja Generator: ${CMAKE_GENERATOR}\n"
# "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n"
#        "  This project only supports the Ninja build system.\n"
#        "  All other build systems are unsupported and untested.\n"
# "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n"
#    )
#endif()

# =============================================================================
# Compiler config
# =============================================================================
include(${CMAKE_SOURCE_DIR}/cmake/compilers/Detection.cmake)
if(ASCIICHAT_WORKTREE_SCCACHE
   AND NOT CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
  configure_source_path_flags()
endif()
configure_base_compiler_flags()
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
  configure_clang_post_project()
  fix_clang_ranlib()
elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
  configure_gcc_post_project()
elseif(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
  configure_msvc_post_project()
endif()
configure_compiler_post_project()
configure_musl_post_project()

include(${CMAKE_SOURCE_DIR}/cmake/platform/WindowsWorkarounds.cmake)
fix_windows_clang_linking()
find_msvc_libraries()
include(${CMAKE_SOURCE_DIR}/cmake/platform/Sanitizers.cmake)

if(ASCIICHAT_BENCHMARK_SUBBUILD)
  if(
    NOT
    BUILD_TESTS
    OR
    CMAKE_CONFIGURATION_TYPES
    OR
    NOT
    CMAKE_BUILD_TYPE
    STREQUAL
    "Release"
    OR
    ASCIICHAT_ENABLE_SANITIZERS
    OR
    ASCIICHAT_ENABLE_COVERAGE)
    message(
      FATAL_ERROR
        "Benchmarks require a single-config Release test build with sanitizers and coverage disabled. Build the benchmark-tests target from the regular test build."
    )
  endif()
  foreach(kind C CXX EXE_LINKER SHARED_LINKER)
    foreach(suffix "" _RELEASE)
      set(flag_variable "CMAKE_${kind}_FLAGS${suffix}")
      if(
        "${${flag_variable}}" MATCHES
        "[-/]fsanitize=|--coverage|-fprofile-(instr-generate|arcs)|-ftest-coverage"
      )
        message(
          FATAL_ERROR
            "${flag_variable} adds instrumentation to the benchmark build")
      endif()
    endforeach()
  endforeach()
endif()

# Configure build type after both CompilerFlags.cmake and Sanitizers.cmake are
# included
# (configure_build_type_post_project needs functions from both modules)
configure_build_type_post_project()

# Validate optional programs based on enabled options (from FindPrograms.cmake)
asciichat_validate_optional_programs()

# =============================================================================
# Hardware Acceleration Detection (must be before build type configuration)
# =============================================================================
# Note: CRC32 detection depends on SIMD detection, so SIMD must come first
include(${CMAKE_SOURCE_DIR}/cmake/compilers/SIMD.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/compilers/CRC32.cmake)

# =============================================================================
# pkg-config Setup (must come before any pkg-config-dependent dependencies)
# =============================================================================
# This sets PKG_CONFIG and PKG_CONFIG_PATH globally so that nested processes
# (like Zig builds) can find system libraries without requiring manual env vars
include(${CMAKE_SOURCE_DIR}/cmake/deps/PkgConfigSetup.cmake)

# =============================================================================
# Dependencies
# =============================================================================
# When USE_MUSL=ON, build all dependencies from source FIRST
# This must run before Dependencies.cmake so musl-built libraries (like OpenSSL)
# are available when dependency files (like Libdatachannel.cmake) try to find
# them

# Disable analyzers for external dependencies to keep build clean
asciichat_disable_analyzers()

# Common musl setup (kernel headers, compiler validation, variables)
# This must come BEFORE Dependencies.cmake which includes all modular dependency
# files
include(${CMAKE_SOURCE_DIR}/cmake/utils/MuslDep.cmake)

# All dependencies are now modularized into individual .cmake files in
# cmake/deps/
# Dependencies.cmake orchestrates including them all
include(${CMAKE_SOURCE_DIR}/cmake/deps/Dependencies.cmake)
asciichat_sanitize_gnu_imported_link_options()
include(${CMAKE_SOURCE_DIR}/cmake/utils/MuslValidation.cmake)

include(${CMAKE_SOURCE_DIR}/cmake/deps/Tomlc17.cmake)
configure_tomlc17()

include(${CMAKE_SOURCE_DIR}/cmake/deps/LibsodiumBcryptPbkdf.cmake)
configure_libsodium_bcrypt_pbkdf()

include(${CMAKE_SOURCE_DIR}/cmake/deps/Uthash.cmake)
configure_uthash()

include(${CMAKE_SOURCE_DIR}/cmake/targets/Fonts.cmake)

include(${CMAKE_SOURCE_DIR}/cmake/utils/Include.cmake)

include(${CMAKE_SOURCE_DIR}/cmake/deps/Mimalloc.cmake)

configure_include_directories()
include(${CMAKE_SOURCE_DIR}/cmake/compilers/HeaderChecks.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/init/BuildIdentity.cmake)

if(USE_MUSL)
  set(CMAKE_PREFIX_PATH "${MUSL_PREFIX}" ${CMAKE_PREFIX_PATH})
endif()

# Re-enable analyzers for project targets (was disabled for dependencies)
asciichat_enable_analyzers_for_targets()

# =============================================================================
# ascii-chat-Specific Stuff: Source code, Library modules, Headers, and
# Executable Config
# =============================================================================
# Source files - recursive CMakeLists.txt (replaces SourceFiles.cmake)
# lib/CMakeLists.txt handles adding its own subdirectories
# Note: Using include() instead of add_subdirectory() so defer/panic tooling
# runs in the same scope as source variable definitions
# =============================================================================
# Load the pinned API helper after dependencies have loaded their copies.
include(${CMAKE_SOURCE_DIR}/deps/cmake-utils/CxxApi.cmake)
include(${CMAKE_SOURCE_DIR}/lib/CMakeLists.txt)
asciichat_sanitize_musl_include_properties()

# =============================================================================
# Embedded Resource Generation (Man Pages, etc.)
# =============================================================================
# Generate embedded resource files at build time for production binaries
# These are embedded at compile time for Release/RelWithDebInfo builds
# Development builds (Debug/Dev) read resources from filesystem for fast
# iteration

# Create output directory for embedded resources
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated/embedded")

# Process template to substitute version variables (consistent for debug and
# release)
string(SUBSTRING "${PROJECT_VERSION_DATE}" 0 4 COPYRIGHT_YEAR_END)
set(MANPAGE_TEMPLATE_SOURCE "${CMAKE_SOURCE_DIR}/share/man/man1/ascii-chat.1.in"
)
set(MANPAGE_TEMPLATE_CONFIGURED
    "${CMAKE_BINARY_DIR}/share/man/man1/ascii-chat.1.in")
set(MANPAGE_TEMPLATE_EMBEDDED "${CMAKE_BINARY_DIR}/generated/data/man1.c")

# Step 1: Configure template at build time (before embedding)
add_custom_command(
  OUTPUT "${MANPAGE_TEMPLATE_CONFIGURED}"
  COMMAND
    ${CMAKE_COMMAND}
    -D
    "PROJECT_VERSION=${PROJECT_VERSION}"
    -D
    "PROJECT_VERSION_DATE=${PROJECT_VERSION_DATE}"
    -D
    "SOURCE_DIR=${CMAKE_SOURCE_DIR}"
    -D
    "BINARY_DIR=${CMAKE_BINARY_DIR}"
    -P
    "${CMAKE_SOURCE_DIR}/cmake/utils/ConfigureTemplate.cmake"
  DEPENDS "${MANPAGE_TEMPLATE_SOURCE}"
  COMMENT "Configuring man page template"
  VERBATIM)

# Step 2: Embed configured template using existing EmbedTextFile.cmake
add_custom_command(
  OUTPUT "${MANPAGE_TEMPLATE_EMBEDDED}"
  COMMAND
    ${CMAKE_COMMAND}
    -D
    "INPUT_FILE=${MANPAGE_TEMPLATE_CONFIGURED}"
    -D
    "OUTPUT_FILE=${MANPAGE_TEMPLATE_EMBEDDED}"
    -D
    "VARIABLE_NAME=embedded_manpage_template"
    -P
    "${CMAKE_SOURCE_DIR}/cmake/utils/EmbedTextFile.cmake"
  DEPENDS "${MANPAGE_TEMPLATE_CONFIGURED}"
  COMMENT "Embedding configured man page template"
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  VERBATIM)

# Add generated source directly to the options target.
# The former catch-all core target has been split into focused
# infrastructure modules; manpage embedding belongs to options.
set_source_files_properties(
  "${MANPAGE_TEMPLATE_EMBEDDED}"
  PROPERTIES GENERATED TRUE)
target_sources(ascii-chat-options PRIVATE "${MANPAGE_TEMPLATE_EMBEDDED}")

foreach(_package_manager HOMEBREW SCOOP AUR)
  if(ASCIICHAT_INSTALLED_BY_${_package_manager})
    target_compile_definitions(
      asciichat-project-options
      INTERFACE ASCIICHAT_INSTALLED_BY_${_package_manager}=1)
  endif()
endforeach()

set(RECAST_TOOL_ROOT "${CMAKE_SOURCE_DIR}/deps/recast"
    CACHE PATH "Recast source tree")
include("${CMAKE_SOURCE_DIR}/deps/recast/Recast.cmake")
if(RECAST_BACKEND STREQUAL "NATIVE")
  # Recast is always a host-side tool. Build it through the shared host-tools
  # provider for both glibc and musl; never add its executable to the target
  # build graph.
  include("${CMAKE_SOURCE_DIR}/cmake/dependencies/Recast.cmake")
endif()
# Native recast_targets() calls must use the target dependency. The pinned
# Recast.cmake rejects a non-existent RECAST_NATIVE_BINARY during configure,
# even though the ExternalProject will create that file before compilation.
if(TARGET recast-native AND NOT TARGET recast)
  set(_asciichat_recast_native_binary "${RECAST_NATIVE_BINARY}")
  set(RECAST_NATIVE_BINARY "" CACHE FILEPATH "Recast host executable" FORCE)
  add_executable(recast ALIAS recast-native)
endif()
include(${CMAKE_SOURCE_DIR}/cmake/tooling/Panic.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/tooling/Query.cmake)
ascii_panic_prepare()
# Query tool is independent of defer/panic - it doesn't do source transformation
ascii_query_prepare()

# Build panic runtime after Libraries.cmake creates ascii-chat-panic target
include(${CMAKE_SOURCE_DIR}/cmake/tooling/ToolingRuntime.cmake)
ascii_build_tooling_runtime()

include(${CMAKE_SOURCE_DIR}/cmake/compilers/PCH.cmake)

add_subdirectory(${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR}/src)
# Defer transformation consumes the compile database during the build. Apply
# project include/link settings before it captures commands for native sources;
# the deferred pass below still covers targets declared later (notably tests).
asciichat_finalize_project_settings()
get_property(
  _defer_root_targets
  DIRECTORY "${CMAKE_SOURCE_DIR}"
  PROPERTY BUILDSYSTEM_TARGETS)
get_property(
  _defer_src_targets
  DIRECTORY "${CMAKE_SOURCE_DIR}/src"
  PROPERTY BUILDSYSTEM_TARGETS)
set(_defer_targets "")
foreach(_target IN LISTS _defer_root_targets _defer_src_targets)
  if(_target MATCHES "^ascii-chat(-|$)")
    list(APPEND _defer_targets "${_target}")
  endif()
endforeach()
# Recast reads the same staged headers as the compiler. Both need the
# external projects to install their headers before processing sources.
foreach(_dependency IN ITEMS asciichat-ffmpeg-musl asciichat-ffmpeg-release
        asciichat-openssl-musl)
  if(TARGET "${_dependency}")
    foreach(_target IN LISTS _defer_targets)
      add_dependencies("${_target}" "${_dependency}")
    endforeach()
  endif()
endforeach()
set(RECAST_SOURCE_HOOK ascii_panic_defer_source)
get_target_property(_asciichat_sqlite_includes asciichat-sqlite3
                    INTERFACE_INCLUDE_DIRECTORIES)
get_target_property(_asciichat_libflags_includes asciichat-libflags
                    INTERFACE_INCLUDE_DIRECTORIES)
set(RECAST_EXTRA_INCLUDE_DIRS ${_asciichat_sqlite_includes}
    ${_asciichat_libflags_includes})
recast_targets(${_defer_targets})
unset(RECAST_SOURCE_HOOK)
enable_testing()
add_test(NAME ascii-chat-version COMMAND $<TARGET_FILE:ascii-chat> --version)
set_tests_properties(ascii-chat-version PROPERTIES LABELS smoke TIMEOUT 15)
ascii_panic_finalize()
ascii_query_finalize()

# =============================================================================
# Optional Web Components
# =============================================================================
if(BUILD_WEB)
  message(
    STATUS "Web components ${BoldGreen}enabled${ColorReset} (BUILD_WEB=ON)")
  set(EMSCRIPTEN_TOOLCHAIN_FILE
      "${CMAKE_CURRENT_SOURCE_DIR}/cmake/toolchains/Emscripten.cmake")
else()
  message(
    STATUS "Web components ${BoldYellow}disabled${ColorReset} (BUILD_WEB=OFF)")
endif()

# WASM build configuration
# Configured via execute_process with Emscripten toolchain only during initial
# CMake configure.
# Uses a stamp file to ensure configure runs only once, not during cmake
# --build.
# WASM is built separately because it requires a different compiler (emcc) than
# the native project
if(BUILD_WEB)
  set(WASM_SOURCE_DIR "${CMAKE_SOURCE_DIR}/src/web")
  set(WASM_BUILD_DIR "${CMAKE_BINARY_DIR}/web")
  set(WASM_CONFIG_STAMP "${CMAKE_BINARY_DIR}/.wasm_configured")

  if(EXISTS "${WASM_BUILD_DIR}/CMakeCache.txt")
    load_cache(
      "${WASM_BUILD_DIR}"
      READ_WITH_PREFIX
        _WASM_ ASCIICHAT_MSYS2_ROOT ASCIICHAT_LIB_VERSION FETCHCONTENT_BASE_DIR
        ASCIICHAT_DEPS_CACHE_DIR)
  endif()
  if(
    NOT
    EXISTS
    "${WASM_CONFIG_STAMP}"
    OR
    NOT
    "${ASCIICHAT_LIB_VERSION}"
    STREQUAL
    "${_WASM_ASCIICHAT_LIB_VERSION}"
    OR
    NOT
    "${WEB_FETCHCONTENT_BASE_DIR}"
    STREQUAL
    "${_WASM_FETCHCONTENT_BASE_DIR}"
    OR
    NOT
    "${WEB_DEPS_CACHE_DIR}"
    STREQUAL
    "${_WASM_ASCIICHAT_DEPS_CACHE_DIR}"
    OR
    (ASCIICHAT_MSYS2_ROOT AND NOT "${ASCIICHAT_MSYS2_ROOT}" STREQUAL "${_WASM_ASCIICHAT_MSYS2_ROOT}")
  )
    message(STATUS "Configuring WASM targets with Emscripten toolchain")
    set(_asciichat_wasm_recast_binary "${RECAST_NATIVE_BINARY}")
    if(DEFINED _asciichat_recast_native_binary)
      set(_asciichat_wasm_recast_binary "${_asciichat_recast_native_binary}")
    endif()
    # The WASM child validates RECAST_NATIVE_BINARY during its own
    # configure. Build the host tool in an independent CMake tree: the
    # parent has not generated its Ninja build files yet at this point.
    if(NOT EXISTS "${_asciichat_wasm_recast_binary}")
      find_program(_asciichat_host_cxx NAMES clang++ c++ g++ REQUIRED)
      set(_asciichat_wasm_recast_host_build
          "${ASCIICHAT_DEPS_CACHE_DIR}/recast-wasm-host")
      execute_process(
        COMMAND
          "${CMAKE_COMMAND}"
          -S
          "${CMAKE_SOURCE_DIR}/deps/recast"
          -B
          "${_asciichat_wasm_recast_host_build}"
          -G
          "${CMAKE_GENERATOR}"
          "-DCMAKE_CXX_COMPILER=${_asciichat_host_cxx}"
          "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
          -DRECAST_BUILD_DOCS=OFF
          -DBUILD_TESTING=OFF
        RESULT_VARIABLE _asciichat_recast_configure_result
        OUTPUT_VARIABLE _asciichat_recast_configure_output
        ERROR_VARIABLE _asciichat_recast_configure_error)
      if(NOT _asciichat_recast_configure_result EQUAL 0)
        message(
          FATAL_ERROR
            "Native Recast host configure failed before WASM configure:\n"
            "${_asciichat_recast_configure_output}\n${_asciichat_recast_configure_error}"
        )
      endif()
      execute_process(
        COMMAND
          "${CMAKE_COMMAND}"
          --build
          "${_asciichat_wasm_recast_host_build}"
          --target
          recast
          --config
          "${CMAKE_BUILD_TYPE}"
        RESULT_VARIABLE _asciichat_recast_build_result
        OUTPUT_VARIABLE _asciichat_recast_build_output
        ERROR_VARIABLE _asciichat_recast_build_error)
      set(_asciichat_wasm_recast_binary
          "${_asciichat_wasm_recast_host_build}/bin/recast${CMAKE_EXECUTABLE_SUFFIX}"
      )
      if(NOT _asciichat_recast_build_result EQUAL 0
         OR NOT EXISTS "${_asciichat_wasm_recast_binary}")
        message(
          FATAL_ERROR
            "Native Recast host build failed before WASM configure:\n"
            "${_asciichat_recast_build_output}\n${_asciichat_recast_build_error}"
        )
      endif()
    endif()
    set(WASM_CMAKE_ARGS
        -G
        "${CMAKE_GENERATOR}"
        -B
        "${WASM_BUILD_DIR}"
        "${WASM_SOURCE_DIR}"
        -DCMAKE_TOOLCHAIN_FILE=${EMSCRIPTEN_TOOLCHAIN_FILE}
        -DFETCHCONTENT_BASE_DIR=${WEB_FETCHCONTENT_BASE_DIR}
        "-DASCIICHAT_RAPLACE_EXECUTABLE=${ASCIICHAT_RAPLACE_HOST}"
        -DASCIICHAT_DEPS_CACHE_ROOT=${ASCIICHAT_DEPS_CACHE_ROOT}
        -DASCIICHAT_DEPS_CACHE_DIR=${WEB_DEPS_CACHE_DIR}
        -DPARENT_CMAKE_BINARY_DIR=${CMAKE_BINARY_DIR}
        -DASCIICHAT_LIB_VERSION=${ASCIICHAT_LIB_VERSION}
        "-DRECAST_SOURCE_ROOT=${CMAKE_SOURCE_DIR}"
        "-DRECAST_NATIVE_BINARY=${_asciichat_wasm_recast_binary}")
    if(ASCIICHAT_MSYS2_ROOT)
      list(APPEND WASM_CMAKE_ARGS
           "-DASCIICHAT_MSYS2_ROOT=${ASCIICHAT_MSYS2_ROOT}")
    endif()
    execute_process(
      COMMAND ${CMAKE_COMMAND} ${WASM_CMAKE_ARGS}
      WORKING_DIRECTORY "${WASM_SOURCE_DIR}"
      RESULT_VARIABLE WASM_CONFIG_RESULT
      OUTPUT_VARIABLE WASM_CONFIG_OUTPUT
      ERROR_VARIABLE WASM_CONFIG_ERROR)

    if(NOT WASM_CONFIG_RESULT EQUAL 0)
      message(FATAL_ERROR "WASM configuration failed:\n${WASM_CONFIG_ERROR}")
    endif()

    # Verify build.ninja was actually created
    if(NOT EXISTS "${WASM_BUILD_DIR}/build.ninja")
      message(
        FATAL_ERROR
          "WASM configuration did not create build.ninja at ${WASM_BUILD_DIR}")
    endif()

    # Create stamp file to mark WASM as configured
    file(WRITE "${WASM_CONFIG_STAMP}" "WASM configured\n")
  endif()

  include("${CMAKE_SOURCE_DIR}/cmake/targets/Wasm.cmake")
  asciichat_add_wasm_targets("${WASM_BUILD_DIR}")
  message(STATUS "WASM targets configured:")
  message(STATUS "  mirror-web - Build mirror mode WASM")
  message(STATUS "  client-web - Build client mode WASM")
  message(STATUS "  renderer-web - Build the standalone WASM renderer")
  message(STATUS "  web - Build mirror and client WASM modules")
endif()

if(EXISTS ${CMAKE_SOURCE_DIR}/tests/CMakeLists.txt)
  if(BUILD_TESTS)
    enable_testing()
  endif()
  add_subdirectory(${CMAKE_SOURCE_DIR}/tests ${CMAKE_BINARY_DIR}/tests)
  if(BUILD_TESTS AND NOT EMSCRIPTEN AND NOT TARGET unit_tests)
    message(
      FATAL_ERROR
        "BUILD_TESTS=ON but Catch2 did not register the required unit_tests target"
    )
  endif()
  get_property(
    _defer_test_targets
    DIRECTORY "${CMAKE_SOURCE_DIR}/tests"
    PROPERTY BUILDSYSTEM_TARGETS)
  recast_targets(${_defer_test_targets})
endif()

# Explicit local telemetry probe; never built or run by the test suite.
if(TARGET asciichat-gotel)
  add_executable(
    ascii-chat-sql-diagnostics-probe
    EXCLUDE_FROM_ALL spaniel/probe.c)
  target_link_libraries(
    ascii-chat-sql-diagnostics-probe
    PRIVATE ascii-chat-static asciichat-mimalloc asciichat-sqlite3)
  target_include_directories(
    ascii-chat-sql-diagnostics-probe
    PRIVATE ${CMAKE_BINARY_DIR}/generated)
  apply_sanitizers_to_target(ascii-chat-sql-diagnostics-probe)
  set_target_properties(
    ascii-chat-sql-diagnostics-probe
    PROPERTIES
      LINKER_LANGUAGE CXX RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
# Optional CTest dashboard integration
if(ASCIICHAT_ENABLE_CTEST_DASHBOARD)
  include(CTest)
  include(${CMAKE_SOURCE_DIR}/cmake/test/CTest.cmake)
endif()

# Post-Build Processing is now included from src/CMakeLists.txt to ensure
# correct target scope

# =============================================================================
# Project meta stuff like documentation, installation packages, and custom
# targets like clang-tidy and dprint formatting
# =============================================================================
option(ASCIICHAT_BUILD_DOCS "Build Doxygen HTML/API documentation" ON)
if(ASCIICHAT_BUILD_DOCS AND EXISTS "${CMAKE_SOURCE_DIR}/docs")
  include(${CMAKE_SOURCE_DIR}/cmake/install/Documentation.cmake)
endif()
include(${CMAKE_SOURCE_DIR}/cmake/install/Install.cmake)
if(TARGET install AND TARGET recast-materialized-headers)
  add_dependencies(install recast-materialized-headers)
endif()
include(${CMAKE_SOURCE_DIR}/cmake/install/SystemConfig.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/tools/CustomTargets.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/utils/StatusMessages.cmake)

# Test trigger 1774232744

cmake_language(DEFER CALL asciichat_finalize_project_settings)
cmake_language(DEFER CALL asciichat_validate_project_musl)
