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

# Resolve the cache root before the toolchain is loaded; target-specific
# source and build directories are selected after project().
set(DEPENDENCY_CACHE_DIR_NAME ".deps-cache"
    CACHE STRING "Dependency cache directory name")
set(DEPENDENCY_CACHE_DEFER_TARGET_CONFIGURATION ON)
include(${CMAKE_SOURCE_DIR}/deps/cmake-utils/DependencyCache.cmake)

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
  include("${CMAKE_SOURCE_DIR}/cmake/utils/CachedRaplace.cmake")
  asciichat_prepare_cached_raplace(ASCIICHAT_RAPLACE_HOST "${CMAKE_SOURCE_DIR}")
  set(RAPLACE_EXECUTABLE "${ASCIICHAT_RAPLACE_HOST}")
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

# The musl toolchain needs its platform-specific cached headers and runtime
# during compiler detection, before CMake has identified the compiler.
if(USE_MUSL)
  set(DEPENDENCY_CACHE_MUSL ON)
  if((NOT DEFINED ASCIICHAT_ENABLE_SANITIZERS OR ASCIICHAT_ENABLE_SANITIZERS)
     AND CMAKE_BUILD_TYPE MATCHES "^(Debug|Sanitize|TSan)$")
    set(DEPENDENCY_CACHE_SANITIZERS ON)
  endif()
  if(_ASCIICHAT_PRE_PROJECT_COMPILER STREQUAL "GCC")
    set(DEPENDENCY_CACHE_COMPILER_HINT GNU)
  elseif(_ASCIICHAT_PRE_PROJECT_COMPILER STREQUAL "CLANG")
    set(DEPENDENCY_CACHE_COMPILER_HINT Clang)
  endif()
  cmake_utils_dependency_cache_configure()
endif()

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

if(
  USE_MUSL
  AND
  DEPENDENCY_CACHE_COMPILER_HINT
  AND
  NOT
  CMAKE_C_COMPILER_ID
  STREQUAL
  DEPENDENCY_CACHE_COMPILER_HINT)
  message(
    FATAL_ERROR
      "The selected musl compiler does not match the cache compiler family")
endif()

# The toolchain and compiler are known after project().
set(DEPENDENCY_CACHE_MUSL "${USE_MUSL}")
if((NOT DEFINED ASCIICHAT_ENABLE_SANITIZERS OR ASCIICHAT_ENABLE_SANITIZERS)
   AND CMAKE_BUILD_TYPE MATCHES "^(Debug|Sanitize|TSan)$")
  set(DEPENDENCY_CACHE_SANITIZERS ON)
endif()
cmake_utils_dependency_cache_configure()
if(BUILD_IOS OR BUILD_IOS_SIM)
  set(IOS_DEPS_CACHE_DIR "${DEPENDENCY_CACHE_BUILD_DIR}")
endif()

# Import the shared cache-launcher implementation after project() and before
# any project or dependency targets are created.
include(${CMAKE_SOURCE_DIR}/cmake/compilers/CacheLauncher.cmake)

