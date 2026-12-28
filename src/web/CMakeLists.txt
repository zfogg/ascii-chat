# WebAssembly Build Configuration (Mirror and Client Modes)
# Built as a separate project via execute_process with Emscripten toolchain

# Only call project() if being configured as a standalone project (via
# execute_process with Emscripten)
# When included as a subdirectory, the parent project() takes care of
# initialization
if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  # Being used as a subdirectory - don't call project() again
else()
  # Being used as a standalone project - initialize CMake
  cmake_minimum_required(VERSION 3.30)
  if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "WASM build type" FORCE)
  endif()
  get_filename_component(
    DEPENDENCY_CACHE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    ABSOLUTE)
  set(DEPENDENCY_CACHE_DIR_NAME ".deps-cache"
      CACHE STRING "Dependency cache directory name")
  set(DEPENDENCY_CACHE_DEFER_TARGET_CONFIGURATION ON)
  include(
    "${CMAKE_CURRENT_LIST_DIR}/../../deps/cmake-utils/DependencyCache.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/../../deps/raplace/cmake/Raplace.cmake")
  set(RAPLACE_MIN_VERSION "0.2.0")
  if(ASCIICHAT_RAPLACE_EXECUTABLE)
    set(RAPLACE_EXECUTABLE "${ASCIICHAT_RAPLACE_EXECUTABLE}")
  endif()
  if(ASCIICHAT_CARGO_EXECUTABLE AND NOT RAPLACE_CARGO_EXECUTABLE)
    set(RAPLACE_CARGO_EXECUTABLE "${ASCIICHAT_CARGO_EXECUTABLE}")
  endif()
  if(DEFINED ASCIICHAT_USE_INSTALLED_RAPLACE)
    set(RAPLACE_USE_INSTALLED "${ASCIICHAT_USE_INSTALLED_RAPLACE}")
  endif()
  raplace_prepare_host(ASCIICHAT_RAPLACE_HOST)
  set(RAPLACE_EXECUTABLE "${ASCIICHAT_RAPLACE_HOST}")
  include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/install/Version.cmake")
  version_detect()
  project(ascii-chat-wasm VERSION ${PROJECT_VERSION_FROM_GIT})
  cmake_utils_dependency_cache_configure()
  version_setup_targets()

  # Include sanitizer configuration so apply_sanitizers_to_target() is available
  # Compute path to cmake/platform relative to this file location
  get_filename_component(
    CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../cmake"
    ABSOLUTE)
  if(EXISTS "${CMAKE_DIR}/platform/Sanitizers.cmake")
    include(${CMAKE_DIR}/platform/Sanitizers.cmake)
  endif()
endif()

# Export compile commands for IDE integration
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(EMSCRIPTEN)
  include(
    "${CMAKE_CURRENT_LIST_DIR}/../../deps/cmake-utils/CacheLauncher.cmake")
  cmake_utils_configure_cache_launcher()
endif()

# Required for Emscripten
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(EMSCRIPTEN)
  # Each browser module links its dependencies into one WebAssembly binary.
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static libraries for WASM" FORCE)
  set(BUILD_SHARED_LIBS OFF)
  set(LIBPLATFORM_BUILD_SHARED OFF
      CACHE BOOL "Build static libplatform for WASM" FORCE)
  # The browser modules use shared memory. Their static dependencies must
  # be built with the same atomics and bulk-memory features.
  add_compile_options(-pthread)
endif()

# Note: EMSCRIPTEN_BUILD must be applied PER-TARGET, not globally
# Global add_definitions() affects all targets including native dependency
# builds (Opus, etc)
# Apply only to WASM executables and common library below

if(EMSCRIPTEN)
  get_filename_component(
    DEPENDENCY_CACHE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    ABSOLUTE)
  set(DEPENDENCY_CACHE_DIR_NAME ".deps-cache"
      CACHE STRING "Dependency cache directory name")
  include(
    "${CMAKE_CURRENT_LIST_DIR}/../../deps/cmake-utils/DependencyCache.cmake")
endif()

# Include all WASM dependency configuration files
# Each file handles EMSCRIPTEN builds and sets output variables:
# Dependency modules expose imported or interface targets.
include(FetchContent)
get_filename_component(
  _cmake_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../cmake"
  ABSOLUTE)
include(${_cmake_dir}/utils/SourceDependency.cmake)
include(${_cmake_dir}/deps/Libsodium.cmake)

include(${_cmake_dir}/deps/PCRE2.cmake)
include(${_cmake_dir}/deps/ICU.cmake)
include(${_cmake_dir}/deps/Opus.cmake)
include(${_cmake_dir}/deps/Zstd.cmake)
include(${_cmake_dir}/deps/Libvterm.cmake)
include(${_cmake_dir}/deps/FFTW.cmake)
include(${_cmake_dir}/deps/Utf8proc.cmake)
include(${_cmake_dir}/deps/Rnnoise.cmake)

# Path to main ascii-chat library
set(LIB_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../lib)
set(INCLUDE_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../include)
set(DEPS_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../deps)
include("${_cmake_dir}/deps/Tomlc17.cmake")
configure_tomlc17()
# Match the libflags API used by the native build at this revision.
include("${_cmake_dir}/utils/CachedSource.cmake")
asciichat_cached_source_copy(LIBFLAGS_ROOT
                             "${DEPS_ROOT}/ascii-chat-deps/libflags" libflags)

include(${_cmake_dir}/utils/SourceRoot.cmake)
get_filename_component(
  _source_root "${CMAKE_CURRENT_SOURCE_DIR}/../.."
  ABSOLUTE)
asciichat_configure_source_root("${_source_root}" "${CMAKE_BINARY_DIR}")
include("${_source_root}/deps/raplace/cmake/Raplace.cmake")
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
  "${_source_root}"
  PACKAGE_DIR
  "${_source_root}/deps/raplace"
  OUTPUT_VARIABLE
  ASCIICHAT_OPTION_OUTPUT
  EXECUTABLE_VARIABLE
  ASCIICHAT_RAPLACE_HOST
  INCLUDE_OUTPUT_DIR
  CONFIG_TYPES
  project
  ${_raplace_verify})

