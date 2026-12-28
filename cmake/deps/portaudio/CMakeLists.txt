cmake_minimum_required(VERSION 3.30)
project(cached_portaudio LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(PA_BUILD_SHARED "${PA_CACHE_SHARED}")
if(PA_CACHE_SHARED)
  set(PA_BUILD_STATIC OFF)
  set(_portaudio_target portaudio)
else()
  set(PA_BUILD_STATIC ON)
  set(_portaudio_target portaudio_static)
endif()
set(PA_BUILD_EXAMPLES OFF)
set(PA_BUILD_TESTS OFF)
set(PA_USE_JACK OFF)
set(PA_USE_ASIO OFF)
if(PA_CACHE_ALSA_INCLUDE)
  set(ALSA_INCLUDE_DIR "${PA_CACHE_ALSA_INCLUDE}" CACHE PATH "" FORCE)
  set(ALSA_LIBRARY "${PA_CACHE_ALSA_LIBRARY}" CACHE FILEPATH "" FORCE)
endif()
add_subdirectory("${PORTAUDIO_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
get_target_property(_portaudio_links ${_portaudio_target} LINK_LIBRARIES)
if(NOT _portaudio_links)
  set(_portaudio_links "")
endif()
file(WRITE "${CMAKE_BINARY_DIR}/portaudio-link-libraries.cmake"
     "set(ASCIICHAT_PORTAUDIO_LINK_LIBRARIES [==[${_portaudio_links}]==])\n")
set_target_properties(
  ${_portaudio_target} PROPERTIES OUTPUT_NAME portaudio DEBUG_POSTFIX "" ARCHIVE_OUTPUT_DIRECTORY
                                  "${CMAKE_BINARY_DIR}/lib" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
                                  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    ${_portaudio_target} PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                                    "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                                    "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
