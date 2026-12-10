cmake_minimum_required(VERSION 3.30)
project(cached_cyaml LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CYAML_BUILD_TESTS OFF)
set(CYAML_BUILD_SHARED OFF)
set(CYAML_BUILD_STATIC ON)
set(CYAML_ENABLE_LTO OFF)
add_subdirectory("${CYAML_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
if(EMSCRIPTEN)
  target_compile_options(cyaml_static PRIVATE -pthread)
endif()
set_target_properties(
  cyaml_static
  PROPERTIES
    POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    cyaml_static
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
