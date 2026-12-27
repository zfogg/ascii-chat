# =============================================================================
# Installation Configuration Module
# =============================================================================
# This module configures installation rules for ascii-chat
#
# Prerequisites:
#   - Target 'ascii-chat' must exist
#   - Must run after project() and target creation
#
# Outputs:
#   - Install rules for binary, documentation, and optional files
# =============================================================================

include("${CMAKE_SOURCE_DIR}/cmake/ThirdPartyNotices.cmake")

configure_file(
  "${CMAKE_CURRENT_LIST_DIR}/CheckPackageVersion.cmake.in"
  "${CMAKE_BINARY_DIR}/raplace/version/package.cmake"
  @ONLY)
install(
  SCRIPT "${CMAKE_BINARY_DIR}/raplace/version/package.cmake"
  ALL_COMPONENTS)

# =============================================================================
# Install Required System Libraries
# =============================================================================
# Automatically install runtime dependencies (MSVC runtime on Windows, etc.)
# Only relevant for Windows and macOS. Linux Release builds should be musl
# static.
include(InstallRequiredSystemLibraries)

# Warn if trying to use this on Linux Release builds (should be musl static
# instead)
if(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$"
   AND PLATFORM_LINUX AND NOT USE_MUSL)
  message(
    WARNING "${BoldYellow}Release build on Linux without USE_MUSL${ColorReset}")
  message(
    WARNING "  Linux releases should use musl static builds for portability")
  message(
    WARNING
      "  Use: ${BoldCyan}cmake -B build -DUSE_MUSL=ON -DCMAKE_BUILD_TYPE=Release${ColorReset}"
  )
endif()

# Install binary (separate export from library to allow library-only installs)
# Only install if executable was built (iOS builds don't create executables)
if(BUILD_EXECUTABLES)
  install(TARGETS ascii-chat RUNTIME DESTINATION bin COMPONENT Runtime)
endif()

# =============================================================================
# Start Menu Shortcuts (Windows WiX installer)
# =============================================================================
# Create Start Menu shortcuts for documentation
# This uses the CPACK_START_MENU_SHORTCUTS install property which CPack WiX
# reads
# to generate Start Menu entries during MSI installation
#
# Note: ascii-chat is a terminal-only CLI program, so we don't create a shortcut
# to the executable (it would just flash a console window and exit). Users
# should
# run it from their terminal of choice (PowerShell, cmd, Windows Terminal, etc.)
# Create Start Menu shortcut for the documentation (opens in browser)
# Only if Doxygen is available to generate the docs
if(WIN32 AND ASCIICHAT_DOXYGEN_EXECUTABLE)
  set_property(
    INSTALL "doc/html/index.html"
    PROPERTY CPACK_START_MENU_SHORTCUTS "ascii-chat Documentation")
  message(
    STATUS
      "Configured Start Menu shortcut: ${BoldBlue}ascii-chat Documentation${ColorReset}"
  )
endif()

# Build exportable targets list
# NOTE: We intentionally do NOT export ascii-chat-static or
# ascii-chat-static-lib
# INTERFACE targets because they contain absolute paths to dependency libraries
# (libsodium, zstd, mimalloc, portaudio, etc.) which would embed build machine
# paths into the installed cmake files, causing AUR $srcdir warnings.
# The static library (libasciichat.a) is installed separately as a plain file.
# For musl builds, exclude the shared library (it's not built by default and
# can't link against musl)
set(_ascii_chat_exportable_targets)
if(NOT USE_MUSL)
  list(APPEND _ascii_chat_exportable_targets ascii-chat-shared)
endif()

foreach(_ascii_target IN LISTS _ascii_chat_exportable_targets)
  if(TARGET ${_ascii_target})
    # Skip targets with EXCLUDE_FROM_ALL - these aren't built by default
    # and shouldn't be installed unless explicitly built
    get_target_property(_exclude_from_all ${_ascii_target} EXCLUDE_FROM_ALL)
    if(_exclude_from_all)
      continue()
    endif()
    install(
      TARGETS ${_ascii_target}
      RUNTIME DESTINATION bin
      LIBRARY DESTINATION lib
      ARCHIVE DESTINATION lib COMPONENT Development)
  endif()
endforeach()

# Install uninstall script (Unix only - not needed on Windows with uninstaller)
if(UNIX)
  configure_file(
    "${CMAKE_SOURCE_DIR}/cmake/install/uninstall.sh.in"
    "${CMAKE_BINARY_DIR}/ascii-chat-uninstall.sh"
    @ONLY)
  install(
    PROGRAMS "${CMAKE_BINARY_DIR}/ascii-chat-uninstall.sh"
    DESTINATION bin
    COMPONENT Runtime)
endif()

# =============================================================================
# Install shared library and static libraries
# =============================================================================
# Library installation strategy:
#   - Static libraries (.a/.lib): Always install to lib/ (Development component)
# - Shared libraries (DLL/.so/.dylib): Always install to lib/ (Development
# component)
# - Dynamic builds (Debug/Dev on Windows): ALSO install DLLs to bin/ (Runtime
# component)
#
# Windows library structure:
#   - Release (static): libasciichat.a in lib/ only
# - Debug/Dev (dynamic): asciichat.dll in lib/ (Development) AND bin/ (Runtime)
#
# Note: We create a dummy export target so CMake doesn't complain about missing
# EXPORT
# =============================================================================

if(WIN32)
  # =============================================================================
  # Windows Library Installation
  # =============================================================================

  # Install static library (.a) to lib/ - always available for linking
  install(
    FILES "${CMAKE_BINARY_DIR}/lib/libasciichat.a"
    DESTINATION lib
    COMPONENT Development
    OPTIONAL)

  # Install DLL to lib/ for development (all build types)
  # Developers linking against libasciichat.dll need it in lib/
  install(
    FILES "${CMAKE_BINARY_DIR}/bin/asciichat.dll"
    DESTINATION lib
    COMPONENT Development
    OPTIONAL)

  if(CMAKE_BUILD_TYPE MATCHES "Release")
    message(
      STATUS
        "Configured library installation: ${BoldBlue}libasciichat.a${ColorReset} and ${BoldBlue}asciichat.dll${ColorReset} → lib/ ${Magenta}(static build)${ColorReset}"
    )
  else()
    # For dynamic builds (Debug/Dev), ALSO install asciichat.dll to bin/ for
    # runtime
    # The executable needs to find asciichat.dll at runtime
    install(
      FILES "${CMAKE_BINARY_DIR}/bin/asciichat.dll"
      DESTINATION bin
      COMPONENT Runtime
      OPTIONAL)
    message(
      STATUS
        "Configured library installation: ${BoldBlue}asciichat.dll${ColorReset} → lib/ (dev) and bin/ (runtime), ${BoldBlue}libasciichat.a${ColorReset} → lib/ ${Magenta}(dynamic build)${ColorReset}"
    )
  endif()
else()
  # =============================================================================
  # Unix/macOS Library Installation
  # =============================================================================

  set(_sdk_static_archive "${CMAKE_BINARY_DIR}/lib/libasciichat.a")
  if(ASCIICHAT_MACOS_STATIC_SDK)
    include("${CMAKE_CURRENT_LIST_DIR}/MacOSStaticSDK.cmake")
  endif()

  # Always install static library if it was generated
  install(
    FILES "${_sdk_static_archive}"
    DESTINATION lib
    COMPONENT Development
    OPTIONAL)

  # Note: Static library stripping skipped
  # llvm-strip and other strip tools don't reliably handle static archives (.a
  # files)
  # Debug symbols in static libraries are less critical than in executables
  # Static libraries are typically only used during compilation, not at runtime
  # Users can manually strip with: ar d libasciichat.a if needed

  # Install shared library with proper versioning (if built)
  # Uses install(TARGETS) to properly handle VERSION/SOVERSION symlink chain:
  #   libasciichat.so → libasciichat.so.X → libasciichat.so.X.Y.Z
  # This ensures the SONAME is correctly installed for runtime linking.
  # Note: ascii-chat-shared has EXCLUDE_FROM_ALL, so we install it separately
  # (the main install(TARGETS) loop skips EXCLUDE_FROM_ALL targets)
  #
  # The shared library is a development artifact; Release executables link the
  # combined static archive and do not load libasciichat at runtime.
  if(APPLE)
    set(_ascii_chat_shared_label "libasciichat.dylib")
  else()
    set(_ascii_chat_shared_label "libasciichat.so[.VERSION]")
  endif()

  if(TARGET ascii-chat-shared)
    install(
      TARGETS ascii-chat-shared
      LIBRARY DESTINATION lib NAMELINK_SKIP COMPONENT Development
      ARCHIVE DESTINATION lib COMPONENT Development OPTIONAL)

    install(
      TARGETS ascii-chat-shared
      LIBRARY DESTINATION lib NAMELINK_ONLY COMPONENT Development OPTIONAL)

  endif()

  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} library installation: ${BoldBlue}libasciichat.a${ColorReset} (optional) and ${BoldBlue}${_ascii_chat_shared_label}${ColorReset} (optional) → ${BoldYellow}lib/${ColorReset}"
  )
endif()

# Recast materializes only headers it transforms. Install the source headers
# first, then overlay any transformed versions with the same SDK exclusions.
if(WIN32)
  set(_sdk_platform_excludes
      PATTERN
      "*/posix/*"
      EXCLUDE
      PATTERN
      "*/linux/*"
      EXCLUDE
      PATTERN
      "*/macos/*"
      EXCLUDE)
elseif(APPLE)
  set(_sdk_platform_excludes
      PATTERN "*/windows/*" EXCLUDE PATTERN "*/linux/*" EXCLUDE)
else()
  set(_sdk_platform_excludes
      PATTERN "*/windows/*" EXCLUDE PATTERN "*/macos/*" EXCLUDE)
endif()
set(_sdk_optional_headers)
foreach(_sdk_header_root IN ITEMS "${CMAKE_SOURCE_DIR}"
        "${CMAKE_BINARY_DIR}/recast_headers")
  install(
    DIRECTORY "${_sdk_header_root}/include/ascii-chat/"
    DESTINATION include/ascii-chat
    COMPONENT Development ${_sdk_optional_headers}
    FILES_MATCHING
    PATTERN "*.h"
    PATTERN "version.h" EXCLUDE
    PATTERN "network/packet/server_dispatch.h" EXCLUDE
    PATTERN "*/internal/*" EXCLUDE
    PATTERN "*/private/*" EXCLUDE
    PATTERN "discovery/database.h" EXCLUDE
    PATTERN "otel.h" EXCLUDE ${_sdk_platform_excludes})
  set(_sdk_optional_headers OPTIONAL)
endforeach()