# This codebase has no C++ module units. Avoid scheduling module dependency
# scans for ordinary C++ sources, which fail on the Windows Clang toolchain.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_CXX_MODULE_STD OFF)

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
  string(TOUPPER "${CMAKE_BUILD_TYPE}" _asciichat_ipo_cfg_upper)
  set(_asciichat_ipo_opted_out FALSE)
  if(DEFINED CMAKE_INTERPROCEDURAL_OPTIMIZATION
     AND NOT CMAKE_INTERPROCEDURAL_OPTIMIZATION)
    set(_asciichat_ipo_opted_out TRUE)
  elseif(DEFINED CMAKE_INTERPROCEDURAL_OPTIMIZATION_${_asciichat_ipo_cfg_upper}
         AND NOT CMAKE_INTERPROCEDURAL_OPTIMIZATION_${_asciichat_ipo_cfg_upper})
    set(_asciichat_ipo_opted_out TRUE)
  endif()
  # Musl builds disable LTO to prevent TPOFF32 relocations. For non-musl
  # Release/RelWithDebInfo builds, run a real compile-and-link LTO/ThinLTO probe
  # (including mixed LTO-object + non-IPO-executable links like benchmarks and
  # unit tests) and switch away from linkers such as Wild 0.11.0 or mold that
  # cannot consume LLVM IR without a linker plugin.
  if(NOT USE_MUSL AND NOT _asciichat_ipo_opted_out)
    include("${CMAKE_SOURCE_DIR}/deps/cmake-utils/build_system/LtoLinker.cmake")
    cmake_utils_select_lto_linker(
      _asciichat_lto_linker_ok
      MIXED_LINK
      ALLOW_FALLBACK
      OUT_TYPE
      _asciichat_lto_linker_type
      OUT_ERROR
      _asciichat_lto_linker_err)
    if(_asciichat_lto_linker_ok)
      set(_asciichat_saved_try_compile_type "${CMAKE_TRY_COMPILE_TARGET_TYPE}")
      set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
      check_ipo_supported(RESULT IPO_SUPPORTED OUTPUT IPO_ERROR)
      if(_asciichat_saved_try_compile_type)
        set(CMAKE_TRY_COMPILE_TARGET_TYPE "${_asciichat_saved_try_compile_type}"
        )
      else()
        unset(CMAKE_TRY_COMPILE_TARGET_TYPE)
      endif()
      if(IPO_SUPPORTED)
        set(ASCIICHAT_ENABLE_IPO TRUE
            CACHE INTERNAL "Enable IPO for release builds" FORCE)
        asciichat_resolve_effective_linker()
        message(
          STATUS
            "Interprocedural optimization ${BoldGreen}enabled${ColorReset} for ${CMAKE_BUILD_TYPE} builds (linker: ${CMAKE_LINKER_TYPE})"
        )
      else()
        message(
          STATUS
            "Interprocedural optimization ${BoldYellow}disabled${ColorReset}: ${IPO_ERROR}"
        )
      endif()
    else()
      message(
        STATUS
          "Interprocedural optimization ${BoldYellow}disabled${ColorReset}: ${_asciichat_lto_linker_err}"
      )
    endif()
  else()
    set(ASCIICHAT_ENABLE_IPO FALSE
        CACHE
          INTERNAL "Disable IPO when musl or explicit opt-out is active" FORCE)
  endif()
endif()

if(APPLE AND NOT PLATFORM_IOS)
  asciichat_verify_macos_objc_linker()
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

# =============================================================================
# Hardware Acceleration Detection (must be before build type configuration)
# =============================================================================
# Note: CPUDetection must come after project() (when CMAKE_SYSTEM_PROCESSOR
# is populated) and before SIMD/CRC32/configure_build_type_post_project().
include(${CMAKE_SOURCE_DIR}/cmake/compilers/CPUDetection.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/compilers/SIMD.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/compilers/CRC32.cmake)

# Configure build type after both CompilerFlags.cmake, Sanitizers.cmake, and
# hardware acceleration detection are included
# (configure_build_type_post_project needs functions and CRC32 flags from them)
configure_build_type_post_project()

# Validate optional programs based on enabled options (from FindPrograms.cmake)
asciichat_validate_optional_programs()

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

# libflags and the application share this platform-patched source copy.
include(${CMAKE_SOURCE_DIR}/cmake/deps/Tomlc17.cmake)
configure_tomlc17()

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
      project-options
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
if(PLATFORM_IOS)
  add_subdirectory(${CMAKE_SOURCE_DIR}/src/ios ${CMAKE_BINARY_DIR}/src/ios)
endif()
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
foreach(
  _dependency
  IN
  ITEMS
  ffmpeg-build
  openssl-build
  rnp-build
  libssh-build
  libassuan-build
  libgpg-error-build)
  if(TARGET "${_dependency}")
    foreach(_target IN LISTS _defer_targets)
      add_dependencies("${_target}" "${_dependency}")
    endforeach()
  endif()
endforeach()
set(RECAST_SOURCE_HOOK ascii_panic_defer_source)
get_target_property(_asciichat_sqlite_includes sqlite3
                    INTERFACE_INCLUDE_DIRECTORIES)
