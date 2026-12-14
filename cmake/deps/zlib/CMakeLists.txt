cmake_minimum_required(VERSION 3.30)
project(cached_zlib LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(ZLIB_BUILD_EXAMPLES OFF)
add_subdirectory("${ZLIB_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
set_target_properties(zlibstatic PROPERTIES
  OUTPUT_NAME z DEBUG_POSTFIX "" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(zlibstatic PROPERTIES
    "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