install(
  FILES "${CMAKE_BINARY_DIR}/generated/ascii-chat/version.h"
  DESTINATION include/ascii-chat
  COMPONENT Development)

install(
  FILES ${CMAKE_SOURCE_DIR}/src/common/session/capture.h
  ${CMAKE_SOURCE_DIR}/src/common/session/display.h
  ${CMAKE_SOURCE_DIR}/src/common/session/render.h
  DESTINATION include/ascii-chat/session
  COMPONENT Development)

install(
  FILES
  "${CMAKE_BINARY_DIR}/generated/ascii-chat/network/packet/server_dispatch.h"
  DESTINATION include/ascii-chat/network/packet
  COMPONENT Development)

# ascii-chat public headers include <libplatform/...>. libplatform is embedded
# through FetchContent, so its own PROJECT_IS_TOP_LEVEL install block is not
# active; install its public headers explicitly with the SDK.
install(
  DIRECTORY
  "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/libplatform/include/libplatform/"
  DESTINATION include/libplatform
  COMPONENT Development
  FILES_MATCHING
  PATTERN "*.h")
if(DEFINED ASCIICHAT_LIBPLATFORM_ABI_CONFIG_H
   AND EXISTS "${ASCIICHAT_LIBPLATFORM_ABI_CONFIG_H}")
  install(
    FILES "${ASCIICHAT_LIBPLATFORM_ABI_CONFIG_H}"
    DESTINATION include/libplatform
    COMPONENT Development)
endif()

# The public crypto headers include sodium.h. Self-contained static SDK
# archives (Windows, macOS static Release, and Linux musl) ship the development
# headers alongside libasciichat.a so sdk-consumer builds from the SDK root.
if(WIN32 OR (APPLE AND NOT BUILD_SHARED_LIBS) OR USE_MUSL)
  get_target_property(_sdk_sodium_includes libsodium
                      INTERFACE_INCLUDE_DIRECTORIES)
  if(NOT _sdk_sodium_includes)
    get_target_property(_sdk_sodium_libs libsodium INTERFACE_LINK_LIBRARIES)
    foreach(_sdk_sodium_lib IN LISTS _sdk_sodium_libs)
      if(TARGET "${_sdk_sodium_lib}")
        get_target_property(_sdk_sodium_includes "${_sdk_sodium_lib}"
                            INTERFACE_INCLUDE_DIRECTORIES)
        if(_sdk_sodium_includes)
          break()
        endif()
      endif()
    endforeach()
  endif()
  foreach(_sdk_sodium_include IN LISTS _sdk_sodium_includes)
    if(EXISTS "${_sdk_sodium_include}/sodium.h")
      install(
        FILES "${_sdk_sodium_include}/sodium.h"
        DESTINATION include
        COMPONENT Development)
      install(
        DIRECTORY "${_sdk_sodium_include}/sodium"
        DESTINATION include
        COMPONENT Development
        FILES_MATCHING
        PATTERN "*.h")
      break()
    endif()
  endforeach()
endif()

# Install all ascii-chat-deps headers to include/ascii-chat-deps/
# This allows includes like: #include <ascii-chat-deps/uthash/src/uthash.h>

# uthash (header-only hash table library)
install(
  DIRECTORY "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/uthash/src/"
  DESTINATION include/ascii-chat-deps/uthash/src
  COMPONENT Development
  FILES_MATCHING
  PATTERN "*.h")

# BearSSL (lightweight TLS library)
install(
  DIRECTORY "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/bearssl/inc/"
  DESTINATION include/ascii-chat-deps/bearssl/inc
  COMPONENT Development
  FILES_MATCHING
  PATTERN "*.h")

# libsodium-bcrypt-pbkdf (SSH key derivation)
install(
  DIRECTORY
  "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/libsodium-bcrypt-pbkdf/include/"
  DESTINATION include/ascii-chat-deps/libsodium-bcrypt-pbkdf/include
  COMPONENT Development
  FILES_MATCHING
  PATTERN "*.h")

# mdns (mDNS service discovery)
install(
  DIRECTORY "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/mdns/"
  DESTINATION include/ascii-chat-deps/mdns
  COMPONENT Development
  FILES_MATCHING
  PATTERN "*.h")

# sokol (header-only utility libraries)
install(
  DIRECTORY "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/sokol/"
  DESTINATION include/ascii-chat-deps/sokol
  COMPONENT Development
  FILES_MATCHING
  PATTERN "*.h")

# cyaml (YAML config file parser)
install(
  FILES "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/cyaml/src/cyaml.h"
  DESTINATION include/ascii-chat-deps/cyaml/src
  COMPONENT Development)

# tomlc17 (TOML config file parser)
install(
  DIRECTORY "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/tomlc17/src/"
  DESTINATION include/ascii-chat-deps/tomlc17/src
  COMPONENT Development
  FILES_MATCHING
  PATTERN "*.h")

set(ASCIICHAT_SDK_ENABLE_IPO "${ASCIICHAT_ENABLE_IPO}")
# A static-only SDK needs the same link requirements under either module name.
if(ASCIICHAT_MACOS_STATIC_SDK)
  if(DEFINED CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE)
    set(ASCIICHAT_SDK_ENABLE_IPO "${CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE}"
    )
  endif()
  function(_asciichat_sdk_target_is_bundled out_var)
    set(${out_var} FALSE PARENT_SCOPE)
    foreach(_t IN LISTS ARGN)
      if(TARGET "${_t}")
        get_target_property(_sdk_arch "${_t}" INTERFACE_ASCIICHAT_SDK_ARCHIVES)
        if(_sdk_arch)
          set(${out_var} TRUE PARENT_SCOPE)
          return()
        endif()
        get_target_property(_links "${_t}" INTERFACE_LINK_LIBRARIES)
        if(_links)
          foreach(_l IN LISTS _links)
            if(TARGET "${_l}")
              get_target_property(_l_arch "${_l}"
                                  INTERFACE_ASCIICHAT_SDK_ARCHIVES)
              if(_l_arch)
                set(${out_var} TRUE PARENT_SCOPE)
                return()
              endif()
            endif()
          endforeach()
        endif()
      endif()
    endforeach()
  endfunction()

  function(_asciichat_sdk_append_if_unbundled list_var module)
    _asciichat_sdk_target_is_bundled(_is_bundled ${ARGN})
    if(NOT _is_bundled)
      list(APPEND ${list_var} "${module}")
      set(${list_var} "${${list_var}}" PARENT_SCOPE)
    endif()
  endfunction()

  set(ASCIICHAT_MACOS_SDK_MODULES)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES libsodium
                                     libsodium)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES libzstd zstd)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES portaudio-2.0
                                     portaudio)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES opus opus)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES libpcre2-8
                                     pcre2)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES libuv libuv)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES miniupnpc
                                     miniupnpc)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES libwebsockets
                                     libwebsockets websockets)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES fftw3 fftw)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES fftw3f
                                     fftw-float fftw3f)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES fontconfig
                                     fontconfig)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES freetype2
                                     freetype)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES openssl
                                     OpenSSL::SSL OpenSSL::Crypto)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES zlib zlib
                                     ZLIB::ZLIB)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES libnghttp2
                                     nghttp2)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES absl_base
                                     abseil absl::base)
  _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES absl_strings
                                     abseil absl::strings)
  get_target_property(_sdk_ffmpeg_archives ffmpeg
                      INTERFACE_ASCIICHAT_SDK_ARCHIVES)
  if(NOT _sdk_ffmpeg_archives)
    list(
      APPEND
      ASCIICHAT_MACOS_SDK_MODULES
      libavformat
      libavcodec
      libavutil
      libswscale
      libswresample)
  endif()
  if(USE_MIMALLOC)
    _asciichat_sdk_append_if_unbundled(ASCIICHAT_MACOS_SDK_MODULES mimalloc
                                       mimalloc)
  endif()
  set(ASCIICHAT_MACOS_SDK_FRAMEWORKS
      Foundation
      AppKit
      AVFoundation
      CoreFoundation
      CoreMedia
      CoreVideo
      CoreAudio
      AudioUnit
      AudioToolbox
      CoreServices
      IOKit
      VideoToolbox
      Security
      SystemConfiguration)
  string(JOIN ", " ASCIICHAT_MACOS_SDK_REQUIRES ${ASCIICHAT_MACOS_SDK_MODULES})
  set(ASCIICHAT_MACOS_SDK_SYSTEM_LIBRARIES c++ m bz2 iconv)
  if(ASCIICHAT_FREETYPE_HAS_HVF)
    list(APPEND ASCIICHAT_MACOS_SDK_SYSTEM_LIBRARIES hvf)
  endif()
  list(TRANSFORM ASCIICHAT_MACOS_SDK_SYSTEM_LIBRARIES PREPEND "-l"
       OUTPUT_VARIABLE _sdk_pc_system_libraries)
  string(JOIN " " ASCIICHAT_MACOS_SDK_PC_LIBS ${_sdk_pc_system_libraries})
  set(ASCIICHAT_SDK_LINKER_FLAG "")
  if(CMAKE_LINKER_TYPE STREQUAL "LLD")
    set(ASCIICHAT_SDK_LINKER_FLAG "-fuse-ld=lld")
  elseif(CMAKE_LINKER_TYPE STREQUAL "MOLD")
    set(ASCIICHAT_SDK_LINKER_FLAG "-fuse-ld=mold")
  endif()
  if(ASCIICHAT_SDK_ENABLE_IPO)
    string(APPEND ASCIICHAT_MACOS_SDK_PC_LIBS " -flto=thin")
    if(ASCIICHAT_SDK_LINKER_FLAG)
      string(APPEND ASCIICHAT_MACOS_SDK_PC_LIBS " ${ASCIICHAT_SDK_LINKER_FLAG}")
    endif()
  endif()
  foreach(_framework IN LISTS ASCIICHAT_MACOS_SDK_FRAMEWORKS)
    string(APPEND ASCIICHAT_MACOS_SDK_PC_LIBS " -framework ${_framework}")
  endforeach()
  foreach(_module IN ITEMS libasciichat libasciichat-static)
    configure_file(
      "${CMAKE_SOURCE_DIR}/lib/pkgconfig/libasciichat-macos.pc.in"
      "${CMAKE_BINARY_DIR}/lib/pkgconfig/${_module}.pc"
      @ONLY)
    install(
      FILES "${CMAKE_BINARY_DIR}/lib/pkgconfig/${_module}.pc"
      DESTINATION lib/pkgconfig
      COMPONENT Development)
  endforeach()
