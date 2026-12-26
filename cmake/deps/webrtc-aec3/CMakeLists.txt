cmake_minimum_required(VERSION 3.30)
project(ascii_chat_webrtc_aec3 LANGUAGES C CXX)

if(NOT WEBRTC_AEC3_SOURCE_DIR
   OR NOT EXISTS "${WEBRTC_AEC3_SOURCE_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "WEBRTC_AEC3_SOURCE_DIR must contain the patched source")
endif()
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS ON)
set(BUILD_TESTING OFF)
set(BUILD_TESTS OFF)
if(WIN32)
  set(CMAKE_POSITION_INDEPENDENT_CODE OFF)
else()
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()
add_subdirectory("${WEBRTC_AEC3_SOURCE_DIR}"
                 "${CMAKE_CURRENT_BINARY_DIR}/upstream")
target_include_directories(
  AudioProcess
  PUBLIC
    "${WEBRTC_AEC3_SOURCE_DIR}" "${WEBRTC_AEC3_SOURCE_DIR}/base"
    "${WEBRTC_AEC3_SOURCE_DIR}/base/abseil" "${WEBRTC_AEC3_SOURCE_DIR}/api"
    "${WEBRTC_AEC3_SOURCE_DIR}/audio_processing/include")
if(WIN32)
  target_compile_definitions(
    AudioProcess
    PUBLIC WEBRTC_WIN NOMINMAX WIN32_LEAN_AND_MEAN)
else()
  target_compile_definitions(AudioProcess PUBLIC WEBRTC_POSIX)
endif()
if(WEBRTC_AEC3_SANITIZE_ADDRESS)
  foreach(_target AudioProcess aec3 api base)
    target_compile_options(${_target} PRIVATE -fsanitize=address)
  endforeach()
endif()
target_link_libraries(api PUBLIC aec3)
target_link_libraries(aec3 api AudioProcess)
set_target_properties(
  AudioProcess aec3 api
  PROPERTIES LINK_INTERFACE_MULTIPLICITY 3)
foreach(_target AudioProcess aec3 api base)
  set_target_properties(
    ${_target}
    PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib")
  foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties(
      ${_target}
      PROPERTIES
        "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_CURRENT_BINARY_DIR}/lib")
  endforeach()
endforeach()
add_custom_target(webrtc-aec3-cache DEPENDS AudioProcess aec3 api base)