# Include directories for library headers
# IMPORTANT: WASM stubs must come FIRST to override native headers
include("${_cmake_dir}/utils/CachedSource.cmake")
asciichat_cached_source_copy(
  LIBPLATFORM_CACHED_SOURCE_DIR "${DEPS_ROOT}/ascii-chat-deps/libplatform"
  libplatform)
asciichat_cached_source_copy(_yyjson_cached_source
                             "${DEPS_ROOT}/ascii-chat-deps/yyjson" yyjson)
get_target_property(_utf8proc_cached_source utf8proc
                    INTERFACE_INCLUDE_DIRECTORIES)
include_directories(
  ${CMAKE_BINARY_DIR}/generated
  ${LIBPLATFORM_CACHED_SOURCE_DIR}/include
  ${LIBPLATFORM_CACHED_SOURCE_DIR}/lib
  ${INCLUDE_ROOT}
  ${INCLUDE_ROOT}/ascii-chat
  ${DEPS_ROOT}/defer/cpp/include
  ${LIB_ROOT}
  ${CMAKE_CURRENT_SOURCE_DIR}/../../src/common
  # For session/*.h relative includes
  ${CMAKE_CURRENT_SOURCE_DIR}/../../lib # For ascii-chat option headers
  ${CMAKE_CURRENT_SOURCE_DIR}/../../deps/recast/include # Recast defer headers
  ${DEPS_ROOT}
  ${TOMLC17_SOURCE_DIR}/src
  ${_utf8proc_cached_source}
  ${_yyjson_cached_source}/src)
if(EMSCRIPTEN)
  set(_emscripten_sysroot_hints)
  if(DEFINED ENV{EM_CACHE} AND NOT "$ENV{EM_CACHE}" STREQUAL "")
    list(APPEND _emscripten_sysroot_hints "$ENV{EM_CACHE}/sysroot/include")
    if(EXISTS "$ENV{EM_CACHE}/sysroot/include/string.h")
      set(ASCIICHAT_EMSCRIPTEN_SYSROOT_INCLUDE "$ENV{EM_CACHE}/sysroot/include"
          CACHE PATH "Emscripten sysroot headers" FORCE)
    endif()
  endif()
  if(DEFINED ENV{EMSDK} AND NOT "$ENV{EMSDK}" STREQUAL "")
    list(APPEND _emscripten_sysroot_hints
         "$ENV{EMSDK}/upstream/emscripten/cache/sysroot/include")
  endif()
  find_path(
    ASCIICHAT_EMSCRIPTEN_SYSROOT_INCLUDE string.h
    HINTS ${_emscripten_sysroot_hints})
  if(ASCIICHAT_EMSCRIPTEN_SYSROOT_INCLUDE)
    # The Emscripten C++ driver must search libc++ before the C headers.
    include_directories(
      SYSTEM "$<$<COMPILE_LANGUAGE:C>:${ASCIICHAT_EMSCRIPTEN_SYSROOT_INCLUDE}>")
  endif()
  unset(_emscripten_sysroot_hints)
endif()

set(LIBPLATFORM_WASM_APPLICATION_ADAPTERS ON)
include(${_cmake_dir}/dependencies/Libplatform.cmake)

# Source files for WASM mirror entry point
# IMPORTANT: Do NOT include src/mirror/main.c or session/*.c files
# Those implement terminal-based rendering and blocking main loops that hang in
# WASM.
# JavaScript handles the render loop by calling mirror_convert_frame() directly.
set(WEB_SRC_MIRROR ${CMAKE_CURRENT_SOURCE_DIR}/main_wasm.c
    ${CMAKE_CURRENT_SOURCE_DIR}/mirror.c)

# Application-specific browser adapters complement the shared libplatform
# target.
set(PLATFORM_SRC
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/filesystem.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/init.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/string.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/system.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/terminal.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/stubs/keyboard.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/stubs/backtrace.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/stubs/system.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/stubs/terminal.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/stubs/network.c
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/stubs/util.c)

set(ASCIICHAT_WASM_STUBS
    ${LIB_ROOT}/wasm/stubs/actions.c
    ${LIB_ROOT}/wasm/stubs/audio.c
    ${LIB_ROOT}/wasm/stubs/crypto.c
    ${LIB_ROOT}/wasm/stubs/ffmpeg_decoder.c
    ${LIB_ROOT}/wasm/stubs/log.c
    ${LIB_ROOT}/wasm/stubs/h265_encoder.c
    ${LIB_ROOT}/wasm/stubs/mdns.c
    ${LIB_ROOT}/wasm/stubs/render_file.c
    ${LIB_ROOT}/wasm/stubs/stats.c
    ${LIB_ROOT}/wasm/stubs/video.c)

# WASM rendering components (libvterm + FreeType)
# Uses the cross-platform terminal renderer instead of WASM-specific
# implementation
set(WASM_RENDERER_SRC
    ${LIB_ROOT}/video/ascii/zalgo.c ${LIB_ROOT}/media/playlist.c
    ${LIB_ROOT}/media/input.c ${LIB_ROOT}/media/render/terminal.c)

# Build libflags from its own source list using the dependencies already
# configured for this WASM build.
set(LIBFLAGS_SOURCE_DIR "${LIBFLAGS_ROOT}")
set(LIBFLAGS_LIBPLATFORM_SOURCE_DIR "${LIBPLATFORM_CACHED_SOURCE_DIR}")
set(LIBFLAGS_TOMLC17_SOURCE_DIR "${TOMLC17_SOURCE_DIR}")
asciichat_cached_source_copy(LIBFLAGS_CYAML_SOURCE_DIR
                             "${DEPS_ROOT}/ascii-chat-deps/cyaml" cyaml)
set(LIBFLAGS_PCRE2_TARGET pcre2)
get_target_property(LIBFLAGS_PCRE2_INCLUDE_DIRS pcre2
                    INTERFACE_INCLUDE_DIRECTORIES)
