cmake_minimum_required(VERSION 3.30)
project(cached_libexecinfo LANGUAGES C)
add_library(
  execinfo
  STATIC
    "${LIBEXECINFO_SOURCE_DIR}/stacktraverse.c"
    "${LIBEXECINFO_SOURCE_DIR}/execinfo.c")
target_include_directories(execinfo PRIVATE "${LIBEXECINFO_SOURCE_DIR}")
target_compile_options(
  execinfo
  PRIVATE -O2 -fno-strict-aliasing -fstack-protector)
set_target_properties(
  execinfo
  PROPERTIES
    C_STANDARD
    99
    C_EXTENSIONS
    ON
    OUTPUT_NAME
    execinfo
    POSITION_INDEPENDENT_CODE
    ON
    ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    execinfo
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