elseif(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
  set(ASCIICHAT_SHARED_EXTRA_LIBS "")
  if(TARGET libplatform)
    get_target_property(_libplatform_pc_type libplatform TYPE)
    if(_libplatform_pc_type STREQUAL "SHARED_LIBRARY")
      set(ASCIICHAT_SHARED_EXTRA_LIBS " -lplatform")
    endif()
    unset(_libplatform_pc_type)
  endif()
  # Configure shared library .pc file (simple - no transitive deps needed)
  configure_file(
    "${CMAKE_SOURCE_DIR}/lib/pkgconfig/libasciichat.pc.in"
    "${CMAKE_BINARY_DIR}/lib/pkgconfig/libasciichat.pc"
    @ONLY)
  install(
    FILES "${CMAKE_BINARY_DIR}/lib/pkgconfig/libasciichat.pc"
    DESTINATION lib/pkgconfig
    COMPONENT Development)

  # Configure static library .pc file (needs all transitive dependencies)
  # mimalloc and fontconfig are conditional
  if(USE_MIMALLOC)
    set(ASCIICHAT_OPTIONAL_MIMALLOC_PC "mimalloc, ")
  else()
    set(ASCIICHAT_OPTIONAL_MIMALLOC_PC "")
  endif()

  # fontconfig is used on all Unix platforms (Linux font resolution, macOS
  # fallback)
  # On Windows, vcpkg provides it. Not conditional.
  set(ASCIICHAT_OPTIONAL_FONTCONFIG_PC "fontconfig, ")

  # Build Libs.private for static build (system libs not covered by pkg-config)
  if(APPLE)
    set(ASCIICHAT_STATIC_LIBS_PRIVATE
        "-lm -framework Foundation -framework AVFoundation -framework CoreMedia -framework CoreVideo -framework CoreAudio -framework AudioUnit -framework AudioToolbox -framework CoreServices -framework IOKit -lc++"
    )
  elseif(UNIX AND NOT APPLE)
    set(ASCIICHAT_STATIC_LIBS_PRIVATE "-lm -ldl -lpthread -lrt -lstdc++")
  elseif(WIN32)
    set(ASCIICHAT_STATIC_LIBS_PRIVATE
        "-lws2_32 -luser32 -ladvapi32 -ldbghelp -lmf -lmfplat -lmfreadwrite -lmfuuid -lole32 -lcrypt32 -lwinmm -liphlpapi"
    )
  else()
    set(ASCIICHAT_STATIC_LIBS_PRIVATE "-lm -lpthread")
  endif()

  configure_file(
    "${CMAKE_SOURCE_DIR}/lib/pkgconfig/libasciichat-static.pc.in"
    "${CMAKE_BINARY_DIR}/lib/pkgconfig/libasciichat-static.pc"
    @ONLY)
  install(
    FILES "${CMAKE_BINARY_DIR}/lib/pkgconfig/libasciichat-static.pc"
    DESTINATION lib/pkgconfig
    COMPONENT Development)

  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} ${BoldBlue}pkg-config${ColorReset} files: libasciichat.pc, libasciichat-static.pc"
  )
endif()

# Install the relocatable ascii-chat CMake package.
include(CMakePackageConfigHelpers)
if(NOT DEFINED ASCIICHAT_SDK_LINKER_FLAG)
  set(ASCIICHAT_SDK_LINKER_FLAG "")
  if(CMAKE_LINKER_TYPE STREQUAL "LLD")
    set(ASCIICHAT_SDK_LINKER_FLAG "-fuse-ld=lld")
  elseif(CMAKE_LINKER_TYPE STREQUAL "MOLD")
    set(ASCIICHAT_SDK_LINKER_FLAG "-fuse-ld=mold")
  endif()
