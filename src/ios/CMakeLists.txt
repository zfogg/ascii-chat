if(NOT PLATFORM_IOS)
  return()
endif()

enable_language(Swift)

# The iOS entry point reuses the same caption API as the native client.  Make
# the existing Whisper target available here rather than leaving the shared
# caption bridge unresolved at the final link.
if(whisper_DIR)
  find_package(whisper 1.9.6 CONFIG REQUIRED)
else()
  include("${PROJECT_SOURCE_DIR}/cmake/deps/Whisper.cmake")
  asciichat_add_bundled_whisper()
endif()

# Keep app metadata in the shared CMake variable/template pipeline so Ninja
# and Xcode consume the same generated plist and Swift build constants.
set(ASCIICHAT_IOS_BUNDLE_IDENTIFIER "com.ascii-chat.ios" CACHE STRING
    "iOS application bundle identifier")
set(ASCIICHAT_IOS_DISPLAY_NAME "ascii-chat" CACHE STRING
    "iOS application display name")
set(ASCIICHAT_IOS_DEPLOYMENT_TARGET "17.0" CACHE STRING
    "Minimum iOS version supported by the native app")
set(ASCIICHAT_IOS_BUILD_NUMBER
    "${PROJECT_VERSION_MAJOR}${PROJECT_VERSION_MINOR}${PROJECT_VERSION_PATCH}"
    CACHE STRING "iOS application build number")
set(ASCIICHAT_IOS_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/AsciiChat-Info.plist")
set(ASCIICHAT_IOS_BUILD_CONFIGURATION
    "${CMAKE_CURRENT_BINARY_DIR}/IOSBuildConfiguration.swift")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
               "${ASCIICHAT_IOS_INFO_PLIST}" @ONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/IOSBuildConfiguration.swift.in"
               "${ASCIICHAT_IOS_BUILD_CONFIGURATION}" @ONLY)

unset(IOS_CA_CERTIFICATE_BUNDLE CACHE)
foreach(
  _ios_ca_candidate
  /usr/local/opt/ca-certificates/share/ca-certificates/cacert.pem
  /opt/homebrew/opt/ca-certificates/share/ca-certificates/cacert.pem
  /usr/local/etc/openssl/cert.pem /etc/ssl/cert.pem)
  if(EXISTS "${_ios_ca_candidate}")
    set(IOS_CA_CERTIFICATE_BUNDLE "${_ios_ca_candidate}")
    break()
  endif()
endforeach()
if(NOT IOS_CA_CERTIFICATE_BUNDLE)
  message(
    FATAL_ERROR "iOS builds require a PEM CA bundle (ca-certificates.pem)")
endif()
set(IOS_CA_CERTIFICATE_RESOURCE
    "${CMAKE_CURRENT_BINARY_DIR}/ca-certificates.pem")
configure_file(
  "${IOS_CA_CERTIFICATE_BUNDLE}" "${IOS_CA_CERTIFICATE_RESOURCE}"
  COPYONLY)

add_executable(
  ascii-chat-ios-app
  AsciiChatApp.swift
  "${ASCIICHAT_IOS_BUILD_CONFIGURATION}"
  IOSKeyboardHandler.swift
  IOSKeyboardInput.swift
  IOSSessionModel.swift
  ${CMAKE_SOURCE_DIR}/lib/ios/render_bridge.c
  ${CMAKE_SOURCE_DIR}/lib/ios/stdin_bridge.c
  ${CMAKE_SOURCE_DIR}/lib/audio/ios_portaudio.m
  ${CMAKE_SOURCE_DIR}/lib/video/webcam/ios/camera.c
  ${CMAKE_SOURCE_DIR}/lib/video/webcam/ios/permissions.m
  ${CMAKE_SOURCE_DIR}/src/captions.c
  ${CMAKE_SOURCE_DIR}/src/caption_model.c
  ${CMAKE_SOURCE_DIR}/src/caption_export.c
  ${CMAKE_SOURCE_DIR}/lib/audio/captions/whisper.c
  test_frame.c
  ${APP_SRCS}
  main.c
  "${IOS_CA_CERTIFICATE_RESOURCE}"
  AppIcon.png
  LaunchScreen.storyboard)
set_source_files_properties(
  "${CMAKE_SOURCE_DIR}/src/main.c"
  PROPERTIES COMPILE_DEFINITIONS "main=asciichat_main")
