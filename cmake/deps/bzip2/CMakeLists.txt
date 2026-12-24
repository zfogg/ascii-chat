cmake_minimum_required(VERSION 3.30)
project(cached_bzip2 LANGUAGES C)
add_library(
  bzip2
  STATIC
    "${BZIP2_SOURCE_DIR}/blocksort.c"
    "${BZIP2_SOURCE_DIR}/huffman.c"
    "${BZIP2_SOURCE_DIR}/crctable.c"
    "${BZIP2_SOURCE_DIR}/randtable.c"
    "${BZIP2_SOURCE_DIR}/compress.c"
    "${BZIP2_SOURCE_DIR}/decompress.c"
    "${BZIP2_SOURCE_DIR}/bzlib.c")
target_compile_definitions(bzip2 PRIVATE _FILE_OFFSET_BITS=64)
target_include_directories(bzip2 PRIVATE "${BZIP2_SOURCE_DIR}")
set_target_properties(
  bzip2
  PROPERTIES
    OUTPUT_NAME bz2 POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    bzip2
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