set(LIBFLAGS_UTF8PROC_TARGET utf8proc)
set(LIBFLAGS_YYJSON_INCLUDE_DIRS "${_yyjson_cached_source}/src")
set(LIBFLAGS_YYJSON_TARGET yyjson)
include("${_cmake_dir}/utils/CachedChildLibrary.cmake")
asciichat_cached_child_library(
  yyjson
  "${_cmake_dir}/deps/yyjson"
  "${_yyjson_cached_source}"
  YYJSON_SOURCE_DIR
  yyjson
  yyjson
  yyjson
  _yyjson_child_binary)
target_include_directories(yyjson INTERFACE "${LIBFLAGS_YYJSON_INCLUDE_DIRS}")
asciichat_cached_child_library(
  tomlc17
  "${_cmake_dir}/deps/tomlc17"
  "${LIBFLAGS_TOMLC17_SOURCE_DIR}"
  TOMLC17_SOURCE_DIR
  tomlc17
  libflags-tomlc17
  tomlc17
  _tomlc17_child_binary)
target_include_directories(
  libflags-tomlc17
  INTERFACE "${LIBFLAGS_TOMLC17_SOURCE_DIR}/src")

include("${LIBFLAGS_ROOT}/cmake/LibflagsDependencies.cmake")
asciichat_cached_child_library(
  cyaml
  "${_cmake_dir}/deps/cyaml"
  "${LIBFLAGS_CYAML_SOURCE_DIR}"
  CYAML_SOURCE_DIR
  cyaml_static
  cyaml_static
  cyaml
  _cyaml_child_binary)
target_include_directories(
  cyaml_static
  INTERFACE "${LIBFLAGS_CYAML_SOURCE_DIR}/src")
get_target_property(LIBPLATFORM_UTF8PROC_SOURCE_DIR utf8proc
                    INTERFACE_INCLUDE_DIRECTORIES)
asciichat_cached_child_library(
  libflags
  "${_cmake_dir}/deps/libflags"
  "${LIBFLAGS_ROOT}"
  LIBFLAGS_SOURCE_DIR
  libflags
  libflags
  flags
  _libflags_child_binary)
add_dependencies(libflags-build pcre2-build)
add_library(libflags::libflags ALIAS libflags)
target_include_directories(
  libflags
  INTERFACE
    "${LIBFLAGS_ROOT}/include" "${LIBFLAGS_LIBPLATFORM_SOURCE_DIR}/include"
    "${LIBFLAGS_TOMLC17_SOURCE_DIR}/src")
target_compile_definitions(
  libflags
  INTERFACE
    FLAGS_STATIC LIBFLAGS_HAS_PCRE2=1 PCRE2_STATIC=1 LIBFLAGS_HAS_YYJSON=1)
target_link_libraries(
  libflags
  INTERFACE
    libplatform::libplatform libflags-tomlc17 cyaml_static utf8proc pcre2 yyjson
)

# Generated font data (created by cmake/targets/Fonts.cmake at configure time)
# Fonts are generated in the parent build directory before WASM configure runs
# Note: In web builds, CMAKE_BINARY_DIR points to build/web/, but fonts are
# generated in root build/
get_filename_component(PARENT_BUILD_DIR "${CMAKE_BINARY_DIR}/.." ABSOLUTE)

# Use parent cmake binary dir if provided (from execute_process in parent
# CMakeLists.txt)
if(DEFINED PARENT_CMAKE_BINARY_DIR)
  set(PARENT_BUILD_DIR "${PARENT_CMAKE_BINARY_DIR}")
  message(STATUS "WASM: Using parent build directory: ${PARENT_BUILD_DIR}")
else()
  message(
    STATUS "WASM: Using computed parent build directory: ${PARENT_BUILD_DIR}")
endif()

