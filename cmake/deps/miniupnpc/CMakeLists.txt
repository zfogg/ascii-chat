cmake_minimum_required(VERSION 3.30)
project(cached_miniupnpc LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(UPNPC_BUILD_SHARED "${MINIUPNPC_CACHE_SHARED}")
if(MINIUPNPC_CACHE_SHARED)
  set(UPNPC_BUILD_STATIC OFF)
  set(_miniupnpc_target libminiupnpc-shared)
else()
  set(UPNPC_BUILD_STATIC ON)
  set(_miniupnpc_target libminiupnpc-static)
endif()
set(UPNPC_BUILD_TESTS OFF)
set(UPNPC_BUILD_SAMPLE OFF)
set(UPNPC_NO_INSTALL ON)
add_subdirectory("${MINIUPNPC_SOURCE_DIR}/miniupnpc" upstream EXCLUDE_FROM_ALL)
set_target_properties(
  ${_miniupnpc_target} PROPERTIES OUTPUT_NAME miniupnpc DEBUG_POSTFIX "" ARCHIVE_OUTPUT_DIRECTORY
                                  "${CMAKE_BINARY_DIR}/lib" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
                                  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    ${_miniupnpc_target} PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                                    "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
                                    "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
