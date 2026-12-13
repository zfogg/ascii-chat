cmake_minimum_required(VERSION 3.30)
project(cached_tomlc17 LANGUAGES C)
add_library(tomlc17 STATIC "${TOMLC17_SOURCE_DIR}/src/tomlc17.c")
if(TOMLC17_SANITIZER_COMPILE_FLAGS)
  target_compile_options(tomlc17 PRIVATE ${TOMLC17_SANITIZER_COMPILE_FLAGS})
endif()
if(WIN32 AND CMAKE_C_COMPILER_ID MATCHES "Clang")
  target_compile_options(tomlc17 PRIVATE -fno-sanitize=implicit-conversion)
endif()
if(WIN32)
  target_compile_definitions(tomlc17 PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(
  tomlc17
  PROPERTIES
    POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    tomlc17
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