# Emscripten uses the WASM build directory as its working directory when it
# emits TypeScript declarations. Make the workspace's installed TypeScript
# toolchain discoverable there without requiring callers to modify PATH.
set(WEB_NODE_MODULES_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../../web/web/node_modules")
if(EXISTS "${WEB_NODE_MODULES_DIR}"
   AND NOT EXISTS "${CMAKE_BINARY_DIR}/node_modules")
  execute_process(
    COMMAND
      ${CMAKE_COMMAND} -E create_symlink "${WEB_NODE_MODULES_DIR}"
      "${CMAKE_BINARY_DIR}/node_modules"
    RESULT_VARIABLE _web_node_modules_link_result)
  if(NOT _web_node_modules_link_result EQUAL 0)
    message(
      WARNING "Could not link web node_modules into the WASM build directory")
  endif()
endif()

set(GENERATED_FONT_FILE "${PARENT_BUILD_DIR}/generated/data/fonts/default.c")
set(GENERATED_FONT_MATRIX_FILE
    "${PARENT_BUILD_DIR}/generated/data/fonts/matrix_resurrected.c")

# Fonts are guaranteed to exist because Fonts.cmake generates them at configure
# time
# before WASM configure runs (fonts are a dependency of WASM build)
set(GENERATED_FONT_SRC "${GENERATED_FONT_FILE}" "${GENERATED_FONT_MATRIX_FILE}")
message(STATUS "WASM: Using generated font at ${GENERATED_FONT_FILE}")

# Library source files common to both mirror and client modes
set(LIB_SRC_COMMON
    ${CMAKE_CURRENT_SOURCE_DIR}/common/errors.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/session/frame_validation.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/session/av_state.c
    # Core
    ${LIB_ROOT}/common.c
    ${LIB_ROOT}/asciichat_errno.c
    ${LIB_ROOT}/buffer.c
    ${LIB_ROOT}/video/ascii/rle.c
    # Options system
    ${LIB_ROOT}/options/colorscheme.c
    ${LIB_ROOT}/options/options.c
    ${LIB_ROOT}/options/common.c
    ${LIB_ROOT}/options/enums.c
    ${LIB_ROOT}/options/strings.c
    ${LIB_ROOT}/options/rcu.c
    ${LIB_ROOT}/options/help_api.c
    ${LIB_ROOT}/options/config.c
    ${LIB_ROOT}/options/parsing/parsers.c
    ${LIB_ROOT}/options/parsing/validation.c
    ${LIB_ROOT}/options/registry/audio.c
    ${LIB_ROOT}/options/registry/configuration.c
    ${LIB_ROOT}/options/registry/core.c
    ${LIB_ROOT}/options/registry/database.c
    ${LIB_ROOT}/options/registry/debug.c
    ${LIB_ROOT}/options/registry/display.c
    ${LIB_ROOT}/options/registry/general.c
    ${LIB_ROOT}/options/registry/logging.c
    ${LIB_ROOT}/options/registry/media.c
    ${LIB_ROOT}/options/registry/metadata.c
    ${LIB_ROOT}/options/registry/mode_defaults.c
    ${LIB_ROOT}/options/registry/network.c
    ${LIB_ROOT}/options/registry/public_api.c
    ${LIB_ROOT}/options/registry/registry.c
    ${LIB_ROOT}/options/registry/security.c
    ${LIB_ROOT}/options/registry/terminal.c
    ${LIB_ROOT}/options/registry/webcam.c
    # Crypto (needed for logging headers)
    ${LIB_ROOT}/crypto/crypto.c
    ${LIB_ROOT}/crypto/record.c
    ${LIB_ROOT}/crypto/rekey.c
    ${LIB_ROOT}/crypto/session.c
    ${LIB_ROOT}/crypto/policy.c
    # Video processing (needed by logging and config systems)
    ${LIB_ROOT}/video/ascii/ascii.c
    ${LIB_ROOT}/video/terminal/ansi.c
    ${LIB_ROOT}/video/rgba/color_filter.c
    ${LIB_ROOT}/video/rgba/video_frame.c
    ${LIB_ROOT}/video/ascii/palette.c
    ${LIB_ROOT}/video/ascii/output_buffer.c
    ${LIB_ROOT}/video/ascii/sgr.c
    ${LIB_ROOT}/video/ascii/render/render.c
    ${LIB_ROOT}/video/ascii/render/common.c
    ${LIB_ROOT}/video/ascii/render/luminance.c
    ${LIB_ROOT}/video/ascii/render/glyph.c
    # ${LIB_ROOT}/video/ascii/render/braille.c # Archived renderer experiment
    ${LIB_ROOT}/video/ascii/stabilize.c
    ${LIB_ROOT}/video/ascii/simd/cells.c
    ${LIB_ROOT}/video/ascii/simd/dispatch.c
    ${LIB_ROOT}/video/ascii/common.c
    ${LIB_ROOT}/video/ascii/scalar/background.c
    ${LIB_ROOT}/video/ascii/scalar/foreground.c
    ${LIB_ROOT}/video/ascii/scalar/halfblock.c
    # Utilities (minimal set needed by options)
    ${LIB_ROOT}/util/flow_control.c
    ${LIB_ROOT}/util/string.c
    ${LIB_ROOT}/util/utf8.c
    ${LIB_ROOT}/util/display.c
    ${LIB_ROOT}/util/env.c
    ${LIB_ROOT}/util/pcre2.c
    ${LIB_ROOT}/util/random.c
    ${LIB_ROOT}/util/time.c
    ${LIB_ROOT}/util/path.c
    ${LIB_ROOT}/util/url.c
    ${LIB_ROOT}/util/ip.c
    ${LIB_ROOT}/util/parsing.c
    ${LIB_ROOT}/util/fps.c
    # Discovery (for session string validation)
    ${LIB_ROOT}/discovery/strings.c
    ${LIB_ROOT}/discovery/adjectives.c
    ${LIB_ROOT}/discovery/nouns.c
    ${LIB_ROOT}/discovery/client_name.c
    # Debug/naming (required by crypto handshake and other modules)
    ${LIB_ROOT}/debug/named.c
    ${LIB_ROOT}/debug/stats.c
    ${LIB_ROOT}/debug/errno.c
    ${LIB_ROOT}/debug/debug_helpers.c
    ${LIB_ROOT}/debug/mutex.c
    # Platform implementations are supplied by the linked libplatform target.
    # Logging (real logging system with full header formatting)
    ${LIB_ROOT}/log/log.c
    ${LIB_ROOT}/log/format.c
    ${LIB_ROOT}/log/colorize.c
    ${LIB_ROOT}/log/named.c
    ${LIB_ROOT}/log/grep.c
    ${LIB_ROOT}/log/search.c
    ${LIB_ROOT}/log/io.c
    ${LIB_ROOT}/log/wasm.c
    ${LIB_ROOT}/log/asan.c
    # Debug/memory tracking (sync/mutex/atomic debugging excluded for WASM)
    # Terminal abstraction is supplied by the linked libplatform WASM backend.
    # Media source handling (webcam, files, URLs)
    ${LIB_ROOT}/media/source.c
    ${LIB_ROOT}/media/yt_dlp.c
    # Video/image handling (needed by webcam and ffmpeg backends)
    ${LIB_ROOT}/video/rgba/image.c
    ${LIB_ROOT}/video/anim/test_pattern.c
    # Shared session UI; scheduling and media side effects belong to the browser
    # host.
    ${LIB_ROOT}/tui/session.c
    ${LIB_ROOT}/tui/status.c
    ${LIB_ROOT}/tui/session_status.c
    ${LIB_ROOT}/tui/terminal_screen.c
    ${LIB_ROOT}/tui/session_input.c
    ${LIB_ROOT}/tui/session_help.c
    ${LIB_ROOT}/tui/session_splash.c
    ${LIB_ROOT}/tui/reconnect.c
    ${LIB_ROOT}/tui/invitation.c
    ${LIB_ROOT}/tui/too_small.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/session/log_buffer.c
    ${LIB_ROOT}/ui/output.c
    ${LIB_ROOT}/ui/text.c
    ${LIB_ROOT}/ui/popup.c
    ${LIB_ROOT}/ui/help_menu.c
    ${LIB_ROOT}/ui/viewport.c
    ${LIB_ROOT}/ui/selectable_list.c
    ${LIB_ROOT}/ui/scrollbar.c
    ${LIB_ROOT}/ui/table.c
    ${LIB_ROOT}/ui/buttons.c
    ${LIB_ROOT}/ui/layout.c
    ${LIB_ROOT}/ui/input.c
    ${LIB_ROOT}/ui/progress.c
    ${LIB_ROOT}/tui/shortcuts.c
    ${LIB_ROOT}/ui/frame_buffer.c
    ${LIB_ROOT}/ui/fps_counter.c
    ${LIB_ROOT}/stats/stats.c
    ${LIB_ROOT}/stats/descriptors.c
    # Video animations (used by display.c in both mirror and client modes)
    ${LIB_ROOT}/video/anim/digital_rain.c
    ${LIB_ROOT}/video/anim/controller.c)

# Mirror-specific sources (not needed by client mode)
set(LIB_SRC_MIRROR_ONLY
    ${LIB_ROOT}/util/aspect_ratio.c # Video scaling - mirror only
    ${LIB_ROOT}/audio/visualization.c ${LIB_ROOT}/audio/spectral.c
    ${LIB_ROOT}/video/anim/waveform.c ${LIB_ROOT}/video/anim/fft.c)

# Client-specific sources (crypto + network)
set(LIB_SRC_CLIENT_CRYPTO
    ${LIB_ROOT}/crypto/handshake/common.c
    ${LIB_ROOT}/crypto/handshake/client.c
    ${LIB_ROOT}/crypto/handshake/server.c
    ${LIB_ROOT}/crypto/regex.c
    ${LIB_ROOT}/crypto/ed25519.c
    ${LIB_ROOT}/crypto/ssh/ssh_keys.c
    ${LIB_ROOT}/crypto/gpg/openpgp.c
    ${LIB_ROOT}/crypto/gpg/gpg_keys.c
    ${LIB_ROOT}/crypto/sha1.c)

set(LIB_SRC_CLIENT_NETWORK
    ${LIB_ROOT}/network/network.c
    ${LIB_ROOT}/network/packet/packet.c
    ${LIB_ROOT}/network/packet/parsing.c
    ${LIB_ROOT}/network/crc32.c
    ${LIB_ROOT}/network/compression.c
    ${LIB_ROOT}/network/errors.c
    ${LIB_ROOT}/network/frame_validator.c
    ${LIB_ROOT}/network/acip/send.c
    ${LIB_ROOT}/network/acip/traffic.c
    ${LIB_ROOT}/network/acip/prepare.c
    ${LIB_ROOT}/network/acip/security.c
    ${LIB_ROOT}/network/browser/transport.c
    ${LIB_ROOT}/network/browser/client.c
    ${LIB_ROOT}/network/browser/session.c)

# Common WASM abstraction layer (shared between mirror and client)
set(COMMON_WEB_SRC
    ${CMAKE_CURRENT_SOURCE_DIR}/common/font.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/capture.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/update_banner.c)

# Compile shared lib sources once for both WASM targets (OBJECT library)
add_library(
  wasm-common
  OBJECT
    # Debug features are not available in WASM environment
    ${COMMON_WEB_SRC}
    ${PLATFORM_SRC}
    ${ASCIICHAT_WASM_STUBS}
    ${LIB_SRC_COMMON}
    ${WASM_RENDERER_SRC}
    ${GENERATED_FONT_SRC})

add_dependencies(wasm-common ascii-chat-template)

# Ensure font generation happens before compiling wasm-common
if(TARGET generate_fonts)
  add_dependencies(wasm-common generate_fonts)
endif()

# Apply EMSCRIPTEN_BUILD only to WASM targets (not globally)
target_compile_definitions(
  wasm-common
  PRIVATE __EMSCRIPTEN__ EMSCRIPTEN_BUILD=1)

# Enable Emscripten's pthread and WASM SIMD support across all shared renderers
target_compile_options(wasm-common PRIVATE -pthread -msimd128
                                           "$<$<CONFIG:Release>:-O3>")
# Suppress regparm attribute errors from system pthread.h in Emscripten builds
target_compile_options(wasm-common PRIVATE -Wno-error -Qunused-arguments)
target_link_options(
  wasm-common
  PRIVATE -pthread -sPTHREAD_POOL_SIZE=4 -Wno-error=pthreads-mem-growth)

# Add FreeType support via the Emscripten port
if(DEFINED EMSCRIPTEN)
  target_compile_options(wasm-common PRIVATE -sUSE_FREETYPE=1)
  target_link_options(wasm-common PRIVATE -sUSE_FREETYPE=1)
endif()

# Link dependencies using output variables from cmake/deps/*.cmake
# These are set by Libsodium.cmake, PCRE2.cmake, Libvterm.cmake, etc.

add_dependencies(wasm-common generate_version)
target_link_libraries(wasm-common PUBLIC icu)
target_link_libraries(wasm-common PUBLIC ${ASCIICHAT_LIBPLATFORM_TARGET})

target_link_libraries(
  wasm-common
  PRIVATE utf8proc libsodium pcre2 vterm libflags::libflags)

# Live H.264 and HEVC use browser WebCodecs outside the Emscripten modules.

# Apply sanitizers
apply_sanitizers_to_target(wasm-common)

set(WEB_SRC_FACE_FOLLOW ${LIB_ROOT}/video/face_follow.c)
include(${_cmake_dir}/deps/FaceDetection.cmake)

# Create WASM mirror module
add_executable(
  mirror-web
  ${WEB_SRC_MIRROR}
  ${CMAKE_CURRENT_SOURCE_DIR}/platform/stubs/mirror_socket.c
  ${LIB_ROOT}/wasm/stubs/mirror_audio.c
  ${LIB_ROOT}/wasm/stubs/mirror_h265_encoder.c
  ${LIB_ROOT}/wasm/stubs/mirror_network.c
  ${LIB_ROOT}/wasm/stubs/mirror_thread_pool.c
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/session_ui.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/mirror_session.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/terminal_renderer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/face.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/test_pattern.cpp
  ${LIB_SRC_MIRROR_ONLY}
  ${WEB_SRC_FACE_FOLLOW})
ascii_chat_add_face_detector(mirror-web)
target_compile_features(mirror-web PRIVATE cxx_std_17)

# Apply EMSCRIPTEN_BUILD and mode-specific define
target_compile_definitions(mirror-web PRIVATE __EMSCRIPTEN__ EMSCRIPTEN_BUILD=1)

# Enable Emscripten's pthread support and SIMD for video processing
target_compile_options(mirror-web PRIVATE -pthread -msimd128 -sUSE_FREETYPE=1
                                          "$<$<CONFIG:Release>:-O3>")
target_link_options(
  mirror-web
  PRIVATE
    -pthread "-sPTHREAD_POOL_SIZE=Module['pthreadPoolSize']??4"
    -Wno-error=pthreads-mem-growth -sUSE_FREETYPE=1)

# Link dependencies with explicit library paths for wasm-ld

target_link_libraries(
  mirror-web
  PRIVATE
    wasm-common
    icu
    utf8proc
    libsodium
    pcre2
    fftw-float
    vterm)

# Apply sanitizers
apply_sanitizers_to_target(mirror-web)

# Source files for WASM client entry point
# The browser schedules the shared session host's packet and video steps.
# Native client entry points and their blocking main loops remain excluded.
set(WEB_SRC_CLIENT
    # Local file previews share the mirror frame converter.
    ${CMAKE_CURRENT_SOURCE_DIR}/mirror.c
    ${LIB_ROOT}/audio/visualization.c
    ${LIB_ROOT}/video/anim/waveform.c
    ${LIB_ROOT}/video/anim/fft.c
    ${LIB_ROOT}/audio/processor.c
    ${LIB_ROOT}/audio/format.c
    ${LIB_ROOT}/audio/effects.c
    ${LIB_ROOT}/audio/spectral.c
    ${CMAKE_CURRENT_SOURCE_DIR}/main_wasm.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../common/session/host.c
    ${LIB_ROOT}/network/acip/server.c
    ${LIB_ROOT}/network/acip/settings.c
    ${LIB_ROOT}/network/acip/acds_client.c
    ${LIB_ROOT}/network/consensus/election.c
    ${LIB_ROOT}/network/consensus/handoff.c
    ${LIB_ROOT}/audio/opus.c
    ${LIB_ROOT}/ringbuffer.c
    ${LIB_ROOT}/util/aspect_ratio.c)

# Create WASM client module
add_executable(
  client-web
  ${WEB_SRC_CLIENT}
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/session_ui.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/mirror_session.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/terminal_renderer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/face.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/test_pattern.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/audio.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/browser_session.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/networking.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/key_parser.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/av_state.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/discovery.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/session_host.cpp
  ${LIB_SRC_CLIENT_CRYPTO}
  ${LIB_SRC_CLIENT_NETWORK}
  ${WEB_SRC_FACE_FOLLOW})
ascii_chat_add_face_detector(client-web)
target_compile_features(client-web PRIVATE cxx_std_17)

# Apply EMSCRIPTEN_BUILD and mode-specific define
target_compile_definitions(client-web PRIVATE __EMSCRIPTEN__ EMSCRIPTEN_BUILD=1)

# Enable Emscripten's pthread support and FreeType, add library search paths
target_compile_options(client-web PRIVATE -pthread -sUSE_FREETYPE=1)
target_link_options(
  client-web
  PRIVATE
    -pthread "-sPTHREAD_POOL_SIZE=Module['pthreadPoolSize']??4"
    -Wno-error=pthreads-mem-growth -sUSE_FREETYPE=1)

# Add library search paths if needed

# Link dependencies for client mode
target_link_libraries(
  client-web
  PRIVATE
    wasm-common
    icu
    utf8proc
    fftw-float
    libsodium
    pcre2
    opus
    rnnoise
    zstd
    vterm)

# Apply sanitizers
apply_sanitizers_to_target(client-web)

# Both site modules expose the same caption API. The caption worker can create
# its own instance of either module without initializing video or networking.
include(${_cmake_dir}/deps/Whisper.cmake)
asciichat_add_bundled_whisper()
foreach(_caption_target IN ITEMS mirror-web client-web)
  target_sources(
    ${_caption_target}
    PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/bindings/captions.c
      ${LIB_ROOT}/audio/captions/agreement.c ${LIB_ROOT}/audio/captions/stream.c
      ${LIB_ROOT}/audio/captions/whisper.c)
  target_link_libraries(${_caption_target} PRIVATE whisper)
endforeach()

# Embind is the JavaScript API. The caption worker also uses the current heap
# views and UTF-8 helpers to move model weights, PCM, and text across the
# boundary.
set(EXPORTED_RUNTIME_METHODS_CSV "HEAPU8,FS,HEAPF32,UTF8ToString,stringToUTF8")

# Emscripten's threaded modules contain passive TLS initialization segments.
# Pack their zero ranges into memory.fill operations rather than embedding
# large zero-filled buffers in every module. Emscripten supplies Binaryen's
# zero-filled-memory assumption for these non-side-module links.
set(ASCII_WEB_MEMORY_PACKING "-sBINARYEN_EXTRA_PASSES=memory-packing")

# Emscripten writes declarations as a side effect of linking. Ninja must know
# about them so a missing declaration causes the link to run again.
add_custom_command(
  TARGET mirror-web
  POST_BUILD
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/mirror-bindings.d.ts"
  COMMAND ${CMAKE_COMMAND} -E true)
add_custom_command(
  TARGET client-web
  POST_BUILD
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/client-bindings.d.ts"
  COMMAND ${CMAKE_COMMAND} -E true)

target_link_options(
  mirror-web
  PRIVATE
    -lembind
    --emit-tsd
    "${CMAKE_CURRENT_BINARY_DIR}/mirror-bindings.d.ts"
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    "-sEXPORT_NAME=MirrorModule"
    "-sEXPORTED_FUNCTIONS=['_malloc','_free']"
    "-sEXPORTED_RUNTIME_METHODS=${EXPORTED_RUNTIME_METHODS_CSV}"
    -sENVIRONMENT=web,worker
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=32MB
    -sMAXIMUM_MEMORY=1GB
    -sSTACK_SIZE=2097152
    -sUSE_WEBGL2=1
    -sFULL_ES2=1
    -sGL_ENABLE_GET_PROC_ADDRESS=1
    "$<$<NOT:$<CONFIG:Release>>:-sASSERTIONS=1>"
    -msimd128
    -O3
    ${ASCII_WEB_MEMORY_PACKING}
    --no-entry
    -Wno-js-compiler
    -Wno-pthreads-mem-growth)

target_link_options(
  client-web
  PRIVATE
    -lembind
    --emit-tsd
    "${CMAKE_CURRENT_BINARY_DIR}/client-bindings.d.ts"
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    "-sEXPORT_NAME=ClientModule"
    "-sEXPORTED_FUNCTIONS=['_malloc','_free']"
    "-sEXPORTED_RUNTIME_METHODS=${EXPORTED_RUNTIME_METHODS_CSV}"
    -sENVIRONMENT=web,worker
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=32MB
    -sMAXIMUM_MEMORY=1GB
    -sSTACK_SIZE=2097152
    -sUSE_WEBGL2=1
    -sFULL_ES2=1
    -sGL_ENABLE_GET_PROC_ADDRESS=1
    "$<$<NOT:$<CONFIG:Release>>:-sASSERTIONS=1>"
    -msimd128
    -O3
    ${ASCII_WEB_MEMORY_PACKING}
    --no-entry
    -Wno-js-compiler
    -Wno-pthreads-mem-growth)

# Standalone browser key parser. Share the same C parser and error stack as the
# client.
add_executable(crypto-web ${CMAKE_CURRENT_SOURCE_DIR}/bindings/key_parser.cpp
               ${LIB_ROOT}/network/browser/client.c ${LIB_SRC_CLIENT_CRYPTO})
target_compile_features(crypto-web PRIVATE cxx_std_17)
target_compile_definitions(crypto-web PRIVATE __EMSCRIPTEN__ EMSCRIPTEN_BUILD=1)
target_compile_options(crypto-web PRIVATE -pthread -msimd128 -sUSE_FREETYPE=1
                                          "$<$<CONFIG:Release>:-O3>")
target_link_libraries(
  crypto-web
  PRIVATE
    wasm-common
    icu
    utf8proc
    fftw-float
    libsodium
    pcre2
    opus
    rnnoise
    zstd
    vterm
    ${ASCIICHAT_LIBPLATFORM_TARGET})
target_link_options(
  crypto-web
  PRIVATE
    -pthread
    "-sPTHREAD_POOL_SIZE=0"
    -sUSE_FREETYPE=1
    -lembind
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    "-sEXPORT_NAME=CryptoModule"
    "-sEXPORTED_FUNCTIONS=[]"
    "-sEXPORTED_RUNTIME_METHODS=FS"
    -sENVIRONMENT=web,worker
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=32MB
    -sMAXIMUM_MEMORY=128MB
    -sSTACK_SIZE=2097152
    -msimd128
    -O3
    ${ASCII_WEB_MEMORY_PACKING}
    --no-entry
    -Wno-js-compiler
    -Wno-pthreads-mem-growth)
set_target_properties(crypto-web PROPERTIES OUTPUT_NAME "crypto")
apply_sanitizers_to_target(crypto-web)

# Set output names to match target names
set_target_properties(mirror-web PROPERTIES OUTPUT_NAME "mirror")
set_target_properties(client-web PROPERTIES OUTPUT_NAME "client")

# Copy outputs to web/src/wasm/dist/ (so Vite can import them)
if(BUILD_WEB)
  add_custom_command(
    TARGET mirror-web
    POST_BUILD
    COMMAND
      ${CMAKE_COMMAND} -E make_directory
      ${CMAKE_SOURCE_DIR}/../../web/web/src/wasm/dist
    COMMAND
      ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_BINARY_DIR}/mirror.js
      ${CMAKE_CURRENT_BINARY_DIR}/mirror.wasm
      ${CMAKE_SOURCE_DIR}/../../web/web/src/wasm/dist/
    COMMENT "Copying mirror WASM files to web/src/wasm/dist/")

  add_custom_command(
    TARGET client-web
    POST_BUILD
    COMMAND
      ${CMAKE_COMMAND} -E make_directory
      ${CMAKE_SOURCE_DIR}/../../web/web/src/wasm/dist
    COMMAND
      ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_BINARY_DIR}/client.js
      ${CMAKE_CURRENT_BINARY_DIR}/client.wasm
      ${CMAKE_SOURCE_DIR}/../../web/web/src/wasm/dist/
    COMMENT "Copying client WASM files to web/src/wasm/dist/")

  add_custom_target(
    web
    DEPENDS mirror-web client-web
    COMMENT "All WASM modules built")
