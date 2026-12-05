# src/ - Application mode entry points

set(APP_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/main.c
    # Server mode
    ${CMAKE_CURRENT_SOURCE_DIR}/server/main.c
    ${CMAKE_CURRENT_SOURCE_DIR}/server/client.c
    ${CMAKE_CURRENT_SOURCE_DIR}/server/connections.c
    ${CMAKE_CURRENT_SOURCE_DIR}/server/protocol.c
    ${CMAKE_CURRENT_SOURCE_DIR}/server/stream.c
    ${CMAKE_CURRENT_SOURCE_DIR}/server/render.c
    ${CMAKE_CURRENT_SOURCE_DIR}/server/stats.c
    # Client mode
    ${CMAKE_CURRENT_SOURCE_DIR}/client/main.c
    ${CMAKE_CURRENT_SOURCE_DIR}/client/connection.c
    ${CMAKE_CURRENT_SOURCE_DIR}/client/server.c
    ${CMAKE_CURRENT_SOURCE_DIR}/client/protocol_adapter.c
    ${CMAKE_CURRENT_SOURCE_DIR}/client/crypto.c
    ${CMAKE_CURRENT_SOURCE_DIR}/client/display.c
    ${CMAKE_CURRENT_SOURCE_DIR}/client/capture.c
    ${CMAKE_CURRENT_SOURCE_DIR}/client/audio.c
    ${CMAKE_CURRENT_SOURCE_DIR}/client/keepalive.c
    ${CMAKE_CURRENT_SOURCE_DIR}/client/webrtc.c
    # MCP rendering server
    ${CMAKE_CURRENT_SOURCE_DIR}/mcp-server/main.c
    ${CMAKE_CURRENT_SOURCE_DIR}/mcp-server/request.c
    ${CMAKE_CURRENT_SOURCE_DIR}/mcp-server/protocol.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/http_renderer_process.c
    ${CMAKE_CURRENT_SOURCE_DIR}/mcp-server/stdio.c
    ${CMAKE_CURRENT_SOURCE_DIR}/mcp-server/http.c
    ${CMAKE_CURRENT_SOURCE_DIR}/mcp-server/downloads.c
    # Public image-to-ASCII HTTP API
    ${CMAKE_CURRENT_SOURCE_DIR}/api-server/main.c
    # Mirror mode
    ${CMAKE_CURRENT_SOURCE_DIR}/mirror/main.c
    # Discovery-service mode
    ${CMAKE_CURRENT_SOURCE_DIR}/discovery-service/main.c
    ${CMAKE_CURRENT_SOURCE_DIR}/discovery-service/server.c
    ${CMAKE_CURRENT_SOURCE_DIR}/discovery-service/signaling.c
    # Discovery mode
    ${CMAKE_CURRENT_SOURCE_DIR}/discovery/main.c
    # H.265 codec session layer
    ${CMAKE_CURRENT_SOURCE_DIR}/session/h265/server.c
    ${CMAKE_CURRENT_SOURCE_DIR}/session/h265/client.c)

set(APP_SRCS ${APP_SRCS} PARENT_SCOPE)
# =============================================================================
# Executables Module
# =============================================================================
# This module creates the main executable target
#
# Prerequisites:
#   - All libraries must be created (via Libraries.cmake)
#   - Platform detection complete
#   - USE_MIMALLOC, USE_MUSL known
#
# Outputs:
#   - ascii-chat executable target (only if BUILD_EXECUTABLES is ON)
# =============================================================================

# Unified binary with both server and client modes
# Gated behind BUILD_EXECUTABLES flag for cross-compilation (iOS, WASM, etc.)
if(NOT DEFINED BUILD_EXECUTABLES)
  set(BUILD_EXECUTABLES ON) # Default: build executables
endif()

