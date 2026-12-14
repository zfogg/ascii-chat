cmake_minimum_required(VERSION 3.30)
project(cached_zlib LANGUAGES C)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(ZLIB_BUILD_EXAMPLES OFF)
add_subdirectory("${ZLIB_SOURCE_DIR}" upstream EXCLUDE_FROM_ALL)
if(ZLIB_CACHE_SHARED)
  set_target_properties(
    zlib
    PROPERTIES
      OUTPUT_NAME
      z
      DEBUG_POSTFIX
      ""
      RUNTIME_OUTPUT_DIRECTORY
      "${CMAKE_BINARY_DIR}/bin"
      LIBRARY_OUTPUT_DIRECTORY
      "${CMAKE_BINARY_DIR}/lib"
      ARCHIVE_OUTPUT_DIRECTORY
      "${CMAKE_BINARY_DIR}/lib")
  foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties(
      zlib
      PROPERTIES
        "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin"
        "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
        "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
  endforeach()
endif()
set_target_properties(
  zlibstatic
  PROPERTIES
    OUTPUT_NAME z DEBUG_POSTFIX "" ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib")
if(ZLIB_CACHE_SHARED)
  # The unused static target must not collide with the DLL import library.
  set_target_properties(zlibstatic PROPERTIES OUTPUT_NAME z_static)
endif()
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    zlibstatic
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