set_source_files_properties(
  "${IOS_CA_CERTIFICATE_RESOURCE}"
  PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_source_files_properties(
  AppIcon.png
  PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_source_files_properties(
  LaunchScreen.storyboard
  PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

target_include_directories(
  ascii-chat-ios-app
  PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src
          ${CMAKE_SOURCE_DIR}/src/common)
target_compile_definitions(
  ascii-chat-ios-app
  PRIVATE PLATFORM_IOS=1 LWS_HAVE_HMAC_CTX_new=1)
if(CMAKE_OSX_SYSROOT MATCHES "Simulator")
  target_compile_definitions(
    ascii-chat-ios-app
    PRIVATE ASCIICHAT_IOS_SIMULATOR=1)
endif()

target_compile_options(
  ascii-chat-ios-app
  PRIVATE
    "$<$<COMPILE_LANGUAGE:Swift>:-parse-as-library>"
    "$<$<COMPILE_LANGUAGE:Swift>:-Xfrontend>"
    "$<$<COMPILE_LANGUAGE:Swift>:-solver-expression-time-threshold=500>")

target_link_libraries(
  ascii-chat-ios-app
  PRIVATE
    ascii-chat-static ${FFMPEG_LIBRARIES} ${UTF8PROC_LIBRARIES}
    ${FFTW_LIBRARIES} OpenSSL::SSL OpenSSL::Crypto)
if(TARGET whisper)
  target_link_libraries(ascii-chat-ios-app PRIVATE whisper)
endif()
if(TARGET asciichat-rnnoise)
  target_link_libraries(ascii-chat-ios-app PRIVATE asciichat-rnnoise)
endif()
if(TARGET BZip2::BZip2)
  target_link_libraries(ascii-chat-ios-app PRIVATE BZip2::BZip2)
endif()
target_link_options(
  ascii-chat-ios-app
  PRIVATE
    "LINKER:-lc++" "LINKER:-framework,AVFoundation"
    "LINKER:-framework,CoreMedia" "LINKER:-framework,CoreVideo"
    "LINKER:-framework,Foundation")

set_target_properties(
  ascii-chat-ios-app
  PROPERTIES
    Swift_LANGUAGE_VERSION
    5
    MACOSX_BUNDLE
    TRUE
    MACOSX_BUNDLE_INFO_PLIST
    "${ASCIICHAT_IOS_INFO_PLIST}"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER
    "${ASCIICHAT_IOS_BUNDLE_IDENTIFIER}"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET
    "17.0"
    CMAKE_OSX_DEPLOYMENT_TARGET
    "${ASCIICHAT_IOS_DEPLOYMENT_TARGET}")

# Keep the simulator runtime check attached to the app target graph without
# making it part of normal builds. The script discovers the booted simulator
# and validates a real non-black mirror frame through the shared C dispatcher.
if(BUILD_IOS_SIM)
  add_custom_target(
    ascii-chat-ios-simulator-smoke
    DEPENDS ascii-chat-ios-app
    COMMAND
      "${CMAKE_SOURCE_DIR}/tests/manual/test_ios_simulator_render.sh"
      "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ascii-chat-ios-app.app"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    USES_TERMINAL
    COMMENT "Running iOS simulator mirror smoke test")
  add_custom_target(
    ascii-chat-ios-settings-smoke
    DEPENDS ascii-chat-ios-app
    COMMAND
      "${CMAKE_SOURCE_DIR}/tests/manual/test_ios_simulator_settings.sh"
      "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ascii-chat-ios-app.app"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    USES_TERMINAL
    COMMENT "Running iOS simulator settings smoke test")
  add_custom_target(
    ascii-chat-ios-simulator-client-smoke
    DEPENDS ascii-chat-ios-app
    COMMAND
      "${CMAKE_SOURCE_DIR}/tests/manual/test_ios_simulator_client.sh"
      "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ascii-chat-ios-app.app"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    USES_TERMINAL
    COMMENT "Running iOS simulator client smoke test against a local server")
endif()

set(_ios_bundle_architecture "${CMAKE_OSX_ARCHITECTURES}")
if(NOT _ios_bundle_architecture)
  if(BUILD_IOS_SIM)
    set(_ios_bundle_architecture "x86_64")
  else()
    set(_ios_bundle_architecture "arm64")
  endif()
endif()

add_custom_target(
  ascii-chat-ios-bundle-check
  DEPENDS ascii-chat-ios-app
  COMMAND
    "${CMAKE_SOURCE_DIR}/tests/manual/test_ios_bundle.sh"
    "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ascii-chat-ios-app.app"
    "${_ios_bundle_architecture}"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  USES_TERMINAL
  COMMENT "Validating iOS app bundle resources and metadata")