endif()
set(ASCIICHAT_SDK_RUNTIME_PATHS "${CMAKE_BUILD_RPATH}")
list(REMOVE_ITEM ASCIICHAT_SDK_RUNTIME_PATHS "${CMAKE_BINARY_DIR}"
     "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
configure_package_config_file(
  "${CMAKE_SOURCE_DIR}/lib/cmake/ascii-chatConfig.cmake.in"
  "${CMAKE_BINARY_DIR}/lib/cmake/ascii-chatConfig.cmake"
  INSTALL_DESTINATION lib/cmake/ascii-chat)
if(ASCIICHAT_LIB_VERSION_MAJOR EQUAL 0)
  set(_sdk_compatibility SameMinorVersion)
else()
  set(_sdk_compatibility SameMajorVersion)
endif()
write_basic_package_version_file(
  "${CMAKE_BINARY_DIR}/lib/cmake/ascii-chatConfigVersion.cmake"
  VERSION "${ASCIICHAT_LIB_VERSION}"
  COMPATIBILITY ${_sdk_compatibility})
install(
  FILES "${CMAKE_BINARY_DIR}/lib/cmake/ascii-chatConfig.cmake"
  "${CMAKE_BINARY_DIR}/lib/cmake/ascii-chatConfigVersion.cmake"
  DESTINATION lib/cmake/ascii-chat
  COMPONENT Development)

# Include the selected small source-built libraries when no installed package
# exists, rather than pointing SDK consumers back into this build tree.
set(_sdk_dependency_targets)
foreach(_dependency IN ITEMS vterm utf8proc mimalloc)
  if(TARGET "${_dependency}")
    get_target_property(_alias "${_dependency}" ALIASED_TARGET)
    if(_alias)
      set(_dependency "${_alias}")
    endif()
    get_target_property(_imported "${_dependency}" IMPORTED)
    get_target_property(_type "${_dependency}" TYPE)
    if(NOT _imported AND _type MATCHES "^(STATIC_LIBRARY|SHARED_LIBRARY)$")
      list(APPEND _sdk_dependency_targets "${_dependency}")
    endif()
  endif()
endforeach()
list(REMOVE_DUPLICATES _sdk_dependency_targets)
if(_sdk_dependency_targets)
  install(
    TARGETS ${_sdk_dependency_targets}
    ARCHIVE DESTINATION lib COMPONENT Development
    LIBRARY DESTINATION lib COMPONENT Development
    RUNTIME DESTINATION bin COMPONENT Development
    PUBLIC_HEADER DESTINATION include COMPONENT Development)
endif()
if(TARGET sqlite3)
  get_target_property(_sqlite3_imported sqlite3 IMPORTED)
  if(_sqlite3_imported)
    if(NOT BUILD_SHARED_LIBS)
      install(
        FILES "$<TARGET_FILE:sqlite3>"
        DESTINATION lib
        COMPONENT Development)
    elseif(WIN32)
      install(FILES "$<TARGET_FILE:sqlite3>" DESTINATION bin COMPONENT Runtime)
      install(
        FILES "$<TARGET_LINKER_FILE:sqlite3>"
        DESTINATION lib
        COMPONENT Development)
    else()
      install(FILES "$<TARGET_FILE:sqlite3>" DESTINATION lib COMPONENT Runtime)
    endif()
  else()
    install(
      TARGETS sqlite3
      ARCHIVE DESTINATION lib COMPONENT Development
      LIBRARY DESTINATION lib COMPONENT Runtime NAMELINK_COMPONENT Development
      RUNTIME DESTINATION bin COMPONENT Runtime)
  endif()
  install(
    FILES "${_asciichat_sqlite3_include}/sqlite3.h"
    DESTINATION include/ascii-chat
    COMPONENT Development)
endif()
if(WIN32 AND TARGET ascii-chat-shared)
  install(
    TARGETS ascii-chat-shared
    ARCHIVE DESTINATION lib COMPONENT Development
    RUNTIME DESTINATION bin COMPONENT Development OPTIONAL)
endif()

# =============================================================================
# Install dependency DLLs on Windows (for dynamic builds only)
# =============================================================================
# Dynamic builds (Debug/Dev) require dependency DLLs in bin/ directory:
#   - zstd.dll, libsodium.dll, portaudio.dll, etc.
#   - asciichat.dll (already handled above, but also matched here)
#
# These DLLs are copied to build/bin by vcpkg's applocal.ps1 during linking.
# We install them to bin/ so the executable can find them at runtime.
#
# Statically linked Release builds do not install runtime DLLs.
# Debug/Dev builds need all dependency DLLs.
# =============================================================================
if(WIN32 AND NOT CMAKE_BUILD_TYPE MATCHES "Release")
  install(
    DIRECTORY "${CMAKE_BINARY_DIR}/bin/"
    DESTINATION bin
    COMPONENT Runtime
    FILES_MATCHING
    PATTERN "*.dll"
    PATTERN "*.exe" EXCLUDE)
  message(
    STATUS
      "Configured DLL installation: ${CMAKE_BINARY_DIR}/bin/*.dll → bin/ (runtime)"
  )
endif()

# Platform-specific installation paths (must be set before using
# INSTALL_DOC_DIR)
# Windows uses doc/ instead of share/doc/ to avoid creating share/ directory
# Unix/macOS follow FHS and use share/doc/ascii-chat
if(UNIX AND NOT APPLE)
  # Linux: Follow FHS (Filesystem Hierarchy Standard)
  # Binary goes to /usr/local/bin (or user-specified prefix)
  # Documentation goes to /usr/local/share/doc/ascii-chat
  set(INSTALL_DOC_DIR "share/doc/ascii-chat"
      CACHE PATH "Documentation install directory")
elseif(APPLE)
  # macOS: Follow macOS conventions
  # Binary goes to /usr/local/bin
  # Documentation goes to /usr/local/share/doc/ascii-chat
  set(INSTALL_DOC_DIR "share/doc/ascii-chat"
      CACHE PATH "Documentation install directory")
elseif(WIN32)
  # Windows: Follow Windows conventions
  # Binary goes to Program Files/ascii-chat/bin
  # Documentation goes to Program Files/ascii-chat/doc (not
  # share/doc/ascii-chat)
  set(INSTALL_DOC_DIR "doc" CACHE PATH "Documentation install directory")
endif()

# =============================================================================
# Main Manual Page Installation (Unix only)
# =============================================================================
# Install the main ascii-chat(1) manpage - the primary documentation users get
# when they run "man ascii-chat". This is separate from the Doxygen-generated
# API manpages in man3/ which document individual functions.
#
# The manpage is generated by the 'man1' build target using --man-page-create,
# which merges the template (.1.in) with manual content (.1.content) and
# auto-generates option documentation from the options builder.
if(BUILD_EXECUTABLES AND NOT WIN32)
  # FILES installation honors CPack's staging prefix and DESTDIR.
  if(NOT ASCIICHAT_SKIP_RUNTIME_GENERATED_DOCS
     OR ASCIICHAT_ENFORCE_STATIC_RELEASE)
    install(
      FILES "${CMAKE_BINARY_DIR}/share/man/man1/ascii-chat.1"
      DESTINATION share/man/man1
      COMPONENT Runtime)
  endif()

  # Install file format documentation man pages to share/man/man5/ (section 5 =
  # file formats)
  # Process template with CMake variables, then compress at install time
  configure_file(
    "${CMAKE_SOURCE_DIR}/share/man/man5/ascii-chat.5.in"
    "${CMAKE_BINARY_DIR}/share/man/man5/ascii-chat.5"
    @ONLY)

  install(
    FILES "${CMAKE_BINARY_DIR}/share/man/man5/ascii-chat.5"
    DESTINATION share/man/man5
    COMPONENT Runtime)
endif()

# =============================================================================
# Shell Completion Scripts Generation and Installation
# =============================================================================
# Generate tab-completion scripts at build time from the options registry
# instead of maintaining static files. This ensures completions are always
# in sync with the current options and help system.
#
# The completions are generated using the unified API:
#   - registry_get_for_display() provides options to all generators
#   - Both help system and all shell generators use identical filtering logic
#
# This replaces the static completion files with auto-generated ones
# =============================================================================

# Create output directories for generated completions in proper share locations
file(
  MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/share/bash-completion/completions"
  "${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d"
  "${CMAKE_BINARY_DIR}/share/zsh/site-functions"
  "${CMAKE_BINARY_DIR}/share/powershell/Completions")

# Generate completions at build time using the binary itself
# These custom commands run after the ascii-chat binary is built
# Completions are generated directly to their proper share subdirectories
#
# CRITICAL: Use $<TARGET_FILE:ascii-chat> for DEPENDS to ensure the actual
# binary
# file is built and linked before these commands run. Without this, parallel
# builds
# might start the completions generation before linking completes.
if(BUILD_EXECUTABLES AND WIN32)
  # Windows: Use PowerShell to run commands and redirect output
  add_custom_command(
    OUTPUT
      "${CMAKE_BINARY_DIR}/share/bash-completion/completions/ascii-chat"
      "${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d/ascii-chat.fish"
      "${CMAKE_BINARY_DIR}/share/zsh/site-functions/_ascii_chat"
      "${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1"
    COMMAND
      "${CMAKE_COMMAND}"
      -E
      env
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE=y"
      powershell
      -NoProfile
      -NonInteractive
      -Command
      "& '$<TARGET_FILE:ascii-chat>' --completions bash '${CMAKE_BINARY_DIR}/share/bash-completion/completions/ascii-chat'"
    COMMAND
      "${CMAKE_COMMAND}"
      -E
      env
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE=y"
      powershell
      -NoProfile
      -NonInteractive
      -Command
      "& '$<TARGET_FILE:ascii-chat>' --completions fish '${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d/ascii-chat.fish'"
    COMMAND
      "${CMAKE_COMMAND}"
      -E
      env
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE=y"
      powershell
      -NoProfile
      -NonInteractive
      -Command
      "& '$<TARGET_FILE:ascii-chat>' --completions zsh '${CMAKE_BINARY_DIR}/share/zsh/site-functions/_ascii_chat'"
    COMMAND
      "${CMAKE_COMMAND}"
      -E
      env
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE=y"
      powershell
      -NoProfile
      -NonInteractive
      -Command
      "& '$<TARGET_FILE:ascii-chat>' --completions powershell '${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1'"
    DEPENDS $<TARGET_FILE:ascii-chat>
    COMMENT "Building shell completions"
    VERBATIM)
elseif(BUILD_EXECUTABLES AND APPLE)
  # macOS does not provide GNU timeout by default.
  add_custom_command(
    OUTPUT
      "${CMAKE_BINARY_DIR}/share/bash-completion/completions/ascii-chat"
      "${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d/ascii-chat.fish"
      "${CMAKE_BINARY_DIR}/share/zsh/site-functions/_ascii_chat"
      "${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1"
    COMMAND
      bash -c
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE='y' LSAN_OPTIONS=verbosity=0:halt_on_error=0 ASAN_OPTIONS=verbosity=0:halt_on_error=0 '$<TARGET_FILE:ascii-chat>' --completions bash '${CMAKE_BINARY_DIR}/share/bash-completion/completions/ascii-chat' >/dev/null 2>&1 < /dev/null"
    COMMAND
      bash -c
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE='y' LSAN_OPTIONS=verbosity=0:halt_on_error=0 ASAN_OPTIONS=verbosity=0:halt_on_error=0 '$<TARGET_FILE:ascii-chat>' --completions fish '${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d/ascii-chat.fish' >/dev/null 2>&1 < /dev/null"
    COMMAND
      bash -c
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE='y' LSAN_OPTIONS=verbosity=0:halt_on_error=0 ASAN_OPTIONS=verbosity=0:halt_on_error=0 '$<TARGET_FILE:ascii-chat>' --completions zsh '${CMAKE_BINARY_DIR}/share/zsh/site-functions/_ascii_chat' >/dev/null 2>&1 < /dev/null"
    COMMAND
      bash -c
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE='y' LSAN_OPTIONS=verbosity=0:halt_on_error=0 ASAN_OPTIONS=verbosity=0:halt_on_error=0 '$<TARGET_FILE:ascii-chat>' --completions powershell '${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1' >/dev/null 2>&1 < /dev/null"
    DEPENDS $<TARGET_FILE:ascii-chat>
    COMMENT "Building shell completions"
    VERBATIM)
elseif(BUILD_EXECUTABLES)
  # Unix: Use bash with timeout and environment variables
  # Suppress ASAN output to prevent exit code 1 from memory leak detection
  # during build
  add_custom_command(
    OUTPUT
      "${CMAKE_BINARY_DIR}/share/bash-completion/completions/ascii-chat"
      "${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d/ascii-chat.fish"
      "${CMAKE_BINARY_DIR}/share/zsh/site-functions/_ascii_chat"
      "${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1"
    COMMAND
      bash -c
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE='y' LSAN_OPTIONS=verbosity=0:halt_on_error=0 ASAN_OPTIONS=verbosity=0:halt_on_error=0 timeout -k 1 1.5 '$<TARGET_FILE:ascii-chat>' --completions bash '${CMAKE_BINARY_DIR}/share/bash-completion/completions/ascii-chat' >/dev/null 2>&1 < /dev/null"
    COMMAND
      bash -c
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE='y' LSAN_OPTIONS=verbosity=0:halt_on_error=0 ASAN_OPTIONS=verbosity=0:halt_on_error=0 timeout -k 1 1.5 '$<TARGET_FILE:ascii-chat>' --completions fish '${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d/ascii-chat.fish' >/dev/null 2>&1 < /dev/null"
    COMMAND
      bash -c
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE='y' LSAN_OPTIONS=verbosity=0:halt_on_error=0 ASAN_OPTIONS=verbosity=0:halt_on_error=0 timeout -k 1 1.5 '$<TARGET_FILE:ascii-chat>' --completions zsh '${CMAKE_BINARY_DIR}/share/zsh/site-functions/_ascii_chat' >/dev/null 2>&1 < /dev/null"
    COMMAND
      bash -c
      "ASCII_CHAT_QUESTION_PROMPT_RESPONSE='y' LSAN_OPTIONS=verbosity=0:halt_on_error=0 ASAN_OPTIONS=verbosity=0:halt_on_error=0 timeout -k 1 1.5 '$<TARGET_FILE:ascii-chat>' --completions powershell '${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1' >/dev/null 2>&1 < /dev/null"
    DEPENDS $<TARGET_FILE:ascii-chat>
    COMMENT "Building shell completions"
    VERBATIM)
endif()

if(BUILD_EXECUTABLES)
  if(ASCIICHAT_SKIP_RUNTIME_GENERATED_DOCS)
    add_custom_target(
      completions
      DEPENDS
        "${CMAKE_BINARY_DIR}/share/bash-completion/completions/ascii-chat"
        "${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d/ascii-chat.fish"
        "${CMAKE_BINARY_DIR}/share/zsh/site-functions/_ascii_chat"
        "${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1")
  else()
    add_custom_target(
      completions
      ALL
      DEPENDS
        "${CMAKE_BINARY_DIR}/share/bash-completion/completions/ascii-chat"
        "${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d/ascii-chat.fish"
        "${CMAKE_BINARY_DIR}/share/zsh/site-functions/_ascii_chat"
        "${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1")
  endif()
endif()

# Shell completions are generated silently as part of the build process

# =============================================================================
# Shell Completion Scripts Installation (Unix only)
# =============================================================================
# Install auto-generated tab-completion scripts for bash, zsh, and fish shells
if(UNIX)
  # Bash completions - generated at build time
  # Standard location: /usr/share/bash-completion/completions/
  # User location: ~/.local/share/bash-completion/completions/
  install(
    FILES "${CMAKE_BINARY_DIR}/share/bash-completion/completions/ascii-chat"
    DESTINATION share/bash-completion/completions
    COMPONENT Runtime
    OPTIONAL)
  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} bash completion: ${BoldBlue}ascii-chat${ColorReset} (generated) → ${BoldYellow}share/bash-completion/completions/ascii-chat${ColorReset}"
  )

  # Zsh completions - generated at build time
  # Standard location: /usr/share/zsh/site-functions/
  # User location: ~/.local/share/zsh/site-functions/ or a directory in $fpath
  install(
    FILES "${CMAKE_BINARY_DIR}/share/zsh/site-functions/_ascii_chat"
    DESTINATION share/zsh/site-functions
    COMPONENT Runtime
    OPTIONAL)
  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} zsh completion: ${BoldBlue}_ascii_chat${ColorReset} (generated) → ${BoldYellow}share/zsh/site-functions/_ascii_chat${ColorReset}"
  )

  # Fish completions - generated at build time
  # Standard location: /usr/share/fish/vendor_completions.d/
  # User location: ~/.config/fish/completions/
  install(
    FILES "${CMAKE_BINARY_DIR}/share/fish/vendor_completions.d/ascii-chat.fish"
    DESTINATION share/fish/vendor_completions.d
    COMPONENT Runtime
    OPTIONAL)
  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} fish completion: ${BoldBlue}ascii-chat.fish${ColorReset} (generated) → ${BoldYellow}share/fish/vendor_completions.d/ascii-chat.fish${ColorReset}"
  )

  # PowerShell completions (cross-platform) - generated at build time
  # Standard location: /usr/local/share/powershell/Completions/
  # User location: ~/.local/share/powershell/Completions/
  install(
    FILES "${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1"
    DESTINATION share/powershell/Completions
    COMPONENT Runtime
    OPTIONAL)
  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} powershell completion: ${BoldBlue}ascii-chat.ps1${ColorReset} (generated) → ${BoldYellow}share/powershell/Completions/ascii-chat.ps1${ColorReset}"
  )
endif()

