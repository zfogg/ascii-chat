# =============================================================================
# Platform-Specific System Libraries Configuration
# =============================================================================
# Configures platform-specific system libraries and frameworks
#
# Platform-specific library detection:
#   - Windows: Windows system libraries (ws2_32, user32, advapi32, etc.)
#   - macOS: Apple frameworks (Foundation, AVFoundation, CoreMedia, CoreVideo)
#   - Linux: Threads, Linux-specific libraries
#
# Prerequisites (must be set before including this file):
#   - WIN32, PLATFORM_DARWIN, PLATFORM_LINUX: Platform detection variables
#   - CATCH2_FOUND: Whether Catch2 v3 test framework was found
#
# Outputs (variables set by this file):
#   Windows:
#     - WS2_32_LIB, USER32_LIB, ADVAPI32_LIB, DBGHELP_LIB: System libraries
# - MF_LIB, MFPLAT_LIB, MFREADWRITE_LIB, MFUUID_LIB: Media Foundation libraries
#     - OLE32_LIB: OLE library
#   macOS:
#     - FOUNDATION_FRAMEWORK, AVFOUNDATION_FRAMEWORK
#     - COREMEDIA_FRAMEWORK, COREVIDEO_FRAMEWORK
#   Linux:
#     - CMAKE_THREAD_LIBS_INIT: Thread library
#     - Plus Catch2 test dependencies (if CATCH2_FOUND)
# =============================================================================

if(WIN32)
  # =============================================================================
  # Windows System Libraries
  # =============================================================================
  # Standard Windows system libraries for native builds
  set(WS2_32_LIB ws2_32) # Windows Sockets 2 (networking)
  set(USER32_LIB user32) # Windows User Interface
  set(ADVAPI32_LIB advapi32) # Advanced Windows API (registry, crypto, etc.)
  set(DBGHELP_LIB dbghelp) # Debug help library (stack traces, symbols)
  set(OLE32_LIB ole32) # Object Linking and Embedding

  # Media Foundation libraries (for webcam support)
  set(MF_LIB mf) # Media Foundation core
  set(MFPLAT_LIB mfplat) # Media Foundation platform
  set(MFREADWRITE_LIB mfreadwrite) # Media Foundation read/write
  set(MFUUID_LIB mfuuid) # Media Foundation UUIDs

else()
  # =============================================================================
  # Unix-Like Platform Libraries (macOS/Linux)
  # =============================================================================

  if(PLATFORM_DARWIN)
    # =============================================================================
    # macOS Frameworks
    # =============================================================================
    find_library(FOUNDATION_FRAMEWORK Foundation REQUIRED)
    find_library(AVFOUNDATION_FRAMEWORK AVFoundation REQUIRED)
    find_library(COREMEDIA_FRAMEWORK CoreMedia REQUIRED)
    find_library(COREVIDEO_FRAMEWORK CoreVideo REQUIRED)
    find_library(IOKIT_FRAMEWORK IOKit REQUIRED)

    # Audio frameworks (required for static portaudio)
    find_library(COREAUDIO_FRAMEWORK CoreAudio REQUIRED)
    if(NOT PLATFORM_IOS)
      find_library(AUDIOUNIT_FRAMEWORK AudioUnit REQUIRED)
    endif()
    find_library(AUDIOTOOLBOX_FRAMEWORK AudioToolbox REQUIRED)
    find_library(CORESERVICES_FRAMEWORK CoreServices REQUIRED)

  elseif(PLATFORM_LINUX)
    # =============================================================================
    # Linux System Libraries
    # =============================================================================
    find_package(Threads REQUIRED)

    # Audio libraries (required for static portaudio with JACK support)
    # Skip jack for musl builds since ALSA is built without jack support
    if(NOT USE_MUSL)
      find_library(JACK_LIB jack)
      if(NOT JACK_LIB)
        message(
          WARNING
            "libjack not found - PortAudio JACK support will be unavailable")
      endif()
    else()
      message(
        STATUS
          "Skipping jack library for musl build (ALSA built without jack support)"
      )
      set(JACK_LIB "")
    endif()

    # Linux library search paths (Debian/Ubuntu multiarch and Arch/Fedora
    # standard paths)
    # Use CMAKE_LIBRARY_ARCHITECTURE for correct multiarch path on ARM/x86_64
    if(CMAKE_LIBRARY_ARCHITECTURE)
      target_link_directories(
        asciichat-project-options
        INTERFACE
          /usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}
          /lib/${CMAKE_LIBRARY_ARCHITECTURE} /usr/lib /lib)
    else()
      target_link_directories(asciichat-project-options INTERFACE /usr/lib /lib)
    endif()
  endif()

  if(PLATFORM_IOS)
    unset(AUDIOUNIT_FRAMEWORK CACHE)
    set(AUDIOUNIT_FRAMEWORK "")
  endif()
endif()

# Stable dependency-module contract for platform libraries.  Consumers link
# this interface target instead of reaching into platform-specific variables.
if(NOT TARGET asciichat-platform)
  add_library(asciichat-platform INTERFACE)
endif()
if(WIN32)
  target_link_libraries(
    asciichat-platform
    INTERFACE
      ${WS2_32_LIB}
      ${USER32_LIB}
      ${ADVAPI32_LIB}
      ${DBGHELP_LIB}
      ${MF_LIB}
      ${MFPLAT_LIB}
      ${MFREADWRITE_LIB}
      ${MFUUID_LIB}
      ${OLE32_LIB})
elseif(PLATFORM_DARWIN)
  target_link_libraries(
    asciichat-platform
    INTERFACE
      ${FOUNDATION_FRAMEWORK}
      ${AVFOUNDATION_FRAMEWORK}
      ${COREMEDIA_FRAMEWORK}
      ${COREVIDEO_FRAMEWORK}
      ${IOKIT_FRAMEWORK}
      ${COREAUDIO_FRAMEWORK}
      ${AUDIOTOOLBOX_FRAMEWORK}
      ${CORESERVICES_FRAMEWORK})
  if(NOT PLATFORM_IOS)
    target_link_libraries(asciichat-platform INTERFACE ${AUDIOUNIT_FRAMEWORK})
  endif()
elseif(PLATFORM_LINUX)
  target_link_libraries(asciichat-platform INTERFACE Threads::Threads)
  if(JACK_LIB AND NOT USE_MUSL)
    target_link_libraries(asciichat-platform INTERFACE ${JACK_LIB})
  endif()
endif()