get_target_property(_asciichat_libflags_includes libflags
                    INTERFACE_INCLUDE_DIRECTORIES)
set(RECAST_EXTRA_INCLUDE_DIRS ${_asciichat_sqlite_includes}
    ${_asciichat_libflags_includes})
recast_targets(${_defer_targets})
unset(RECAST_SOURCE_HOOK)
enable_testing()
if(TARGET ascii-chat)
  add_test(NAME ascii-chat-version COMMAND $<TARGET_FILE:ascii-chat> --version)
  set_tests_properties(ascii-chat-version PROPERTIES LABELS smoke TIMEOUT 15)
endif()
ascii_panic_finalize()
ascii_query_finalize()

# =============================================================================
# Optional Web Components
# =============================================================================
if(BUILD_WASM)
  message(
    STATUS "Web components ${BoldGreen}enabled${ColorReset} (BUILD_WASM=ON)")
  set(EMSCRIPTEN_TOOLCHAIN_FILE
      "${CMAKE_CURRENT_SOURCE_DIR}/cmake/toolchains/Emscripten.cmake")
else()
  message(
    STATUS "Web components ${BoldYellow}disabled${ColorReset} (BUILD_WASM=OFF)")
endif()

# WASM build configuration
# Configured via execute_process with Emscripten toolchain only during initial
# CMake configure.
# Uses a stamp file to ensure configure runs only once, not during cmake
# --build.
# WASM is built separately because it requires a different compiler (emcc) than
# the native project
if(BUILD_WASM)
  set(WASM_SOURCE_DIR "${CMAKE_SOURCE_DIR}/src/web")
  set(WASM_BUILD_DIR "${CMAKE_BINARY_DIR}/web")
  set(WASM_CONFIG_STAMP "${CMAKE_BINARY_DIR}/.wasm_configured")

  if(EXISTS "${WASM_BUILD_DIR}/CMakeCache.txt")
    load_cache(
      "${WASM_BUILD_DIR}"
      READ_WITH_PREFIX
        _WASM_ ASCIICHAT_MSYS2_ROOT ASCIICHAT_LIB_VERSION CMAKE_BUILD_TYPE
        DEPENDENCY_CACHE_ROOT)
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
    "${CMAKE_BUILD_TYPE}"
    STREQUAL
    "${_WASM_CMAKE_BUILD_TYPE}"
    OR
    NOT
    "${DEPENDENCY_CACHE_ROOT}"
    STREQUAL
    "${_WASM_DEPENDENCY_CACHE_ROOT}"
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
          "${DEPENDENCY_CACHE_BUILD_DIR}/recast-wasm-host")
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
          "-DRECAST_DEPS_CACHE_DIR=${DEPENDENCY_CACHE_ROOT}"
          "-DRECAST_LLVM_DEV_ROOT=${ASCIICHAT_LLVM_DEV_ROOT}"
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
        -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
        -DCMAKE_TOOLCHAIN_FILE=${EMSCRIPTEN_TOOLCHAIN_FILE}
        "-DASCIICHAT_RAPLACE_EXECUTABLE=${ASCIICHAT_RAPLACE_HOST}"
        -DDEPENDENCY_CACHE_ROOT=${DEPENDENCY_CACHE_ROOT}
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
if(TARGET gotel)
  add_executable(
    ascii-chat-sql-diagnostics-probe
    EXCLUDE_FROM_ALL spaniel/probe.c)
  target_link_libraries(
    ascii-chat-sql-diagnostics-probe
    PRIVATE ascii-chat-static mimalloc sqlite3)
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
include(${CMAKE_SOURCE_DIR}/cmake/compilers/Linker.cmake)
asciichat_resolve_effective_linker()
include(${CMAKE_SOURCE_DIR}/cmake/utils/StatusMessages.cmake)

# Test trigger 1774232744

cmake_language(DEFER CALL asciichat_finalize_project_settings)
cmake_language(DEFER CALL asciichat_validate_project_musl)