endif()

# Enable SIMD at compilation, not only linking, for the pixel compositor.
set_source_files_properties(
  "${LIB_ROOT}/media/render/terminal.c"
  PROPERTIES COMPILE_OPTIONS "-msimd128")

if(EMSCRIPTEN)
  enable_testing()
  add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/wasm/dependencies"
    "${CMAKE_CURRENT_BINARY_DIR}/tests/dependencies"
    EXCLUDE_FROM_ALL)
endif()

# Standalone embeddable renderer. Its artifacts stay in the build tree until
# the npm package copies them into its ignored dist directory.
add_executable(
  renderer-web
  ${CMAKE_CURRENT_SOURCE_DIR}/common/opts.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/frame.cpp
  ${WEB_SRC_MIRROR}
  ${CMAKE_CURRENT_SOURCE_DIR}/../../web/packages/ascii-chat/native/renderer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/terminal_renderer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bindings/test_pattern.cpp
  ${LIB_SRC_MIRROR_ONLY})
target_compile_features(renderer-web PRIVATE cxx_std_17)
target_compile_definitions(
  renderer-web
  PRIVATE __EMSCRIPTEN__ EMSCRIPTEN_BUILD=1)
target_compile_options(renderer-web PRIVATE -pthread -msimd128 -sUSE_FREETYPE=1
                                            "$<$<CONFIG:Release>:-O3>")
