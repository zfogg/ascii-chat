# =============================================================================
# Dependency Finding and Configuration
# =============================================================================
# Finds and configures all external dependencies for ascii-chat
#
# This file acts as a central orchestrator that includes modular dependency
# files.
# Each dependency is configured in its own separate file for better
# organization.
#
# Platform-specific dependency management:
#   - Windows: Uses vcpkg for package management
#   - Linux/macOS (non-musl): Uses pkg-config for system packages
# - Linux (musl): Dependencies built from source (see MuslDep.cmake in
# cmake/utils/)
#
# Prerequisites (must be set before including this file):
#   - WIN32, UNIX, APPLE: Platform detection variables
#   - USE_MUSL: Whether using musl libc
#   - CMAKE_BUILD_TYPE: Build type
#   - VCPKG_ROOT: (Windows only) vcpkg installation path
#   - DEPENDENCY_CACHE_DIR: Dependency cache directory
#
# Dependency modules included:
#   1. Vcpkg.cmake - vcpkg configuration (Windows only)
#   2. Zstd.cmake - zstd compression library
#   3. Libsodium.cmake - libsodium cryptography library
#   4. Portaudio.cmake - portaudio audio I/O library
#   5. BearSSL.cmake - BearSSL SSL/TLS library
#   6. Catch2.cmake - Catch2 v3 test framework
#   7. WindowsSDK.cmake - Windows SDK detection (Windows + Clang only)
#   8. PlatformLibraries.cmake - Platform-specific system libraries
# =============================================================================

# =============================================================================
# Windows: vcpkg Package Manager Configuration
# =============================================================================
include(${CMAKE_SOURCE_DIR}/cmake/deps/Vcpkg.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/utils/SourceDependency.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/utils/MuslToolchainTarget.cmake)
set(ASCIICHAT_MACOS_STATIC_SDK OFF)
if(
  APPLE
  AND
  NOT
  PLATFORM_IOS
  AND
  NOT
  BUILD_SHARED_LIBS
  AND
  CMAKE_BUILD_TYPE
  STREQUAL
  "Release")
  set(ASCIICHAT_MACOS_STATIC_SDK ON)
endif()
include(${CMAKE_SOURCE_DIR}/cmake/deps/Libuv.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/deps/Utf8proc.cmake)

# =============================================================================
# Platform-Specific Configuration (EARLY - needed by other dependencies)
# =============================================================================

# Windows SDK detection and configuration (Windows + Clang only)
# Must be included early so WINDOWS_SDK_VERSION and WINDOWS_KITS_DIR are
# available
# for dependencies like WebRTC that need to pass library paths to subprojects
include(${CMAKE_SOURCE_DIR}/cmake/deps/WindowsSDK.cmake)

# =============================================================================
# Core Dependencies
# =============================================================================
# These dependencies are required on all platforms

# zstd - Compression library for frame data
include(${CMAKE_SOURCE_DIR}/cmake/deps/Zstd.cmake)

# libsodium - Cryptography library for encryption
include(${CMAKE_SOURCE_DIR}/cmake/deps/Libsodium.cmake)

# ALSA - Advanced Linux Sound Architecture (Linux only, needed by PortAudio
# especially for musl)
include(${CMAKE_SOURCE_DIR}/cmake/deps/ALSA.cmake)

# PortAudio - Audio I/O library for capture/playback
include(${CMAKE_SOURCE_DIR}/cmake/deps/Portaudio.cmake)

# Opus - Audio codec for real-time compression
include(${CMAKE_SOURCE_DIR}/cmake/deps/Opus.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/deps/Rnnoise.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/deps/FFTW.cmake)

# WebRTC Audio Processing - Production-grade echo cancellation with AEC3
include(${CMAKE_SOURCE_DIR}/cmake/deps/Abseil.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/deps/WebRTC.cmake)

# OpenSSL - SSL/TLS library (required by libdatachannel, libwebsockets, and TURN
# credentials)
include(${CMAKE_SOURCE_DIR}/cmake/deps/OpenSSL.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/deps/Systemd.cmake)
# Zlib - Compression library (required by ngtcp2 and libwebsockets)
# Configure it before QUIC so the isolated ngtcp2 project receives the same
# include and library selections as the parent build.
include(${CMAKE_SOURCE_DIR}/cmake/deps/Zlib.cmake)
if(NOT EMSCRIPTEN)
  include(${CMAKE_SOURCE_DIR}/cmake/deps/Quic.cmake)
  asciichat_configure_quic()
endif()

# BearSSL - SSL/TLS library for HTTPS key fetching
include(${CMAKE_SOURCE_DIR}/cmake/deps/BearSSL.cmake)

# libdatachannel - WebRTC DataChannels for P2P ACIP transport
include(${CMAKE_SOURCE_DIR}/cmake/deps/Libdatachannel.cmake)

