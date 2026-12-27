if(NOT PLATFORM_IOS)
    return()
endif()

if(NOT CMAKE_Swift_COMPILER)
    if(BUILD_IOS_SIM)
        execute_process(
            COMMAND xcrun --sdk iphonesimulator --find swiftc
            OUTPUT_VARIABLE _ios_swiftc
            OUTPUT_STRIP_TRAILING_WHITESPACE)
    else()
        execute_process(
            COMMAND xcrun --sdk iphoneos --find swiftc
            OUTPUT_VARIABLE _ios_swiftc
            OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
    if(_ios_swiftc)
        set(CMAKE_Swift_COMPILER "${_ios_swiftc}" CACHE FILEPATH "iOS Swift compiler" FORCE)
    endif()
endif()
if(NOT CMAKE_Swift_COMPILER_TARGET)
    set(_ios_swift_arch "${IOS_ARCH}")
    if(NOT _ios_swift_arch)
        set(_ios_swift_arch "${CMAKE_OSX_ARCHITECTURES}")
    endif()
    if(BUILD_IOS_SIM)
        set(CMAKE_Swift_COMPILER_TARGET "${_ios_swift_arch}-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET}-simulator"
            CACHE STRING "Swift target triple for iOS Simulator" FORCE)
    else()
        set(CMAKE_Swift_COMPILER_TARGET "${_ios_swift_arch}-apple-ios${CMAKE_OSX_DEPLOYMENT_TARGET}"
            CACHE STRING "Swift target triple for iOS Device" FORCE)
    endif()
endif()
enable_language(Swift)

unset(IOS_CA_CERTIFICATE_BUNDLE CACHE)
foreach(_ios_ca_candidate
    /usr/local/opt/ca-certificates/share/ca-certificates/cacert.pem
    /opt/homebrew/opt/ca-certificates/share/ca-certificates/cacert.pem
    /usr/local/etc/openssl/cert.pem
    /etc/ssl/cert.pem)
    if(EXISTS "${_ios_ca_candidate}")
        set(IOS_CA_CERTIFICATE_BUNDLE "${_ios_ca_candidate}")
        break()
    endif()
endforeach()
if(NOT IOS_CA_CERTIFICATE_BUNDLE)
    message(FATAL_ERROR "iOS builds require a PEM CA bundle (ca-certificates.pem)")
endif()
set(IOS_CA_CERTIFICATE_RESOURCE "${CMAKE_CURRENT_BINARY_DIR}/ca-certificates.pem")
configure_file("${IOS_CA_CERTIFICATE_BUNDLE}" "${IOS_CA_CERTIFICATE_RESOURCE}" COPYONLY)

set(IOS_APP_SRCS ${APP_SRCS})
list(FILTER IOS_APP_SRCS EXCLUDE REGEX "/(mcp-server|api-server|http_renderer_process)")

add_executable(ascii-chat-ios-app
    AsciiChatApp.swift
    IOSKeyboardHandler.swift
    IOSKeyboardInput.swift
    IOSSessionModel.swift
    test_frame.c
    ${CMAKE_SOURCE_DIR}/lib/audio/ios_portaudio.m
    ${CMAKE_SOURCE_DIR}/lib/video/webcam/ios/permissions.m
    ${CMAKE_SOURCE_DIR}/lib/platform/ios/render_bridge.c
    ${CMAKE_SOURCE_DIR}/lib/platform/ios/stdin_bridge.c
    ${IOS_APP_SRCS}
    ${CMAKE_SOURCE_DIR}/src/captions.c
    ${CMAKE_SOURCE_DIR}/src/caption_model.c
    ${CMAKE_SOURCE_DIR}/src/caption_export.c
    ${CMAKE_SOURCE_DIR}/lib/audio/captions/whisper.c
    main.c
    "${IOS_CA_CERTIFICATE_RESOURCE}"
    AppIcon.png
    LaunchScreen.storyboard
)
set_source_files_properties("${IOS_CA_CERTIFICATE_RESOURCE}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_source_files_properties(AppIcon.png PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_source_files_properties(LaunchScreen.storyboard PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

include("${CMAKE_SOURCE_DIR}/cmake/tools/PacketDispatch.cmake")
asciichat_use_packet_dispatch(ascii-chat-ios-app)

target_include_directories(ascii-chat-ios-app PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/common
)
target_compile_definitions(ascii-chat-ios-app PRIVATE
    PLATFORM_IOS=1
    LWS_HAVE_HMAC_CTX_new=1)
if(CMAKE_OSX_SYSROOT MATCHES "Simulator")
    target_compile_definitions(ascii-chat-ios-app PRIVATE ASCIICHAT_IOS_SIMULATOR=1)
endif()

target_compile_options(ascii-chat-ios-app PRIVATE
    "$<$<COMPILE_LANGUAGE:Swift>:-parse-as-library>"
)

if(NOT TARGET whisper)
    if(whisper_DIR)
        find_package(whisper 1.9.6 CONFIG REQUIRED)
    else()
        include("${PROJECT_SOURCE_DIR}/cmake/deps/Whisper.cmake")
        asciichat_add_bundled_whisper()
    endif()
endif()

target_link_libraries(ascii-chat-ios-app PRIVATE
    ascii-chat-static-lib
    core-dependencies
    whisper
    utf8proc
    libuv
    ${FFMPEG_LIBRARIES}
    ${UTF8PROC_LIBRARIES}
    ${FFTW_LIBRARIES}
    OpenSSL::SSL
    OpenSSL::Crypto
)
if(BUILD_IOS_SIM AND CMAKE_BUILD_TYPE STREQUAL "Debug")
    file(GLOB _ios_san_libs
        "/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/lib/clang/*/lib/darwin/libclang_rt.asan_iossim_dynamic.dylib"
        "/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/lib/clang/*/lib/darwin/libclang_rt.ubsan_iossim_dynamic.dylib")
    set(_ios_san_unique "")
    foreach(_san_lib IN LISTS _ios_san_libs)
        get_filename_component(_san_name "${_san_lib}" NAME)
        if(NOT "${_san_name}" IN_LIST _ios_san_unique)
            list(APPEND _ios_san_unique "${_san_name}")
            target_link_options(ascii-chat-ios-app PRIVATE "LINKER:${_san_lib}")
            add_custom_command(TARGET ascii-chat-ios-app POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E make_directory
                        "$<TARGET_BUNDLE_DIR:ascii-chat-ios-app>/Frameworks"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "${_san_lib}"
                        "$<TARGET_BUNDLE_DIR:ascii-chat-ios-app>/Frameworks/${_san_name}"
                COMMAND /usr/bin/codesign --force --sign -
                        "$<TARGET_BUNDLE_DIR:ascii-chat-ios-app>/Frameworks/${_san_name}"
                COMMENT "Embedding ${_san_name} into iOS simulator bundle"
            )
        endif()
    endforeach()
    target_link_options(ascii-chat-ios-app PRIVATE "LINKER:-rpath,@executable_path/Frameworks")
    add_custom_command(TARGET ascii-chat-ios-app POST_BUILD
        COMMAND /usr/bin/codesign --force --sign -
                "$<TARGET_BUNDLE_DIR:ascii-chat-ios-app>"
        COMMENT "Ad-hoc signing iOS simulator bundle"
    )
endif()

target_link_options(ascii-chat-ios-app PRIVATE
    "LINKER:-lc++"
    "LINKER:-framework,AVFoundation"
    "LINKER:-framework,CoreMedia"
    "LINKER:-framework,CoreVideo"
    "LINKER:-framework,Foundation"
)

set_target_properties(ascii-chat-ios-app PROPERTIES
    OUTPUT_NAME "ascii-chat"
    Swift_LANGUAGE_VERSION 5
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "gg.zfo.ascii-chat"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "17.0"
)

# Keep the simulator runtime check attached to the app target graph without
# making it part of normal builds. The script discovers the booted simulator
# and validates a real non-black mirror frame through the shared C dispatcher.
if(BUILD_IOS_SIM)
    add_custom_target(ascii-chat-ios-simulator-smoke
        DEPENDS ascii-chat-ios-app
        COMMAND "${CMAKE_SOURCE_DIR}/tests/manual/test_ios_simulator_render.sh"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ascii-chat.app"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        USES_TERMINAL
        COMMENT "Running iOS simulator mirror smoke test"
    )
    add_custom_target(ascii-chat-ios-settings-smoke
        DEPENDS ascii-chat-ios-app
        COMMAND "${CMAKE_SOURCE_DIR}/tests/manual/test_ios_simulator_settings.sh"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ascii-chat.app"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        USES_TERMINAL
        COMMENT "Running iOS simulator settings smoke test"
    )
    add_custom_target(ascii-chat-ios-simulator-client-smoke
        DEPENDS ascii-chat-ios-app
        COMMAND "${CMAKE_SOURCE_DIR}/tests/manual/test_ios_simulator_client.sh"
                "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ascii-chat.app"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        USES_TERMINAL
        COMMENT "Running iOS simulator client smoke test against a local server"
    )
endif()

set(_ios_bundle_architecture "${CMAKE_OSX_ARCHITECTURES}")
if(NOT _ios_bundle_architecture)
    if(BUILD_IOS_SIM)
        set(_ios_bundle_architecture "x86_64")
    else()
        set(_ios_bundle_architecture "arm64")
    endif()
endif()

add_custom_target(ascii-chat-ios-bundle-check
    DEPENDS ascii-chat-ios-app
    COMMAND "${CMAKE_SOURCE_DIR}/tests/manual/test_ios_bundle.sh"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/ascii-chat.app"
            "${_ios_bundle_architecture}"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    USES_TERMINAL
    COMMENT "Validating iOS app bundle resources and metadata"
)