target_link_libraries(
  renderer-web
  PRIVATE
    wasm-common
    icu
    utf8proc
    libsodium
    pcre2
    fftw-float
    vterm)
add_custom_command(
  TARGET renderer-web
  POST_BUILD
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/renderer-bindings.d.ts"
  COMMAND ${CMAKE_COMMAND} -E true)
target_link_options(
  renderer-web
  PRIVATE
    --emit-tsd
    "${CMAKE_CURRENT_BINARY_DIR}/renderer-bindings.d.ts"
    -pthread
    "-sPTHREAD_POOL_SIZE=Module['pthreadPoolSize']??4"
    -Wno-error=pthreads-mem-growth
    -sUSE_FREETYPE=1
    -lembind
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    "-sEXPORT_NAME=RendererModule"
    "-sEXPORTED_FUNCTIONS=[]"
    "-sEXPORTED_RUNTIME_METHODS=HEAPU8,FS"
    -sENVIRONMENT=web,worker
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=32MB
    -sMAXIMUM_MEMORY=128MB
    -sSTACK_SIZE=2097152
    "$<$<NOT:$<CONFIG:Release>>:-sASSERTIONS=1>"
    -msimd128
    -O3
    ${ASCII_WEB_MEMORY_PACKING}
    --no-entry
    -Wno-js-compiler
    -Wno-pthreads-mem-growth)