# libwebsockets - WebSocket transport for browser clients (uses zlib for
# compression and mbedTLS for WSS)
include(${CMAKE_SOURCE_DIR}/cmake/deps/Libwebsockets.cmake)

# miniupnpc - UPnP/NAT-PMP for direct TCP without WebRTC (required)
include(${CMAKE_SOURCE_DIR}/cmake/deps/Miniupnpc.cmake)

# SQLite3 - Database for ACDS sessions and rate limiting
include(${CMAKE_SOURCE_DIR}/cmake/deps/SQLite3.cmake)

# PCRE2 - Regular expression library for URL validation
include(${CMAKE_SOURCE_DIR}/cmake/deps/PCRE2.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/deps/ICU.cmake)

# mdns - mDNS service discovery library (requires patching to exclude main())
include(${CMAKE_SOURCE_DIR}/cmake/deps/Mdns.cmake)
configure_mdns()

# yyjson - Fast JSON library for structured logging
include(${CMAKE_SOURCE_DIR}/cmake/deps/Yyjson.cmake)
configure_yyjson()

# CToon - TOON response serialization for the MCP transports
include(${CMAKE_SOURCE_DIR}/cmake/dependencies/Ctoon.cmake)

# Configure the shared libplatform target before libflags.  libflags must
# reuse this target rather than creating a second copy of libplatform inside
# its FetchContent build tree.
include(${CMAKE_SOURCE_DIR}/cmake/deps/FreeType2.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/deps/Fontconfig.cmake)
if(USE_MUSL)
  include(${CMAKE_SOURCE_DIR}/cmake/deps/Libexecinfo.cmake)
endif()
include(${CMAKE_SOURCE_DIR}/cmake/dependencies/Libplatform.cmake)

# libflags consumes the application's selected PCRE2, yyjson, tomlc17, and
# libplatform targets. Configure it only after those providers exist so an
# ascii-chat build never creates duplicate private copies of those libraries.
include(${CMAKE_SOURCE_DIR}/cmake/deps/Libflags.cmake)

# gotel consumes the already-selected SQLite, PCRE2, OpenSSL, and platform
# targets; configure it after those providers and before project libraries.
include(${CMAKE_SOURCE_DIR}/cmake/deps/Gotel.cmake)

# x264 - H.264/AVC encoder (needed by FFmpeg for libx264 support)
include(${CMAKE_SOURCE_DIR}/cmake/deps/X264.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/deps/Bzip2.cmake)
if(NOT EMSCRIPTEN)
  include(${CMAKE_SOURCE_DIR}/cmake/deps/RNP.cmake)
  include(${CMAKE_SOURCE_DIR}/cmake/deps/LibgpgError.cmake)
  include(${CMAKE_SOURCE_DIR}/cmake/deps/Libassuan.cmake)
  include(${CMAKE_SOURCE_DIR}/cmake/deps/Libssh.cmake)
endif()
include(${CMAKE_SOURCE_DIR}/cmake/deps/Expat.cmake)

# x265 - HEVC encoder (needed by FFmpeg for libx265 support)
include(${CMAKE_SOURCE_DIR}/cmake/deps/X265.cmake)

# FFmpeg - Media file decoding (includes HEVC codec support)
include(${CMAKE_SOURCE_DIR}/cmake/deps/FFmpeg.cmake)

# libexecinfo - Backtrace support (musl only)
if(NOT USE_MUSL)
  include(${CMAKE_SOURCE_DIR}/cmake/deps/Libexecinfo.cmake)
endif()

# Libvterm - Terminal emulation for render-file (depends on
# FreeType2/Fontconfig)
include(${CMAKE_SOURCE_DIR}/cmake/deps/Libvterm.cmake)

# =============================================================================
# Test Dependencies
# =============================================================================
# Catch2 v3 test framework
include(${CMAKE_SOURCE_DIR}/cmake/deps/Catch2.cmake)

# =============================================================================
# Platform-Specific Configuration (LATE)
# =============================================================================

# Platform-specific system libraries (Windows, macOS frameworks, Linux libs)
include(${CMAKE_SOURCE_DIR}/cmake/deps/PlatformLibraries.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/deps/CoreTargets.cmake)

if(NOT EMSCRIPTEN)
  foreach(
    _required_target
    abseil
    bearssl
    ffmpeg
    fftw
    libassuan
    libdatachannel
    libgpg-error
    libsodium
    libssh
    libwebsockets
    miniupnpc
    openssl
    opus
    pcre2
    portaudio
    sqlite3
    zlib
    zstd
    OpenSSL::SSL
    OpenSSL::Crypto
    webrtc-aec3)
    if(NOT TARGET ${_required_target})
      message(
        FATAL_ERROR "Required dependency target is missing: ${_required_target}"
      )
    endif()
  endforeach()
endif()
