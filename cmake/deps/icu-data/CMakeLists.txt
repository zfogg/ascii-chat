cmake_minimum_required(VERSION 3.30)
project(cached_icu_data LANGUAGES C)
add_library(icu-data STATIC "${ICU_DATA_SOURCE_DIR}/icu_idna_data.c")
if(EMSCRIPTEN)
  target_compile_options(icu-data PRIVATE -pthread)
endif()
set_target_properties(
  icu-data PROPERTIES OUTPUT_NAME icu-idna-data POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY
                      "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(icu-data PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