set_target_properties(renderer-web PROPERTIES OUTPUT_NAME "renderer")
apply_sanitizers_to_target(renderer-web)

# All three --emit-tsd links use the same workspace TypeScript executable.
if(EMSCRIPTEN)
  foreach(_web_wasm_target IN ITEMS mirror-web client-web renderer-web)
    set_property(
      TARGET ${_web_wasm_target}
      PROPERTY
        RULE_LAUNCH_LINK
        "\"${CMAKE_COMMAND}\" -E env --modify \"PATH=path_list_prepend:${WEB_NODE_MODULES_DIR}/.bin\" --"
    )
  endforeach()
endif()

target_sources(
  mirror-web
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/common/opts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/bindings/frame.cpp)
target_sources(
  client-web
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/common/opts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/bindings/frame.cpp)

# Embind requires C++17 even when a dependency defaults to an older standard.
foreach(
  _wasm_binding_target
  IN
  ITEMS
  wasm-common
  mirror-web
  client-web
  renderer-web
  crypto-web)
  target_compile_features(${_wasm_binding_target} PRIVATE cxx_std_17)
endforeach()

# The platform implementation is a static library; link it explicitly into
# each Emscripten entry point so its object files are retained by wasm-ld.
target_link_libraries(client-web PRIVATE ${ASCIICHAT_LIBPLATFORM_TARGET})
target_link_libraries(mirror-web PRIVATE ${ASCIICHAT_LIBPLATFORM_TARGET})
target_link_libraries(renderer-web PRIVATE ${ASCIICHAT_LIBPLATFORM_TARGET})