if(BUILD_EXECUTABLES)
  add_executable(ascii-chat ${APP_SRCS})

  # Prefer the distribution ABI for system shared libraries at build/run time.
  # Homebrew may appear in the global prefix path, but its libuv can require a
  # newer glibc than the Ubuntu runner.
  if(UNIX AND NOT APPLE)
    # Do not let CMake derive a runpath from the host prefix path. In
    # particular, Homebrew's libuv must never outrank Ubuntu's libuv.
    set_target_properties(
      ascii-chat
      PROPERTIES
        SKIP_BUILD_RPATH TRUE BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH
        "$ORIGIN/../lib;/usr/local/ffmpeg-9.0.2/lib;/usr/lib/x86_64-linux-gnu;/usr/local/openssl-4.1.0/lib64;${ASCIICHAT_DEPS_CACHE_DIR}/gotel-Clang-Ninja/lib;${ASCIICHAT_DEPS_CACHE_DIR}/asciichat-ngtcp2-Ninja/lib;${ASCIICHAT_DEPS_CACHE_DIR}/asciichat-ngtcp2-Ninja/crypto/ossl;${ASCIICHAT_DEPS_CACHE_DIR}/asciichat-nghttp3-Ninja/lib"
    )
    target_link_options(
      ascii-chat
      PRIVATE
        "-Wl,-rpath,/usr/local/ffmpeg-9.0.2/lib"
        "-Wl,-rpath,/usr/local/openssl-4.1.0/lib64"
        "-Wl,-rpath,/usr/lib/x86_64-linux-gnu"
        "-Wl,-rpath,${ASCIICHAT_DEPS_CACHE_DIR}/gotel-Clang-Ninja/lib"
        "-Wl,-rpath,${ASCIICHAT_DEPS_CACHE_DIR}/asciichat-ngtcp2-Ninja/lib"
        "-Wl,-rpath,${ASCIICHAT_DEPS_CACHE_DIR}/asciichat-ngtcp2-Ninja/crypto/ossl"
        "-Wl,-rpath,${ASCIICHAT_DEPS_CACHE_DIR}/asciichat-nghttp3-Ninja/lib")
  endif()

  # PortAudio's static WDM-KS backend and the Windows SDK strmiids library both
  # provide the same COM GUID constants. Keep strmiids because FFmpeg requires
  # IID_ICodecAPI, and let lld resolve the equivalent duplicate definitions.
  if(
    WIN32
    AND
    NOT
    BUILD_SHARED_LIBS
    AND
    CMAKE_C_COMPILER_FRONTEND_VARIANT
    STREQUAL
    "MSVC")
    target_link_options(ascii-chat PRIVATE "LINKER:/force:multiple")
  endif()
  if(WIN32)
    target_sources(
      ascii-chat
      PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/windows_service.c)
    target_link_libraries(ascii-chat PRIVATE shell32 advapi32)
  endif()
  target_link_libraries(ascii-chat PRIVATE asciichat-core-dependencies)
  target_link_libraries(ascii-chat PRIVATE ${ASCIICHAT_LIBFLAGS_TARGET})
  target_link_libraries(ascii-chat PRIVATE asciichat-rnnoise)

  # Clang with compiler-rt does not always add the system unwinder when linking
  # static C++ dependencies such as WebRTC audio processing.
  if(UNIX AND NOT APPLE)
    if(ASCIICHAT_LLVM_LIBUNWIND)
      target_link_libraries(ascii-chat PRIVATE ${ASCIICHAT_LLVM_LIBUNWIND})
    endif()
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND NOT USE_MUSL)
      # Arch ships the GCC unwinder as libgcc_s.so.1 without an unversioned
      # development symlink, so find_library cannot discover it by filename.
      target_link_libraries(ascii-chat PRIVATE gcc_s)
    endif()
  endif()

  if(ASCIICHAT_ENABLE_UNITY_BUILDS)
    set_target_properties(ascii-chat PROPERTIES UNITY_BUILD ON)
  endif()

  if(ASCIICHAT_ENABLE_IPO)
    set_property(TARGET ascii-chat PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
  endif()

  # Link against the combined library instead of individual libraries
  # Ensure the combined library is built before linking
  # For Debug/Dev: shared library (DLL on Windows) - except musl which needs
  # static
  # For Release: static library (unless BUILD_SHARED_LIBS is ON)
  # Determine if we should use shared library linking
  # - USE_MUSL: always static (musl requires static linking)
  # - Linux Release (non-musl): static FFmpeg .a can't link into shared lib (PIC
  # issues on arm64)
  if(NOT BUILD_SHARED_LIBS OR USE_MUSL)
    target_compile_definitions(ascii-chat PRIVATE BUILDING_STATIC_LIB)
  endif()

  if(NOT BUILD_SHARED_LIBS AND NOT USE_MUSL AND APPLE)
    # macOS Release executables statically link the project archive and its
    # dependencies. Keep ascii-chat-shared as a separate development artifact.
    add_dependencies(ascii-chat build-ascii-chat-static-lib generate_version)
    target_link_libraries(ascii-chat PRIVATE ascii-chat-static OpenSSL::SSL)
    set_property(TARGET ascii-chat PROPERTY LINKER_LANGUAGE CXX)
  elseif(NOT BUILD_SHARED_LIBS OR USE_MUSL)
    # Static linking: link object libraries and the unified dependency
    # interface directly into the executable. This covers Linux release,
    # musl, and Windows release configurations.
    add_dependencies(ascii-chat generate_version)
    target_link_libraries(ascii-chat PRIVATE ascii-chat-runtime-objects)
    target_link_libraries(
      ascii-chat
      PRIVATE asciichat-core-dependencies asciichat-bearssl)

    if(WIN32)
      # Windows static release: link all dependencies directly
      target_link_libraries(
        ascii-chat
        PRIVATE
          asciichat-libsodium asciichat-opus asciichat-sqlite3 asciichat-pcre2
          asciichat-yyjson asciichat-portaudio)
      # zstd
      target_link_libraries(ascii-chat PRIVATE zstd::libzstd)
      # WebRTC audio processing (safe to link directly in Release - no ASan
      # conflict)
      target_link_libraries(ascii-chat PRIVATE asciichat-webrtc-aec3)
      # libdatachannel and its dependencies (static linking)
      target_link_libraries(ascii-chat PRIVATE asciichat-libdatachannel)
      target_link_libraries(ascii-chat PRIVATE OpenSSL::SSL OpenSSL::Crypto)
      # libwebsockets
      target_link_libraries(ascii-chat PRIVATE asciichat-libwebsockets)
      # FreeType and Fontconfig
      target_link_libraries(ascii-chat PRIVATE asciichat-freetype)
      if(TARGET asciichat-fontconfig)
        target_link_libraries(ascii-chat PRIVATE asciichat-fontconfig)
      endif()
      # vterm
      target_link_libraries(ascii-chat PRIVATE asciichat-vterm)
      # miniupnpc
      if(TARGET asciichat-miniupnpc)
        target_link_libraries(ascii-chat PRIVATE asciichat-miniupnpc)
        if(NATPMP_LIBRARY)
          target_include_directories(ascii-chat PRIVATE ${NATPMP_INCLUDE_DIR})
          target_link_libraries(ascii-chat PRIVATE ${NATPMP_LIBRARY})
        endif()
      endif()
      # mimalloc
      if(TARGET asciichat-mimalloc)
        target_link_libraries(ascii-chat PRIVATE asciichat-mimalloc)
      endif()
      # Windows system libraries
      target_link_libraries(
        ascii-chat
        PRIVATE
          ${WS2_32_LIB}
          ${USER32_LIB}
          ${ADVAPI32_LIB}
          ${DBGHELP_LIB}
          ${MF_LIB}
          ${MFPLAT_LIB}
          ${MFREADWRITE_LIB}
          ${MFUUID_LIB}
          ${OLE32_LIB}
          crypt32
          Winmm
          iphlpapi)
    endif()

    set_property(TARGET ascii-chat PROPERTY LINKER_LANGUAGE CXX)
  elseif(BUILD_SHARED_LIBS AND NOT USE_MUSL)
    add_dependencies(ascii-chat ascii-chat-shared generate_version)
    target_link_libraries(
      ascii-chat
      PRIVATE
        ascii-chat-shared ${ASCIICHAT_LIBPLATFORM_TARGET}
        ${ASCIICHAT_LIBFLAGS_TARGET})

    # Explicitly add system libraries when using shared library
    # The executable needs to link against the same dependencies as the shared
    # library
    if(WIN32)
      # Import library is in bin directory with the DLL
      target_link_directories(
        ascii-chat
        PRIVATE ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
      set(CORE_LIBS asciichat-core-dependencies)
      target_link_libraries(
        ascii-chat
        PRIVATE
          ${WS2_32_LIB}
          ${USER32_LIB}
          ${ADVAPI32_LIB}
          ${DBGHELP_LIB}
          ${MF_LIB}
          ${MFPLAT_LIB}
          ${MFREADWRITE_LIB}
          ${MFUUID_LIB}
          ${OLE32_LIB}
          crypt32
          Winmm # For timeBeginPeriod/timeEndPeriod
          iphlpapi
          ${CORE_LIBS})
      # Link BearSSL (required)
      target_link_libraries(ascii-chat PRIVATE asciichat-bearssl)
      # Link FFmpeg libraries
      target_link_libraries(ascii-chat PRIVATE asciichat-ffmpeg)
      # Note: On Windows, we do NOT link webrtc_audio_processing directly to the
      # executable.
      # The shared library (asciichat.dll) already links it, and direct C++
      # library linkage
      # would pull in MSVCP140D.dll as a direct dependency of the exe, causing
      # ASan bad-free
      # errors during process exit (iostream objects allocated before ASan hooks
      # are active).

      # Link mimalloc explicitly - the shared library links it PRIVATE so
      # symbols don't propagate
      if(TARGET asciichat-mimalloc)
        target_link_libraries(ascii-chat PRIVATE asciichat-mimalloc)
      endif()

      # Delay-load datachannel.dll to defer loading when it's not needed.
      # Note: We cannot delay-load asciichat.dll because the executable accesses
      # global variables (g_argc, g_argv) defined in the DLL, and delay-loading
      # only works for function calls, not variable access.
      if(CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        target_link_options(
          ascii-chat
          PRIVATE "LINKER:/DELAYLOAD:datachannel.dll")
        target_link_libraries(ascii-chat PRIVATE delayimp)
      endif()
    else()
      # Unix: Also need explicit dependencies when linking against shared
      # library
      set(CORE_LIBS asciichat-core-dependencies)
      target_link_libraries(ascii-chat PRIVATE ${CORE_LIBS})
      if(APPLE)
        target_link_libraries(
          ascii-chat
          PRIVATE "-framework SystemConfiguration")
      endif()
      # Link BearSSL (required)
      target_link_libraries(ascii-chat PRIVATE asciichat-bearssl)
      # Link against FFmpeg libraries (set by FFmpeg.cmake for all build types)
      if(TARGET asciichat-ffmpeg)
        target_link_libraries(ascii-chat PRIVATE asciichat-ffmpeg)
      endif()
      # Link WebRTC audio processing for echo cancellation
      if(TARGET asciichat-webrtc-aec3)
        target_link_libraries(ascii-chat PRIVATE asciichat-webrtc-aec3)
      endif()
      # Link mimalloc explicitly - the shared library links it PRIVATE so
      # symbols don't propagate
      if(TARGET asciichat-mimalloc)
        target_link_libraries(ascii-chat PRIVATE asciichat-mimalloc)
      endif()

      # Suppress linker warnings about duplicate debug symbols in libdatachannel
      # (libdatachannel embeds debug symbols with invalid timestamps - linker
      # warning only, not an error)
      if(APPLE)
        target_link_options(ascii-chat PRIVATE "-Wl,-w")
      endif()

      # Ensure C++ standard library is linked
      # Use CXX language for linking to automatically link C++ runtime
      set_property(TARGET ascii-chat PROPERTY LINKER_LANGUAGE CXX)
    endif()
  endif()
  # Ensure build directory takes precedence in rpath for Debug/Dev builds
  # This prevents conflicts with installed libraries in system directories
  # Skip for Release builds - they use static linking and shouldn't embed
  # developer paths
  # EXCEPTION: BUILD_SHARED_LIBS builds need rpath to find Homebrew LLVM's
  # libc++ and libunwind
  if((APPLE OR UNIX)
     AND NOT CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
    # Put our build/lib directory FIRST in the RPATH so it's searched before
    # system paths
    # Use $ORIGIN for relative paths to maintain portability
    if(APPLE)
      # macOS: Use @loader_path (relative to binary) for build directory
      set(_rpath_list "@loader_path/../lib")
    else()
      # Linux: Use $ORIGIN (relative to binary) for build directory
      set(_rpath_list "$ORIGIN/../lib")
    endif()

    if(CMAKE_BUILD_RPATH)
      list(APPEND _rpath_list ${CMAKE_BUILD_RPATH})
    endif()
    if(APPLE)
      list(APPEND _rpath_list "${HOMEBREW_PREFIX}/lib")
    endif()

    set_target_properties(
      ascii-chat
      PROPERTIES BUILD_RPATH "${_rpath_list}" SKIP_BUILD_RPATH FALSE)
  elseif(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$"
         AND BUILD_SHARED_LIBS)
    # Release builds with shared libraries (Homebrew) need rpath for dynamic
    # linking
    # Include:
    #   - @loader_path/../lib for libasciichat.dylib (relative to binary)
    #   - CMAKE_BUILD_RPATH for LLVM library paths (libc++, libunwind)
    #   - ${HOMEBREW_PREFIX}/lib for Homebrew-installed libraries on macOS
    if(APPLE)
      set(_install_rpath
          "@loader_path/../lib;${CMAKE_BUILD_RPATH};${HOMEBREW_PREFIX}/lib")
    else()
      set(_install_rpath "$ORIGIN/../lib;${CMAKE_BUILD_RPATH}")
    endif()
    set_target_properties(
      ascii-chat
      PROPERTIES
        BUILD_RPATH "${_install_rpath}" INSTALL_RPATH "${_install_rpath}"
        INSTALL_RPATH_USE_LINK_PATH FALSE)
    message(
      STATUS
        "ascii-chat using rpath for shared-library build: ${_install_rpath}")
  elseif(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
    # Release builds now use shared library (after OBJECT library
    # simplification)
    # Use relative rpath to avoid embedding developer paths in the binary
    # This satisfies the ValidatePaths.cmake security check
    if(APPLE)
      if(BUILD_SHARED_LIBS)
        set(_release_rpath
            "@loader_path/../lib;/usr/local/lib;${HOMEBREW_PREFIX}/lib")
      else()
        set(_release_rpath "@loader_path/../lib")
      endif()
      if(BUILD_SHARED_LIBS
         AND EXISTS "${HOMEBREW_PREFIX}/opt/llvm/lib/c++/libc++.1.dylib")
        list(APPEND _release_rpath "${HOMEBREW_PREFIX}/opt/llvm/lib/c++")
      endif()

      set_target_properties(
        ascii-chat
        PROPERTIES
          BUILD_RPATH
          "${_release_rpath}"
          INSTALL_RPATH
          "${_release_rpath}"
          INSTALL_RPATH_USE_LINK_PATH
          FALSE
          SKIP_RPATH
          FALSE)
      # Use explicit linker flags to enforce EXACTLY our RPATH paths
      target_link_options(
        ascii-chat
        PRIVATE "LINKER:-rpath,@loader_path/../lib")
      if(BUILD_SHARED_LIBS
         AND EXISTS "${HOMEBREW_PREFIX}/opt/llvm/lib/c++/libc++.1.dylib")
        target_link_options(
          ascii-chat
          PRIVATE "LINKER:-rpath,${HOMEBREW_PREFIX}/opt/llvm/lib/c++")
      endif()
      # Post-build: Remove any build-directory RPATH entries that CMake added
      # automatically
      # This handles the case where CMAKE_LIBRARY_OUTPUT_DIRECTORY gets added to
      # RPATH
      add_custom_command(
        TARGET ascii-chat
        POST_BUILD
        COMMAND
          bash ARGS -c
          "install_name_tool -delete_rpath '${CMAKE_LIBRARY_OUTPUT_DIRECTORY}' '$<TARGET_FILE:ascii-chat>' 2>/dev/null || true"
        COMMENT "Removing CMAKE_LIBRARY_OUTPUT_DIRECTORY from RPATH if present"
        VERBATIM)
    else()
      # For Release builds on Linux, copy custom FFmpeg libraries to build/lib
      # This allows relative RPATH ($ORIGIN/../lib) to find our custom FFmpeg
      # while passing security validation (no absolute developer paths in
      # binary)
      file(GLOB _ffmpeg_libs "${ASCIICHAT_DEPS_CACHE_DIR}/ffmpeg/lib/*.so*")
      foreach(_lib ${_ffmpeg_libs})
        add_custom_command(
          TARGET ascii-chat
          PRE_LINK
          COMMAND
            ${CMAKE_COMMAND} -E copy_if_different "${_lib}"
            "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/")
      endforeach()

      # Set RPATH to use relative path which will find our copied FFmpeg
      # Note: CMake interprets RPATH values and converts them to the linker
      # format
      # We need to escape the dollar sign as \$ORIGIN so CMake doesn't interpret
      # it
      set_target_properties(
        ascii-chat
        PROPERTIES
          BUILD_RPATH "\$ORIGIN/../lib" INSTALL_RPATH "\$ORIGIN/../lib"
          SKIP_BUILD_RPATH FALSE)
      message(
        STATUS
          "Release build: Copying FFmpeg libraries to ${CMAKE_LIBRARY_OUTPUT_DIRECTORY} and using relative RPATH"
      )
    endif()
  endif()

  # Include directories for executable (needed for version.h and other generated
  # headers)
  target_include_directories(
    ascii-chat
    PRIVATE $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated>)
  # Add src/common for session headers (allows #include "session/display.h"
  # style)
  target_include_directories(
    ascii-chat
    PRIVATE ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/lib)

  # Add mimalloc include directory for executable (needed for SAFE_MALLOC macros
  # in src/)

  # Apply sanitizers to executable
  apply_sanitizers_to_target(ascii-chat)

  # macOS Info.plist embedding (for client mode webcam access)
  if(PLATFORM_DARWIN AND EXISTS "${CMAKE_SOURCE_DIR}/Info.plist")
    set_target_properties(
      ascii-chat
      PROPERTIES
        LINK_FLAGS
        "-sectcreate __TEXT __info_plist ${CMAKE_SOURCE_DIR}/Info.plist")
    # Note: WebRTC library is cleaned by CMake to remove build tool objects with
    # duplicate
    # main() symbols. Any remaining undefined symbols (like CACurrentMediaTime
    # from video
    # capture code) are acceptable since that code won't be called in audio-only
    # builds.
  endif()

  # Add musl dependency if building with musl
  if(USE_MUSL)
    # Add dependencies on all musl libraries (they'll build automatically)
    # Note: Do NOT add ascii-chat-shared as a dependency - we'll link OBJECT
    # libraries directly
    add_dependencies(ascii-chat asciichat-alsa-musl asciichat-libsodium-musl
                     asciichat-libexecinfo-musl)

    # Link against musl-built static libraries from individual dependency
    # directories
    target_link_directories(
      ascii-chat
      PRIVATE
        ${ALSA_PREFIX}/lib ${LIBSODIUM_PREFIX}/lib ${LIBEXECINFO_PREFIX}/lib)
    # Note: -rdynamic is incompatible with -static and not needed for musl +
    # libexecinfo
    # Use lld linker for musl+LTO builds (handles LTO without gold plugin)
    target_link_options(ascii-chat PRIVATE -static -fuse-ld=lld)

    # Link internal modules directly (OBJECT libraries avoid shared library
    # dependency)
    # These are the same modules that make up ascii-chat-shared
    # Session files are compiled by the dedicated ascii-chat-session module.
    target_link_libraries(ascii-chat PRIVATE ascii-chat-runtime-objects)

    # Link external dependencies (LTO + dead code elimination removes unused
    # code)
    target_link_libraries(
      ascii-chat
      PRIVATE
        asciichat-portaudio
        ${ALSA_PREFIX}/lib/libasound.a
        ${LIBSODIUM_PREFIX}/lib/libsodium.a
        ${LIBEXECINFO_PREFIX}/lib/libexecinfo.a
        asciichat-pcre2
        asciichat-zlib
        asciichat-utf8proc
        asciichat-mimalloc
        asciichat-miniupnpc
        -lm
        -lpthread)

    # Link libvterm for terminal emulation in render-file
    target_link_libraries(ascii-chat PRIVATE ${VTERM_LDFLAGS})

    # Link FreeType for font rendering in render-file
    target_link_libraries(ascii-chat PRIVATE asciichat-freetype)

    # Link FFmpeg for media file streaming (musl-built static libraries -
    # required)
    target_link_libraries(ascii-chat PRIVATE asciichat-ffmpeg)

    # Link libwebsockets for WebSocket transport (musl-built static library -
    # required)
    target_link_libraries(ascii-chat PRIVATE asciichat-libwebsockets)
    # libdatachannel and its dependencies (must be linked explicitly for static
    # builds)
    # The libdatachannel INTERFACE target's dependencies don't propagate through
    # the combined static library, so we link them directly here
    if(TARGET asciichat-libdatachannel)
      target_link_libraries(ascii-chat PRIVATE asciichat-libdatachannel)
      # OpenSSL for libdatachannel TURN credentials (musl-built)
      if(OPENSSL_SSL_LIBRARY AND OPENSSL_CRYPTO_LIBRARY)
        target_link_libraries(
          ascii-chat
          PRIVATE ${OPENSSL_SSL_LIBRARY} ${OPENSSL_CRYPTO_LIBRARY})
      endif()
    else()
      message(FATAL_ERROR "libdatachannel is required for musl builds")
    endif()

    # Link Alpine libc++ for static executable (no -fPIC needed for static)
    # Function defined in Musl.cmake, contains musl-compatible libc++
    link_alpine_libcxx(ascii-chat)

    # Disable RPATH changes for static musl binaries
    # CPack fails when trying to modify RPATH on static-PIE binaries
    set_target_properties(
      ascii-chat
      PROPERTIES
        SKIP_BUILD_RPATH TRUE INSTALL_RPATH "" INSTALL_RPATH_USE_LINK_PATH FALSE
    )
  endif()

  # Preserve custom .ascii_chat_version section during linking
  # NOTE: --keep-section is not supported by GNU ld (only gold/lld linkers)
  # Commenting out for compatibility - version info may be stripped by
  # --gc-sections
  #if(NOT WIN32)
  #    # Unix/macOS: Use linker flags to keep custom section
  # target_link_options(ascii-chat PRIVATE
  # -Wl,--keep-section=.ascii_chat_version)
  #endif()

  # Check if PIE is supported before using PIE-related flags
  include(CheckPIESupported)
  check_pie_supported(OUTPUT_VARIABLE PIE_OUTPUT LANGUAGES C)

  # PIE (Position Independent Executable) for security hardening
  # Only enable for Release/RelWithDebInfo - Debug builds disable PIE for
  # addr2line compatibility
  # Note: -pie is added here per-target, not globally, to avoid affecting shared
  # libraries
  if(NOT WIN32 AND CMAKE_C_LINK_PIE_SUPPORTED)
    if(CMAKE_BUILD_TYPE STREQUAL "Release"
       OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
      if(APPLE)
        target_link_options(ascii-chat PRIVATE -Wl,-pie)
      elseif(PLATFORM_LINUX)
        target_link_options(ascii-chat PRIVATE "LINKER:-pie")
      endif()
    endif()
  endif()

  # Enable dead code elimination for optimal binary size using the compiler's
  # native sectioning options.
  if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
    target_compile_options(ascii-chat PRIVATE /Gy /Gw)
  else()
    target_compile_options(
      ascii-chat
      PRIVATE -ffunction-sections -fdata-sections)
  endif()

  # Release-specific optimizations for executable
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    # Hide symbols for smaller binary and better performance
    # Shared libraries use -fvisibility=default to export symbols
    if(NOT WIN32)
      target_compile_options(ascii-chat PRIVATE -fvisibility=hidden)
    endif()
  endif()

  if(USE_MIMALLOC)
    message(STATUS "ascii-chat linking mimalloc through asciichat-mimalloc")
    if(TARGET asciichat-mimalloc)
      add_dependencies(ascii-chat asciichat-mimalloc)
    endif()

    # Static mimalloc must appear after the object/static libraries that use
    # it. The dependency graph can otherwise place the archive first and lld
    # will discard it before seeing the mi_* references.
    if(NOT MIMALLOC_IS_SHARED_LIB AND TARGET asciichat-mimalloc)
      target_link_libraries(ascii-chat PRIVATE asciichat-mimalloc)
    endif()
  endif()

  if(ASCIICHAT_LLVM_STATIC_LIBUNWIND)
    target_link_libraries(ascii-chat PRIVATE ${ASCIICHAT_LLVM_STATIC_LIBUNWIND})
  endif()

  if(NOT WIN32)
    if(APPLE)
      target_link_options(ascii-chat PRIVATE -Wl,-dead_strip)
    else()
      target_link_options(ascii-chat PRIVATE -Wl,--gc-sections)
    endif()
  endif()

  # =============================================================================
  # macOS dSYM Generation (Debug/Dev builds only)
  # =============================================================================
  # Generate dSYM bundle for debug symbol resolution with atos
  # This enables backtraces with function names and line numbers
  if(APPLE
     AND (CMAKE_BUILD_TYPE STREQUAL "Debug" OR CMAKE_BUILD_TYPE STREQUAL "Dev"))
    find_program(DSYMUTIL_EXECUTABLE dsymutil)
    if(DSYMUTIL_EXECUTABLE)
      add_custom_command(
        TARGET ascii-chat
        POST_BUILD
        COMMAND
          ${DSYMUTIL_EXECUTABLE} $<TARGET_FILE:ascii-chat> -o
          $<TARGET_FILE:ascii-chat>.dSYM
        COMMENT
          "Generating dSYM for ascii-chat (enables atos backtraces with line numbers)"
        VERBATIM)
      message(
        STATUS
          "dSYM generation: ${BoldGreen}enabled${ColorReset} (Debug/Dev builds)"
      )
    else()
      message(
        STATUS
          "dSYM generation: ${BoldYellow}disabled${ColorReset} (dsymutil not found)"
      )
    endif()
  endif()

  # =============================================================================
  # macOS Code Signing (function definition only - actual signing happens in
  # PostBuild.cmake after stripping)
  # =============================================================================
  include(${CMAKE_SOURCE_DIR}/cmake/platform/CodeSigning.cmake)

  # Determine dependencies based on build configuration
  set(BUILD_ALL_DEPS ascii-chat ascii-chat-shared)
  if(NOT BUILDING_OBJECT_LIBS)
    list(APPEND BUILD_ALL_DEPS static-lib)
  endif()

  add_custom_target(
    build-all
    DEPENDS ${BUILD_ALL_DEPS}
    COMMENT "Building all native targets"
    VERBATIM)

  # =============================================================================
  # Release Binary Validation (Linux ELF only)
  # =============================================================================
  # Validates Release binaries for security hardening, debug info removal,
  # static linking, and correct architecture using llvm-readelf/objdump
  if(CMAKE_BUILD_TYPE STREQUAL "Release" AND UNIX AND NOT APPLE)
    if(ASCIICHAT_LLVM_READELF_EXECUTABLE)
      # 1. Security hardening check (RELRO, PIE)
      if(NOT ASCIICHAT_SKIP_HARDENING_VALIDATION)
        add_custom_command(
          TARGET ascii-chat
          POST_BUILD
          COMMAND
            ${CMAKE_COMMAND} -DMODE=hardening -DBINARY=$<TARGET_FILE:ascii-chat>
            -DLLVM_READELF=${ASCIICHAT_LLVM_READELF_EXECUTABLE} -P
            ${CMAKE_SOURCE_DIR}/cmake/utils/ValidateBinary.cmake
          COMMENT "Validating security hardening"
          VERBATIM)
      endif()

      # 2. No debug info check
      # Note: Moved to PostBuild.cmake to run AFTER stripping

      # 3. Static linking check (USE_MUSL builds should be fully static)
      if(USE_MUSL)
        add_custom_command(
          TARGET ascii-chat
          POST_BUILD
          COMMAND
            ${CMAKE_COMMAND} -DMODE=static -DBINARY=$<TARGET_FILE:ascii-chat>
            -DLLVM_READELF=${ASCIICHAT_LLVM_READELF_EXECUTABLE} -P
            ${CMAKE_SOURCE_DIR}/cmake/utils/ValidateBinary.cmake
          COMMENT "Validating static linking"
          VERBATIM)
      endif()

      # 4. Architecture check
      if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        set(EXPECTED_ARCH "x86_64")
      elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
        set(EXPECTED_ARCH "aarch64")
      else()
        set(EXPECTED_ARCH "")
      endif()

      if(EXPECTED_ARCH)
        add_custom_command(
          TARGET ascii-chat
          POST_BUILD
          COMMAND
            ${CMAKE_COMMAND}
            -DMODE=architecture
            -DBINARY=$<TARGET_FILE:ascii-chat>
            -DLLVM_READELF=${ASCIICHAT_LLVM_READELF_EXECUTABLE}
            -DEXPECTED_ARCH=${EXPECTED_ARCH}
            -P
            ${CMAKE_SOURCE_DIR}/cmake/utils/ValidateBinary.cmake
          COMMENT "Validating architecture (${EXPECTED_ARCH})"
          VERBATIM)
      endif()

      message(
        STATUS
          "Release binary validation: ${BoldGreen}enabled${ColorReset} (hardening, no_debug, static, architecture)"
      )
    else()
      message(
        STATUS
          "Release binary validation: ${BoldYellow}disabled${ColorReset} (llvm-readelf not found)"
      )
    endif()
  endif()

  # =============================================================================
  # Post-Build Processing (must be included after ascii-chat target is created)
  # =============================================================================
  include(${CMAKE_SOURCE_DIR}/cmake/utils/PostBuild.cmake)
  # Copy DLL dependencies to bin directory on Windows (for non-static builds)
  # Skip for static Release builds where all deps are linked into the executable
  if(WIN32)
    copy_windows_dlls(ascii-chat)
  endif()
  # Check static linking for Release builds
  check_static_linking(ascii-chat)
  if((WIN32 OR APPLE)
     AND BUILD_SHARED_LIBS AND NOT USE_MUSL AND TARGET ascii-chat-shared)
    # The shared ABI library is shipped for developers; its third-party
    # dependencies must still be linked statically in a Release package.
    check_static_linking(ascii-chat-shared)
  endif()

  if(UNIX AND NOT APPLE)
    get_target_property(_ascii_chat_build_rpath ascii-chat BUILD_RPATH)
    if(_ascii_chat_build_rpath)
      list(FILTER _ascii_chat_build_rpath EXCLUDE REGEX "/home/linuxbrew/")
      set_property(
        TARGET ascii-chat
        PROPERTY BUILD_RPATH "${_ascii_chat_build_rpath}")
    endif()
  endif()

endif() # BUILD_EXECUTABLES - close ascii-chat executable block

# =============================================================================
# Session String Generator (web utilities)
# =============================================================================

if(BUILD_WEB AND BUILD_EXECUTABLES)
  # Minimal standalone executable: just adjectives, nouns, and main
  set(_strings_srcs
      ${CMAKE_CURRENT_SOURCE_DIR}/strings/main.c
      ${CMAKE_SOURCE_DIR}/lib/discovery/adjectives.c
      ${CMAKE_SOURCE_DIR}/lib/discovery/nouns.c)
  if(USE_MUSL)
    list(APPEND _strings_srcs ${CMAKE_SOURCE_DIR}/lib/musl_c23_compat.c)
  endif()
  add_executable(ascii-chat-strings ${_strings_srcs})

  if(ASCIICHAT_ENABLE_IPO)
    set_property(
      TARGET ascii-chat-strings
      PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
  endif()

  add_dependencies(ascii-chat-strings generate_version)

  # Include paths
  target_include_directories(
    ascii-chat-strings
    PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_BINARY_DIR}/generated)

  # Add mimalloc include directory (needed for SAFE_MALLOC macros)

  # Compile with optimization
  target_compile_options(ascii-chat-strings PRIVATE -std=c23 -O3)

  # Link libsodium - use static when available (musl builds, iOS, etc.)
  # The canonical libsodium target carries the selected archive.
  # For dynamic builds, it points to .so/.dylib
  target_link_libraries(ascii-chat-strings PRIVATE asciichat-libsodium)
  if(WIN32)
    target_link_libraries(
      ascii-chat-strings
      PRIVATE ${ASCIICHAT_LIBPLATFORM_TARGET})
  endif()

  # Static linking for release builds (musl on Linux only)
  # Note: macOS doesn't support fully static binaries - it uses dynamic linking
  # for libc
  # Windows uses static linking by default for Release builds
  if(USE_MUSL)
    # Enforce static linking for musl builds (Linux only)
    set_target_properties(ascii-chat-strings PROPERTIES LINK_FLAGS "-static")
    # Link musl libc explicitly
    target_link_options(ascii-chat-strings PRIVATE -static-libgcc)
  elseif(CMAKE_BUILD_TYPE STREQUAL "Release" AND UNIX AND NOT APPLE)
    # Static linking for release builds on Linux (non-musl)
    set_target_properties(ascii-chat-strings PROPERTIES LINK_FLAGS "-static")
  endif()

  # Apply sanitizers
  apply_sanitizers_to_target(ascii-chat-strings)

  # Install to bin directory
  install(TARGETS ascii-chat-strings DESTINATION bin)
endif()

# =============================================================================
# WebAssembly Build Targets
# =============================================================================
# WASM is built as a standalone project via src/web/CMakeLists.txt
# We pass the Emscripten toolchain file directly instead of wrapping through
# emcmake.
# Only configure WASM targets if BUILD_WEB is enabled.

if(BUILD_WEB)

  set(WASM_SOURCE_DIR "${CMAKE_SOURCE_DIR}/src/web")
  set(WASM_BUILD_DIR "${CMAKE_BINARY_DIR}/web")
  # WASM artifacts are build-type independent, use shared cache location
  set(WASM_DEPS_DIR "${ASCIICHAT_DEPS_CACHE_ROOT}/web")

  # Find Emscripten toolchain file
  if(DEFINED ENV{EMSDK})
    set(EMSCRIPTEN_SEARCH_PATHS "$ENV{EMSDK}/upstream/emscripten")
  else()
    set(EMSCRIPTEN_SEARCH_PATHS "/usr/lib/emscripten"
        "/usr/local/lib/emscripten" "$ENV{HOME}/emsdk/upstream/emscripten")
    if(HOMEBREW_PREFIX)
      list(APPEND EMSCRIPTEN_SEARCH_PATHS "${HOMEBREW_PREFIX}/share/emscripten")
      # Homebrew Cellar for emscripten package (e.g.,
      # /opt/homebrew/Cellar/emscripten/X.Y.Z)
      file(GLOB HOMEBREW_EMSCRIPTEN_CELLAR
           "${HOMEBREW_PREFIX}/Cellar/emscripten/*")
      list(APPEND EMSCRIPTEN_SEARCH_PATHS ${HOMEBREW_EMSCRIPTEN_CELLAR})
    endif()
  endif()

  # Use shared SDK discovery, then load Emscripten's compiler and platform
  # settings.
  if(EXISTS "${CMAKE_SOURCE_DIR}/cmake/toolchains/Emscripten.cmake")
    set(EMSCRIPTEN_TOOLCHAIN_FILE
        "${CMAKE_SOURCE_DIR}/cmake/toolchains/Emscripten.cmake"
        CACHE FILEPATH "Emscripten toolchain file" FORCE)
  else()
    find_file(
      EMSCRIPTEN_TOOLCHAIN_FILE
      NAMES Emscripten.cmake
      PATHS
        ${EMSCRIPTEN_SEARCH_PATHS} PATH_SUFFIXES cmake/Modules/Platform
        libexec/cmake/Modules/Platform)
  endif()

  if(NOT EMSCRIPTEN_TOOLCHAIN_FILE)
    message(
      STATUS "Emscripten toolchain not found - WASM targets will not work")
  endif()

  set(WASM_CMAKE_ARGS
      -G
      "${CMAKE_GENERATOR}"
      -B
      "${WASM_BUILD_DIR}"
      "${WASM_SOURCE_DIR}"
      -DCMAKE_TOOLCHAIN_FILE=${EMSCRIPTEN_TOOLCHAIN_FILE}
      -DBUILD_WEB=ON)
  if(ASCIICHAT_MSYS2_ROOT)
    list(
      APPEND WASM_CMAKE_ARGS "-DASCIICHAT_MSYS2_ROOT=${ASCIICHAT_MSYS2_ROOT}")
  endif()

  # Configure WASM build directory during CMake configuration (not during build)
  if(EMSCRIPTEN_TOOLCHAIN_FILE)
    file(MAKE_DIRECTORY "${WASM_BUILD_DIR}")

    # Check if build.ninja exists (indicates successful WASM configuration)
    if(ASCIICHAT_MSYS2_ROOT AND EXISTS "${WASM_BUILD_DIR}/CMakeCache.txt")
      load_cache(
        "${WASM_BUILD_DIR}"
        READ_WITH_PREFIX _WASM_ ASCIICHAT_MSYS2_ROOT)
    endif()
    if(
      NOT EXISTS "${WASM_BUILD_DIR}/build.ninja" OR
      (ASCIICHAT_MSYS2_ROOT AND NOT "${ASCIICHAT_MSYS2_ROOT}" STREQUAL "${_WASM_ASCIICHAT_MSYS2_ROOT}")
    )
      message(STATUS "Configuring WASM build directory: ${WASM_BUILD_DIR}")
      execute_process(
        COMMAND ${CMAKE_COMMAND} ${WASM_CMAKE_ARGS}
        WORKING_DIRECTORY "${WASM_SOURCE_DIR}"
        RESULT_VARIABLE WASM_CONFIG_RESULT)
      if(NOT WASM_CONFIG_RESULT EQUAL 0)
        message(
          WARNING "WASM configuration failed with code: ${WASM_CONFIG_RESULT}")
      endif()
    endif()
  endif()

  include("${CMAKE_SOURCE_DIR}/cmake/targets/Wasm.cmake")
  asciichat_add_wasm_targets("${WASM_BUILD_DIR}")

  message(STATUS "WASM targets configured:")
  message(STATUS "  mirror-web - Build mirror mode WASM only")
  message(STATUS "  client-web - Build client mode WASM only")
  message(STATUS "  web        - Build all WASM modules")
  if(EMSCRIPTEN_TOOLCHAIN_FILE)
    message(STATUS "  Emscripten toolchain: ${EMSCRIPTEN_TOOLCHAIN_FILE}")
  endif()

endif() # BUILD_WEB