# =============================================================================
# Shell Completion Scripts Installation (Windows)
# =============================================================================
# Install auto-generated PowerShell completion script on Windows
if(WIN32)
  # PowerShell completions - generated at build time
  # Standard location varies, but doc/completions is accessible
  # User can source from: $HOME\Documents\PowerShell\Completions\
  if(ASCIICHAT_SKIP_RUNTIME_GENERATED_DOCS)
    install(
      FILES "${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1"
      DESTINATION doc/completions
      COMPONENT Runtime
      OPTIONAL)
  else()
    install(
      FILES "${CMAKE_BINARY_DIR}/share/powershell/Completions/ascii-chat.ps1"
      DESTINATION doc/completions
      COMPONENT Runtime)
  endif()
  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} powershell completion: ${BoldBlue}ascii-chat.ps1${ColorReset} (generated) → ${BoldYellow}doc/completions/ascii-chat.ps1${ColorReset}"
  )
endif()

# =============================================================================
# Desktop Entry Installation (Linux only)
# =============================================================================
# Install .desktop file for application launchers and menus
# Note: ascii-chat is a terminal application, so Terminal=true is set
if(UNIX AND NOT APPLE)
  configure_file(
    "${CMAKE_SOURCE_DIR}/share/applications/ascii-chat.desktop.in"
    "${CMAKE_BINARY_DIR}/share/applications/ascii-chat.desktop"
    @ONLY)
  install(
    FILES "${CMAKE_BINARY_DIR}/share/applications/ascii-chat.desktop"
    DESTINATION share/applications
    COMPONENT Runtime)
  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} desktop entry: ${BoldBlue}ascii-chat.desktop${ColorReset} → ${BoldYellow}share/applications/${ColorReset}"
  )
endif()