# This file is configured as a separate CMake project for Emscripten, so the
# native project cannot finalize these targets in its own directory scope.
# Reuse the repository's Recast integration with the host executable that the
# native configure already built. The transformer must run on the host; it
# must never be compiled as an Emscripten target.
if(EMSCRIPTEN AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  if(NOT RECAST_SOURCE_ROOT
     OR NOT RECAST_NATIVE_BINARY OR NOT EXISTS "${RECAST_NATIVE_BINARY}")
    message(
      FATAL_ERROR
        "The native project must provide an existing RECAST_SOURCE_ROOT and RECAST_NATIVE_BINARY"
    )
  endif()

  set(RECAST_SOURCE_DIRS "include;lib;src;tests"
      CACHE STRING "Source directories relative to RECAST_SOURCE_ROOT")
  set(RECAST_TOOL_ROOT "${RECAST_SOURCE_ROOT}/deps/recast"
      CACHE PATH "Root of the repository Recast integration")

  if(NOT TARGET recast)
    add_executable(recast IMPORTED GLOBAL)
    set_target_properties(
      recast
      PROPERTIES IMPORTED_LOCATION "${RECAST_NATIVE_BINARY}")
  endif()
  include("${RECAST_TOOL_ROOT}/Recast.cmake")
  if(CMAKE_HOST_WIN32)
    # Emscripten sets UNIX for the target, but Windows find.exe is not POSIX
    # find.
    set(_recast_find "")
  endif()

  set(_ascii_wasm_defer_targets wasm-common mirror-web client-web renderer-web
      crypto-web)
  # Recast reads the compile database through host libclang. Expose the
  # Emscripten driver's builtin headers as well as its target sysroot.
  execute_process(
    COMMAND "${CMAKE_C_COMPILER}" -print-resource-dir
    OUTPUT_VARIABLE _wasm_resource_dir OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
  file(TO_CMAKE_PATH "${_wasm_resource_dir}" _wasm_resource_dir)
  foreach(_wasm_target IN LISTS _ascii_wasm_defer_targets)
    # The bindings wrap C headers in extern "C". Load the C++ atomic
    # templates before any of those headers can bring them into that scope.
    target_compile_options(
      ${_wasm_target}
      PRIVATE
        "-resource-dir=${_wasm_resource_dir}"
        "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include libplatform/atomic.h>")
  endforeach()
  # Recast parses sources before compilation, including the generated protocol
  # version header used by the browser ACIP transport.
  foreach(_target IN LISTS _ascii_wasm_defer_targets)
    add_dependencies(${_target} generate_version)
  endforeach()
  recast_targets(${_ascii_wasm_defer_targets})
  # Defer parses headers before compiling, so libsodium's generated headers
  # must exist before any scan or transformation can run on a clean build.
  get_property(_wasm_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
  foreach(_wasm_target IN LISTS _wasm_targets)
    if(
      LIBSODIUM_BUILD_TARGET
      AND
      TARGET
      "${LIBSODIUM_BUILD_TARGET}"
      AND
      _wasm_target
      MATCHES
      "^(defer-|recast-)")
      add_dependencies(${_wasm_target} "${LIBSODIUM_BUILD_TARGET}")
    endif()
  endforeach()
endif()