# =============================================================================
# Application Icon Installation (Linux only)
# =============================================================================
# Install hicolor theme icons for desktop environments and software centers
# Icons are installed to share/icons/hicolor/{size}/apps/ascii-chat.png
if(UNIX AND NOT APPLE)
  # Standard icon sizes for hicolor theme
  set(_ICON_SIZES 16 24 32 48 64 128 256 512)
  foreach(_SIZE ${_ICON_SIZES})
    set(_ICON_PATH
        "${CMAKE_SOURCE_DIR}/share/icons/hicolor/${_SIZE}x${_SIZE}/apps/ascii-chat.png"
    )
    if(EXISTS "${_ICON_PATH}")
      install(
        FILES "${_ICON_PATH}"
        DESTINATION share/icons/hicolor/${_SIZE}x${_SIZE}/apps
        COMPONENT Runtime)
    endif()
  endforeach()
  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} application icons: ${BoldBlue}ascii-chat.png${ColorReset} → ${BoldYellow}share/icons/hicolor/*/apps/${ColorReset}"
  )
endif()

# =============================================================================
# AppStream Metainfo Installation (Linux only)
# =============================================================================
# Install AppStream metadata for software centers (GNOME Software, KDE Discover,
# etc.)
if(UNIX AND NOT APPLE)
  set(_metainfo_out
      "${CMAKE_BINARY_DIR}/share/metainfo/${PROJECT_BUNDLE_ID}.metainfo.xml")
  configure_file(
    "${CMAKE_SOURCE_DIR}/share/metainfo/${PROJECT_BUNDLE_ID}.metainfo.xml.in"
    "${_metainfo_out}"
    @ONLY)
  install(FILES "${_metainfo_out}" DESTINATION share/metainfo COMPONENT Runtime)
  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} AppStream metainfo: ${BoldBlue}gg.zfo.ascii-chat.metainfo.xml${ColorReset} → ${BoldYellow}share/metainfo/${ColorReset}"
  )
endif()

# =============================================================================
# Systemd Service File Installation (Linux only)
# =============================================================================
# Install systemd service file for running ascii-chat server as a daemon
# Users must enable with: systemctl --user enable ascii-chat-server
# Or system-wide: sudo systemctl enable ascii-chat-server
if(UNIX AND NOT APPLE)
  file(GLOB _systemd_services "${CMAKE_SOURCE_DIR}/share/systemd/*.service")
  set(_systemd_install_dir "${CMAKE_CURRENT_BINARY_DIR}/systemd")
  file(MAKE_DIRECTORY "${_systemd_install_dir}")
  set(ASCII_CHAT_EXECUTABLE "${CMAKE_INSTALL_FULL_BINDIR}/ascii-chat")
  foreach(_systemd_service IN LISTS _systemd_services)
    get_filename_component(_systemd_name "${_systemd_service}" NAME)
    configure_file(
      "${_systemd_service}" "${_systemd_install_dir}/${_systemd_name}"
      @ONLY)
    install(
      FILES "${_systemd_install_dir}/${_systemd_name}"
      DESTINATION lib/systemd/system
      COMPONENT Runtime)
  endforeach()
  install(
    FILES "${CMAKE_SOURCE_DIR}/share/systemd/ascii-chat.sysusers"
    DESTINATION lib/sysusers.d
    COMPONENT Runtime)
  message(
    STATUS
      "${BoldGreen}Configured${ColorReset} ascii-chat systemd services → ${BoldYellow}lib/systemd/system/${ColorReset}"
  )
endif()

# =============================================================================
# Example Configuration File Installation
# =============================================================================
# Install example config.toml with documented options
# Users can copy this to their config directory to customize
install(
  FILES "${CMAKE_SOURCE_DIR}/share/examples/config.toml"
  DESTINATION ${INSTALL_DOC_DIR}/examples
  COMPONENT Documentation)
message(
  STATUS
    "${BoldGreen}Configured${ColorReset} example config: ${BoldBlue}config.toml${ColorReset} → ${BoldYellow}${INSTALL_DOC_DIR}/examples/${ColorReset}"
)

# Install example colors.toml with documented color schemes
# Users can copy this to their config directory to customize logging colors
install(
  FILES "${CMAKE_SOURCE_DIR}/share/examples/colors.toml"
  DESTINATION ${INSTALL_DOC_DIR}/examples
  COMPONENT Documentation)
message(
  STATUS
    "${BoldGreen}Configured${ColorReset} example colors: ${BoldBlue}colors.toml${ColorReset} → ${BoldYellow}${INSTALL_DOC_DIR}/examples/${ColorReset}"
)

# Install documentation to share/doc/ascii-chat/
install(
  FILES README.md
  DESTINATION share/doc/ascii-chat
  COMPONENT Runtime
  OPTIONAL)

# Install license (if exists)
install(
  FILES LICENSE.txt
  DESTINATION share/doc/ascii-chat
  COMPONENT Runtime
  OPTIONAL)

install(
  FILES "${ASCIICHAT_THIRD_PARTY_NOTICE_FILE}"
  DESTINATION share/doc/ascii-chat
  COMPONENT Runtime)

install(
  DIRECTORY "${ASCIICHAT_THIRD_PARTY_LICENSE_DIR}/"
  DESTINATION share/doc/ascii-chat/third-party
  COMPONENT Runtime
  FILES_MATCHING)

# Install Doxygen HTML documentation (if generated)
# Doxygen HTML docs are generated in ${CMAKE_BINARY_DIR}/share/doc/html/
# Similar to DLLs, we need to explicitly install from build directory
# Platform-specific: Windows uses doc/html, Unix/macOS uses
# share/doc/ascii-chat/html
install(
  DIRECTORY "${CMAKE_BINARY_DIR}/share/doc/html/"
  DESTINATION ${INSTALL_DOC_DIR}/html
  COMPONENT Documentation
  FILES_MATCHING
  PATTERN "*.html"
  PATTERN "*.css"
  PATTERN "*.js"
  PATTERN "*.png"
  PATTERN "*.jpg"
  PATTERN "*.gif"
  PATTERN "*.svg")

# Install manpages generated by Doxygen (if they exist)
# Manpages are generated in ${CMAKE_BINARY_DIR}/share/man/man3/ with ascii-chat-
# prefix
# The install will only work if the docs target has been built first
# Note: OPTIONAL cannot be used with FILES_MATCHING, but FILES_MATCHING handles
# no matches gracefully
# FHS-compliant: Unix/macOS install to share/man/man3
if(UNIX AND NOT APPLE)
  # Unix/Linux: FHS-compliant installation to share/man/man3
  install(
    DIRECTORY "${CMAKE_BINARY_DIR}/share/man/man3/"
    DESTINATION share/man/man3
    COMPONENT Manpages
    FILES_MATCHING
    PATTERN "ascii-chat-*.3" # Only install prefixed manpages (section 3)
    PATTERN "ascii-chat-_*.3"
      EXCLUDE
      # Exclude path-based manpages (e.g. _home_user_...)
    PATTERN "*.3.gz" EXCLUDE # Exclude compressed manpages if any
    PATTERN "*.3.bz2" EXCLUDE
    PATTERN "*.3.xz" EXCLUDE)
elseif(APPLE)
  # macOS: FHS-compliant installation to share/man/man3
  install(
    DIRECTORY "${CMAKE_BINARY_DIR}/share/man/man3/"
    DESTINATION share/man/man3
    COMPONENT Manpages
    FILES_MATCHING
    PATTERN "ascii-chat-*.3" # Only install prefixed manpages (section 3)
    PATTERN "ascii-chat-_*.3"
      EXCLUDE
      # Exclude path-based manpages (e.g. _home_user_...)
    PATTERN "*.3.gz" EXCLUDE # Exclude compressed manpages if any
    PATTERN "*.3.bz2" EXCLUDE
    PATTERN "*.3.xz" EXCLUDE)
endif()

# Platform-specific installation paths are set earlier in the file (before using
# INSTALL_DOC_DIR)

# Option to install example config files (if any exist in the future)
# if(EXISTS "${CMAKE_SOURCE_DIR}/examples")
#     install(DIRECTORY examples/
#         DESTINATION share/doc/ascii-chat/examples
#         COMPONENT Documentation
#         FILES_MATCHING
#         PATTERN "*.conf"
#         PATTERN "*.toml"
#     )
# endif()

# =============================================================================
# CPack Configuration (Optional Package Generation)
# =============================================================================
# Configure CPack for generating platform-specific packages
# Generates: DEB, RPM (Linux), DMG (macOS), ZIP, NSIS/EXE (Windows)
#
# Usage:
#   cmake --build build --target package
#
# Disable with: -DUSE_CPACK=OFF
# =============================================================================

option(USE_CPACK "Enable CPack package generation" ON)

if(USE_CPACK)
  # Check if CPack is available
  if(CMAKE_VERSION VERSION_LESS "3.16")
    message(
      WARNING
        "CPack requires CMake 3.16+ (current: ${CMAKE_VERSION}). Disabling CPack."
    )
    set(USE_CPACK OFF)
  else()
    set(CPACK_THREADS ${CMAKE_BUILD_PARALLEL_LEVEL})

    # Set CPack variables BEFORE including CPack to prevent defaults
    # This ensures CPack uses the correct version and install directory
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "ascii-chat"
        CACHE STRING "Installation directory (without version)" FORCE)
    # Set version from PROJECT_VERSION (should be overridden by Version.cmake if
    # git is available)
    set(CPACK_PACKAGE_VERSION_MAJOR ${PROJECT_VERSION_MAJOR}
        CACHE STRING "Package version major" FORCE)
    set(CPACK_PACKAGE_VERSION_MINOR ${PROJECT_VERSION_MINOR}
        CACHE STRING "Package version minor" FORCE)
    set(CPACK_PACKAGE_VERSION_PATCH ${PROJECT_VERSION_PATCH}
        CACHE STRING "Package version patch" FORCE)
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}"
        CACHE STRING "Package version" FORCE)
    # Set license file BEFORE include(CPack) to prevent CPack from using default
    if(EXISTS "${CMAKE_SOURCE_DIR}/LICENSE.txt")
      set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE.txt"
          CACHE FILEPATH "License file for installers" FORCE)
    endif()

    # macOS: Create custom Welcome and ReadMe files for productbuild installer
    if(APPLE)
      file(
        WRITE "${CMAKE_BINARY_DIR}/ProductbuildWelcome.txt"
        "Welcome to ascii-chat Installer

This installer will guide you through installing ascii-chat - the first command line video chat program.

ascii-chat converts webcam video into ASCII art in real-time, enabling video chat right in your terminal."
      )

      file(
        WRITE "${CMAKE_BINARY_DIR}/ProductbuildReadMe.txt"
        "ascii-chat - ${ASCIICHAT_MOTTO_EMOJI_LOWER}
${ASCIICHAT_BRAND_REPOSITORY}

Probably the first command line video chat program. ascii-chat converts webcam video into ASCII art in real-time, enabling video chat right in your terminal - whether you're using rxvt-unicode in OpenBox, iTerm on macOS, or even a remote SSH session via PuTTY.

FEATURES
========
• Multi-party video chat with automatic grid layout (like Zoom/Google Hangouts)
• Real-time video to ASCII conversion with color support
• Audio streaming with custom mixer (compression, ducking, noise gating, filtering)
• End-to-end encryption with SSH key authentication
• Cross-platform: Linux, macOS, Windows
• Works in any terminal that supports ANSI escape sequences

WHAT'S INCLUDED
===============
This package includes:
• ascii-chat: The main executable for running video chat sessions
• libasciichat: Shared library (.dylib) and static library (.a) for developers
• C header files for integrating ascii-chat into your own projects
• CMake and pkg-config files for easy build system integration
• Developer documentation (HTML and man pages)

USAGE
=====
After installation, run:
ascii-chat [mode] --help  # Show all options (or for [mode])"
      )

      set(CPACK_RESOURCE_FILE_WELCOME
          "${CMAKE_BINARY_DIR}/ProductbuildWelcome.txt"
          CACHE FILEPATH "Welcome file for productbuild" FORCE)
      set(CPACK_RESOURCE_FILE_README
          "${CMAKE_BINARY_DIR}/ProductbuildReadMe.txt"
          CACHE FILEPATH "ReadMe file for productbuild" FORCE)
    endif()

    # Use custom STGZ header with FHS-compliant defaults (/usr/local, no
    # subdirectory)
    # CMake's default header uses current directory, not /usr/local
    # CPack will substitute @CPACK_*@ variables and calculate header length
    # automatically
    if(EXISTS "${CMAKE_SOURCE_DIR}/cmake/install/CPackSTGZHeader.sh.in")
      set(CPACK_STGZ_HEADER_FILE
          "${CMAKE_SOURCE_DIR}/cmake/install/CPackSTGZHeader.sh.in"
          CACHE FILEPATH "Custom STGZ header with /usr/local default" FORCE)
    endif()

    # On Windows, explicitly prevent CPack from creating share/ directory
    # CPack should only install what we explicitly tell it to via install()
    # commands
    # All our install() commands use doc/ (not share/doc/) on Windows, so CPack
    # shouldn't create share/
    # Explicitly set CPack to not create empty directories or use share/
    # structure
    if(WIN32)
      if(BUILD_EXECUTABLES)
        include("${CMAKE_CURRENT_LIST_DIR}/WindowsServices.cmake")
      endif()
      # Detect WiX BEFORE including CPack (required for CPACK_WIX_VERSION to
      # work)
      include("${CMAKE_SOURCE_DIR}/cmake/install/Wix.cmake")

      # Set default generator to WIX (must be before include(CPack))
      # Save the desired generator before include(CPack) overwrites it
      if(WIX_FOUND)
        set(_DESIRED_CPACK_GENERATOR "WIX")
      else()
        set(_DESIRED_CPACK_GENERATOR "ZIP")
      endif()
      set(CPACK_GENERATOR "${_DESIRED_CPACK_GENERATOR}")

      # Ensure CPack only installs explicitly defined components
      # This prevents CPack from creating empty directories based on
      # CMAKE_INSTALL_PREFIX structure
      # CPack will only install files/directories we explicitly install via
      # install() commands
      # Since all install() commands use doc/ (not share/doc/), no share/
      # directory should be created
      # Note: CPACK_COMPONENTS_ALL is set later in the component configuration
      # section,
      # but we set it here early to ensure CPack respects it
      # Manpages component is Unix-only, so exclude it on Windows
      set(CPACK_COMPONENTS_ALL Runtime Development Documentation
          CACHE STRING "CPack components to install" FORCE)
      # Explicitly set packaging install prefix to empty to prevent CPack from
      # creating share/ structure
      # CPack will use CMAKE_INSTALL_PREFIX directly without adding share/
      # subdirectories
      set(CPACK_PACKAGING_INSTALL_PREFIX ""
          CACHE
            STRING
            "Installation prefix for CPack (empty = use CMAKE_INSTALL_PREFIX directly)"
            FORCE)
      # Ensure CPack installs only what we explicitly define
      set(CPACK_INSTALL_CMAKE_PROJECTS
          "${CMAKE_BINARY_DIR};${PROJECT_NAME};ALL;/"
          CACHE STRING "CPack install projects" FORCE)
      # Run cleanup script to remove mimalloc files after install but before
      # packaging
      if(NOT WIN32)
        set(CPACK_INSTALL_SCRIPT
            "${CMAKE_SOURCE_DIR}/cmake/install/CPackRemoveMimalloc.cmake"
            CACHE FILEPATH "Post-install cleanup script" FORCE)
      endif()
    else()
      # On macOS/Unix, explicitly set which components to package
      # This prevents CPack from creating an "Unspecified" component for
      # unassigned files
      # Manpages component is Unix/macOS only
      set(CPACK_COMPONENTS_ALL Runtime Development Documentation Manpages
          CACHE STRING "CPack components to install" FORCE)

      # On macOS, don't use CPACK_PACKAGE_INSTALL_DIRECTORY (it causes
      # /Applications/ prefix)
      # This variable is for Windows installers (NSIS/WIX) and productbuild
      # doesn't use it correctly
      if(APPLE)
        set(CPACK_PACKAGE_INSTALL_DIRECTORY ""
            CACHE STRING "Installation directory (empty for macOS)" FORCE)
        # Note: CPACK_PACKAGING_INSTALL_PREFIX is set per-generator in
        # CPackProjectConfig.cmake
        # This allows different prefixes for productbuild (/usr/local) vs
        # STGZ/TGZ (/)

        # Set CMP0161 policy to suppress warning about
        # CPACK_PRODUCTBUILD_DOMAINS
        # NEW behavior: CPACK_PRODUCTBUILD_DOMAINS defaults to true
        if(POLICY CMP0161)
          cmake_policy(SET CMP0161 NEW)
        endif()
      endif()
    endif()

    # Set DEB/RPM dependencies and metadata BEFORE include(CPack)
    # Runtime dependencies for the ascii-chat executable (shared lib linked).
    # These are the libraries the shared lib (libasciichat.so) links at runtime.
    # Bundled deps (BearSSL, yyjson, WebRTC AEC3) are statically linked and not
    # listed.
    # libdatachannel is statically linked (not packaged in distros).
    if(UNIX AND NOT APPLE)
      set(CPACK_DEBIAN_PACKAGE_DEPENDS
          "libsodium23, libzstd1, libportaudio2, libopus0, libpcre2-8-0, libfreetype6 | libfreetype-dev, libfontconfig1, libssl3 | libssl3t64, libminiupnpc17, libwebsockets19 | libwebsockets19t64, libuv1 | libuv1t64"
      )
      set(CPACK_RPM_PACKAGE_REQUIRES
          "libsodium, libzstd, portaudio, opus, pcre2, freetype, fontconfig, openssl-libs, miniupnpc-libs, libwebsockets, libuv"
      )
      if(NOT USE_MUSL)
        string(APPEND CPACK_DEBIAN_PACKAGE_DEPENDS ", libfftw3-double3")
        string(APPEND CPACK_RPM_PACKAGE_REQUIRES ", fftw-libs-double")
      endif()
      if(ICU_VERSION AND NOT USE_MUSL)
        string(REGEX MATCH "^[0-9]+" _icu_major "${ICU_VERSION}")
        string(APPEND CPACK_DEBIAN_PACKAGE_DEPENDS ", libicu${_icu_major}")
        string(APPEND CPACK_RPM_PACKAGE_REQUIRES ", libicu")
      endif()
      if(USE_MIMALLOC)
        set(CPACK_DEBIAN_PACKAGE_DEPENDS
            "${CPACK_DEBIAN_PACKAGE_DEPENDS}, libmimalloc2.0 | libmimalloc-dev")
        set(CPACK_RPM_PACKAGE_REQUIRES "${CPACK_RPM_PACKAGE_REQUIRES}, mimalloc"
        )
      endif()

      # RPM-specific metadata (must be set BEFORE include(CPack))
      # Use CACHE FORCE to ensure these values persist through CPack's
      # initialization
      set(CPACK_RPM_PACKAGE_LICENSE "MIT"
          CACHE STRING "RPM package license" FORCE)
      set(CPACK_RPM_PACKAGE_GROUP "Applications/Networking"
          CACHE STRING "RPM package group" FORCE)
      set(CPACK_RPM_PACKAGE_DESCRIPTION "${CPACK_PACKAGE_DESCRIPTION}"
          CACHE STRING "RPM package description" FORCE)

      # DEB-specific metadata (must be set BEFORE include(CPack))
      # Debian packages need proper section, priority, and homepage
      set(CPACK_DEBIAN_PACKAGE_SECTION "net"
          CACHE STRING "DEB package section" FORCE)
      set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional"
          CACHE STRING "DEB package priority" FORCE)
      set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "${CPACK_PACKAGE_HOMEPAGE_URL}"
          CACHE STRING "DEB package homepage" FORCE)
    endif()

    # Set package file name BEFORE include(CPack)
    # Determine OS name (use "macOS" instead of "Darwin")
    if(APPLE)
      set(_PACKAGE_OS "macOS")
    elseif(WIN32)
      set(_PACKAGE_OS "Windows")
    else()
      set(_PACKAGE_OS "${CMAKE_SYSTEM_NAME}")
    endif()

    # Normalize architecture name to lowercase amd64/arm64
    if(VCPKG_TARGET_TRIPLET MATCHES "^arm64-"
       OR CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
      set(_PACKAGE_ARCH "arm64")
    elseif(VCPKG_TARGET_TRIPLET MATCHES "^x64-"
           OR CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
      set(_PACKAGE_ARCH "amd64")
    else()
      set(_PACKAGE_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
    endif()

    # Set CPack variables to use normalized architecture
    # CPACK_SYSTEM_NAME: Used by some generators instead of CMAKE_SYSTEM_NAME
    # CPACK_PACKAGE_ARCHITECTURE: Used by generators that don't have
    # format-specific variables
    # This ensures DEB/RPM/etc all use "amd64" instead of "x86_64"
    set(CPACK_SYSTEM_NAME "${_PACKAGE_OS}")
    set(CPACK_PACKAGE_ARCHITECTURE "${_PACKAGE_ARCH}")

    set(CPACK_PACKAGE_FILE_NAME
        "${CPACK_PACKAGE_NAME}-${PROJECT_VERSION}-${_PACKAGE_OS}-${_PACKAGE_ARCH}"
    )

    # Set CPack project config file for per-generator settings (e.g., install
    # prefix)
    # This file is processed at cpack runtime, allowing different prefixes per
    # generator:
    #   - STGZ/TGZ: "/" for relative paths (Homebrew compatibility)
    #   - productbuild: "/usr/local" for standard macOS .pkg location
    #   - DEB/RPM: "/usr" for Linux FHS compliance
    set(CPACK_PROJECT_CONFIG_FILE
        "${CMAKE_SOURCE_DIR}/cmake/install/CPackProjectConfig.cmake")

    # =========================================================================
    # Platform-Specific Package Generators (MUST be before include(CPack))
    # =========================================================================
    # Each generator is configured in its own module file in cmake/install/
    # This keeps Install.cmake clean and makes it easy to maintain each format
    #
    # IMPORTANT: These includes MUST happen BEFORE include(CPack) because:
    # 1. include(CPack) generates CPackConfig.cmake with the current
    # CPACK_GENERATOR value
    # 2. Any generators added AFTER include(CPack) won't appear in
    # CPackConfig.cmake
    # 3. CPack reads CPACK_GENERATOR from CPackConfig.cmake at package time

    # Initialize generator list (will be appended by each module)
    # On Windows, preserve the WIX generator that was set earlier in this file
    if(NOT WIN32)
      set(CPACK_GENERATOR "")
    endif()

    if(UNIX AND NOT APPLE)
      # Linux: STGZ, TGZ, DEB, RPM
      include("${CMAKE_SOURCE_DIR}/cmake/install/Stgz.cmake")
      include("${CMAKE_SOURCE_DIR}/cmake/install/Archive.cmake")
      include("${CMAKE_SOURCE_DIR}/cmake/install/Deb.cmake")
      include("${CMAKE_SOURCE_DIR}/cmake/install/Rpm.cmake")

    elseif(APPLE)
      # macOS: STGZ, TGZ, productbuild
      include("${CMAKE_SOURCE_DIR}/cmake/install/Stgz.cmake")
      include("${CMAKE_SOURCE_DIR}/cmake/install/Archive.cmake")
      include("${CMAKE_SOURCE_DIR}/cmake/install/Productbuild.cmake")

    elseif(WIN32)
      # Windows: WIX, NSIS, ZIP
      # WiX was already included earlier for CPACK_WIX_VERSION to work
      # NSIS and Archive modules append to generator list
      include("${CMAKE_SOURCE_DIR}/cmake/install/Archive.cmake")
      include("${CMAKE_SOURCE_DIR}/cmake/install/Nsis.cmake")

      # Set default message for Windows
      if(WIX_FOUND)
        message(
          STATUS
            "${Yellow}CPack:${ColorReset} Default generator: ${Magenta}WIX${ColorReset} (MSI installer)"
        )
      else()
        message(
          STATUS
            "${Yellow}CPack:${ColorReset} Default generator: ${Magenta}ZIP${ColorReset} (${BoldBlue}WiX${ColorReset} not found)"
        )
      endif()

    else()
      # Unknown platform: fallback to archive formats
      include("${CMAKE_SOURCE_DIR}/cmake/install/Archive.cmake")
    endif()

    message(
      STATUS
        "${Yellow}CPack:${ColorReset} Generators: ${Magenta}${CPACK_GENERATOR}${ColorReset}"
    )

    include(CPack)

    # After include(CPack), enable binary generators for desired package types
    # CPack sets all CPACK_BINARY_* to OFF by default, we need to enable the
    # ones we want
    # These control which generators actually run when "make package" is called
    if(APPLE)
      set(CPACK_BINARY_STGZ ON CACHE BOOL "Enable STGZ generator" FORCE)
      set(CPACK_BINARY_TGZ ON CACHE BOOL "Enable TGZ generator" FORCE)
      set(CPACK_BINARY_PRODUCTBUILD ON
          CACHE BOOL "Enable productbuild generator" FORCE)
    elseif(UNIX)
      set(CPACK_BINARY_STGZ ON CACHE BOOL "Enable STGZ generator" FORCE)
      set(CPACK_BINARY_TGZ ON CACHE BOOL "Enable TGZ generator" FORCE)
      set(CPACK_BINARY_DEB ON CACHE BOOL "Enable DEB generator" FORCE)
      set(CPACK_BINARY_RPM ON CACHE BOOL "Enable RPM generator" FORCE)
    elseif(WIN32)
      # Windows generators are handled separately (WIX/NSIS/ZIP)
      set(CPACK_BINARY_ZIP ON CACHE BOOL "Enable ZIP generator" FORCE)
      if(WIX_FOUND)
        set(CPACK_BINARY_WIX ON CACHE BOOL "Enable WIX generator" FORCE)
      endif()
    endif()

    # After include(CPack), restore CPACK_GENERATOR with our desired default
    # CPack auto-detects generators and overwrites our setting
    if(WIN32 AND DEFINED _DESIRED_CPACK_GENERATOR)
      # Start with the desired default generator
      set(CPACK_GENERATOR "${_DESIRED_CPACK_GENERATOR}")
    endif()
  endif()

  # =========================================================================
  # Basic CPack Configuration
  # =========================================================================
  # Note: CPACK_PACKAGE_NAME, CPACK_PACKAGE_VENDOR,
  # CPACK_PACKAGE_DESCRIPTION_SUMMARY,
  # CPACK_PACKAGE_DESCRIPTION, CPACK_PACKAGE_CONTACT, and
  # CPACK_PACKAGE_HOMEPAGE_URL
  # are all set in cmake/ProjectConstants.cmake

  # Version is already set before include(CPack) above
  # Re-set with CACHE FORCE to ensure it's not overridden
  set(CPACK_PACKAGE_VERSION_MAJOR ${PROJECT_VERSION_MAJOR}
      CACHE STRING "Package version major" FORCE)
  set(CPACK_PACKAGE_VERSION_MINOR ${PROJECT_VERSION_MINOR}
      CACHE STRING "Package version minor" FORCE)
  set(CPACK_PACKAGE_VERSION_PATCH ${PROJECT_VERSION_PATCH}
      CACHE STRING "Package version patch" FORCE)
  set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}"
      CACHE STRING "Package version" FORCE)

  # Log version being used for packages
  message(
    STATUS
      "${Yellow}CPack:${ColorReset} Using version ${BoldGreen}${CPACK_PACKAGE_VERSION}${ColorReset} for packages (from PROJECT_VERSION=${BoldGreen}${PROJECT_VERSION}${ColorReset})"
  )

  # License file is already set before include(CPack) above
  # Re-set with CACHE FORCE to ensure CPack doesn't override it
  if(EXISTS "${CMAKE_SOURCE_DIR}/LICENSE.txt")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE.txt"
        CACHE FILEPATH "License file for installers" FORCE)
    message(
      STATUS
        "${Yellow}CPack:${ColorReset} Using ${BoldBlue}LICENSE.txt${ColorReset} for installers"
    )
  elseif(EXISTS "${CMAKE_SOURCE_DIR}/LICENSE")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE"
        CACHE FILEPATH "License file for installers" FORCE)
    message(
      STATUS
        "${Yellow}CPack:${ColorReset} Using ${BoldBlue}LICENSE${ColorReset} for installers"
    )
  endif()

  # Output directory
  set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/packages")

  # =========================================================================
  # Binary Stripping Configuration
  # =========================================================================
  # Strip binaries and libraries to reduce package size
  # This removes debugging symbols and other unnecessary data
  # CPACK_STRIP_FILES is a list of files (relative to install prefix) that CPack
  # will strip
  # When this list is populated, CPack automatically strips the files during
  # packaging

  # On Unix platforms, explicitly list files to strip
  # CPack uses the 'strip' command (or CMAKE_STRIP if set)
  # Note: For versioned libraries (libasciichat.so → libasciichat.so.X →
  # libasciichat.so.X.Y.Z),
  # strip follows symlinks so specifying the linker name strips the real
  # versioned file
  if(UNIX AND NOT APPLE)
    # List of files to strip (relative to install prefix)
    set(CPACK_STRIP_FILES "bin/ascii-chat") # Main executable

    # Only include shared library if it was built (musl builds don't support
    # shared libs)
    if(TARGET ascii-chat-shared)
      list(APPEND CPACK_STRIP_FILES "lib/libasciichat.so") # Shared library
                                                           # symlink → real
                                                           # versioned file
    endif()

    message(
      STATUS
        "${Yellow}CPack:${ColorReset} Binary stripping ${BoldGreen}enabled${ColorReset} for ${BoldBlue}${CPACK_STRIP_FILES}"
    )
  elseif(APPLE)
    set(CPACK_STRIP_FILES "bin/ascii-chat") # Main executable

    # Only include shared library if it was built
    if(TARGET ascii-chat-shared)
      list(APPEND CPACK_STRIP_FILES "lib/libasciichat.dylib") # Shared library
                                                              # symlink → real
                                                              # versioned file
    endif()

    message(
      STATUS
        "${Yellow}CPack:${ColorReset} Binary stripping ${BoldGreen}enabled${ColorReset} for ${BoldBlue}${CPACK_STRIP_FILES}"
    )
  elseif(WIN32)
    # Windows: Use llvm-strip if available (for Clang builds)
    # Note: MSVC uses different tools, but this project uses Clang
    # Use centralized ASCIICHAT_LLVM_STRIP_EXECUTABLE from FindPrograms.cmake
    if(ASCIICHAT_LLVM_STRIP_EXECUTABLE)
      set(CMAKE_STRIP "${ASCIICHAT_LLVM_STRIP_EXECUTABLE}"
          CACHE FILEPATH "Strip tool for CPack" FORCE)
      set(CPACK_STRIP_FILES
          "bin/ascii-chat.exe" # Main executable
          "bin/asciichat.dll" # Shared library (if dynamic build)
          "lib/asciichat.dll" # Shared library (development copy)
      )
      message(
        STATUS
          "${BoldYellow}CPack:${ColorReset} Binary stripping ${BoldGreen}enabled${ColorReset} using ${BoldBlue}llvm-strip${ColorReset} for ${BoldBlue}${CPACK_STRIP_FILES}"
      )
    else()
      message(
        STATUS
          "${BoldRed}CPack:${ColorReset} Binary stripping ${Yellow}disabled${ColorReset} ${BoldRed}(ASCIICHAT_LLVM_STRIP_EXECUTABLE not found)${ColorReset}"
      )
    endif()
  endif()

  # Installation directory (without version for NSIS)
  # Set again after include(CPack) to ensure it overrides CPack's default
  # CPack's default is "${CPACK_PACKAGE_NAME} ${CPACK_PACKAGE_VERSION}" which we
  # don't want
  set(CPACK_PACKAGE_INSTALL_DIRECTORY "${CPACK_PACKAGE_NAME}"
      CACHE STRING "Installation directory (without version)" FORCE)

  # =========================================================================
  # Component Groups Configuration (Global - applies to all generators)
  # =========================================================================
  # Note: Using "RuntimeGroup" and "DevelopmentGroup" as internal group IDs
  # to avoid NSIS naming conflicts with component names "Runtime" and
  # "Development"
  # Component Groups (legacy API - also set via cpack_add_component_group below)
  set(CPACK_COMPONENT_RUNTIME_GROUP "RUNTIMEGROUP")
  set(CPACK_COMPONENT_DEVELOPMENT_GROUP "DEVELOPMENTGROUP")
  set(CPACK_COMPONENT_DOCUMENTATION_GROUP "DEVELOPMENTGROUP")
  if(NOT WIN32)
    set(CPACK_COMPONENT_MANPAGES_GROUP "DEVELOPMENTGROUP")
  endif()

  # Runtime Group
  set(CPACK_COMPONENT_GROUP_RUNTIMEGROUP_DISPLAY_NAME "Runtime")
  set(CPACK_COMPONENT_GROUP_RUNTIMEGROUP_DESCRIPTION "The ascii-chat executable"
  )
  set(CPACK_COMPONENT_GROUP_RUNTIMEGROUP_EXPANDED ON)

  # Development Group
  set(CPACK_COMPONENT_GROUP_DEVELOPMENTGROUP_DISPLAY_NAME "Development")
  set(CPACK_COMPONENT_GROUP_DEVELOPMENTGROUP_DESCRIPTION
      "Code with libasciichat")
  set(CPACK_COMPONENT_GROUP_DEVELOPMENTGROUP_EXPANDED OFF)

  # Component descriptions
  set(CPACK_COMPONENT_RUNTIME_DISPLAY_NAME "Application")
  set(CPACK_COMPONENT_RUNTIME_DESCRIPTION
      "The main ascii-chat executable for video chat")
  set(CPACK_COMPONENT_RUNTIME_REQUIRED ON)

  set(CPACK_COMPONENT_DEVELOPMENT_DISPLAY_NAME "Libraries and Headers")
  set(CPACK_COMPONENT_DEVELOPMENT_DESCRIPTION
      "ascii-chat's shared library and C header Files for development")
  set(CPACK_COMPONENT_DEVELOPMENT_DISABLED OFF)

  set(CPACK_COMPONENT_DOCUMENTATION_DISPLAY_NAME "Developer Documentation")
  set(CPACK_COMPONENT_DOCUMENTATION_DESCRIPTION
      "Developer HTML documentation generated with Doxygen")
  set(CPACK_COMPONENT_DOCUMENTATION_DISABLED OFF)

  # Manpages component - only on Unix platforms
  if(NOT WIN32)
    set(CPACK_COMPONENT_MANPAGES_DISPLAY_NAME "Manual Pages")
    set(CPACK_COMPONENT_MANPAGES_DESCRIPTION
        "Unix man pages generated with Doxygen")
    set(CPACK_COMPONENT_MANPAGES_DISABLED OFF)
  endif()

  # =========================================================================
  # Component Configuration
  # =========================================================================
  # Configure components for installation organized into Runtime and Development
  # groups
  # Using CPack module functions for proper component configuration

  # Load CPack component helper functions
  include(CPackComponent)

  # -------------------------------------------------------------------------
  # Component Group Definitions
  # -------------------------------------------------------------------------
  # Note: Using "RuntimeGroup" and "DevelopmentGroup" as internal IDs
  # to avoid NSIS naming conflicts with component names "Runtime" and
  # "Development"
  # Display names are still "Runtime" and "Development" for the user

  # Runtime group - components needed to run ascii-chat
  cpack_add_component_group(
    RuntimeGroup
    DISPLAY_NAME "ascii-chat"
    DESCRIPTION
      "Terminal video chat application - the ascii-chat executable and user documentation"
    EXPANDED)

  # Development group - components needed to develop with ascii-chat
  cpack_add_component_group(
    DevelopmentGroup
    DISPLAY_NAME "libasciichat"
    DESCRIPTION
      "Development package - libraries, headers, API documentation, and build system integration files"
  )

  # -------------------------------------------------------------------------
  # Installation Types (NSIS only)
  # -------------------------------------------------------------------------
  # Full: Everything (default)
  cpack_add_install_type(Full DISPLAY_NAME "Full")

  # User: Just the runtime application (for end users)
  cpack_add_install_type(User DISPLAY_NAME "User")

  # Developer: Runtime + libraries + documentation (for developers)
  cpack_add_install_type(Developer DISPLAY_NAME "Developer")

  # -------------------------------------------------------------------------
  # Runtime Components
  # -------------------------------------------------------------------------
  cpack_add_component(
    Runtime
    DISPLAY_NAME "Application"
    DESCRIPTION "ascii-chat executable - the main application binary"
    GROUP RuntimeGroup
    INSTALL_TYPES Full User Developer
    REQUIRED)

  # -------------------------------------------------------------------------
  # Development Components
  # -------------------------------------------------------------------------
  # Manpages component - only on Unix platforms (not meaningful on Windows)
  if(NOT WIN32)
    cpack_add_component(
      Manpages
      DISPLAY_NAME "Man Pages"
      DESCRIPTION
        "Unix manual pages (man pages) for API documentation and library functions"
      GROUP DevelopmentGroup
      DEPENDS Runtime
      INSTALL_TYPES Full Developer)
  endif()

  cpack_add_component(
    Development
    DISPLAY_NAME "Headers and Libraries"
    DESCRIPTION
      "C header files and libraries for writing code that uses libasciichat"
    GROUP DevelopmentGroup
    INSTALL_TYPES Full Developer)

  cpack_add_component(
    Documentation
    DISPLAY_NAME "Documentation"
    DESCRIPTION "Developer documentation including README, LICENSE, HTML docs"
    GROUP DevelopmentGroup
    INSTALL_TYPES Full Developer)

  message(STATUS "${Yellow}CPack:${ColorReset} Package generation enabled")
  message(
    STATUS
      "${Yellow}CPack:${ColorReset} Package will be created in: ${BoldBlue}${CPACK_PACKAGE_DIRECTORY}${ColorReset}"
  )
  message(
    STATUS
      "${Yellow}CPack:${ColorReset} Generators: ${Magenta}${CPACK_GENERATOR}${ColorReset}"
  )

  # =========================================================================
  # Custom Package Generator Targets
  # =========================================================================
  # Create individual targets for each package type
  # Usage: cmake --build build --target package-wix
  #        cmake --build build --target package-nsis
  #        etc.

  # All supported CPack generators
  set(ALL_CPACK_GENERATORS
      ZIP
      TGZ
      TBZ2
      TXZ # Archive formats (cross-platform)
      STGZ # Self-extracting shell script (Unix)
      DEB
      RPM # Linux package managers
      WIX
      NSIS # Windows installers
      productbuild # macOS installers
      7Z # 7-Zip archive
      IFW # Qt Installer Framework
      FREEBSD # FreeBSD pkg
  )

  # Create a target for each generator
  foreach(GENERATOR ${ALL_CPACK_GENERATORS})
    string(TOLOWER "${GENERATOR}" generator_lower)
    add_custom_target(
      package-${generator_lower}
      COMMAND ${CMAKE_CPACK_COMMAND} -G ${GENERATOR}
      WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
      COMMENT "Creating ${GENERATOR} package..."
      VERBATIM)
  endforeach()

  # Main package target - builds everything then creates packages
  # Builds: executable, static lib, shared lib, docs, then all enabled packages
  # Note: CMake reserves "package" target name, so we use "package-all"
  add_custom_target(
    package-all
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target ascii-chat
    COMMAND
      ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target ascii-chat-shared
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target docs
    COMMAND ${CMAKE_CPACK_COMMAND}
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Building all targets and creating packages..."
    VERBATIM)

  message(
    STATUS
      "${Yellow}CPack:${ColorReset} Package targets: ${BoldBlue}package${ColorReset} (default), ${BoldBlue}package-all${ColorReset} (builds all first), ${BoldBlue}package-wix${ColorReset}, ${BoldBlue}package-nsis${ColorReset}, etc."
  )

else()
  message(
    STATUS
      "${Red}CPack:${ColorReset} Package generation disabled (set USE_CPACK=ON to enable)"
  )
endif()

install(
  FILES "${ASCIICHAT_OPTION_OUTPUT}/ascii-chat/options/value.h"
  "${ASCIICHAT_OPTION_OUTPUT}/ascii-chat/options/service.h"
  "${ASCIICHAT_OPTION_OUTPUT}/ascii-chat/options/default.h"
  "${ASCIICHAT_OPTION_OUTPUT}/ascii-chat/options/mode.h"
  DESTINATION include/ascii-chat/options
  COMPONENT Development)
install(
  FILES "${ASCIICHAT_OPTION_OUTPUT}/ascii-chat/media/codec-values.h"
  DESTINATION include/ascii-chat/media
  COMPONENT Development)
install(
  FILES "${ASCIICHAT_OPTION_OUTPUT}/ascii-chat/brand.h"
  DESTINATION include/ascii-chat
  COMPONENT Development)
