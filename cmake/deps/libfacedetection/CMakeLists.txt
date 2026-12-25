cmake_minimum_required(VERSION 3.30)
project(cached_libfacedetection LANGUAGES C CXX)
add_library(
  facedetection
  STATIC
    "${FACEDETECTION_SOURCE_DIR}/src/facedetectcnn.cpp"
    "${FACEDETECTION_SOURCE_DIR}/src/facedetectcnn-model.cpp"
    "${FACEDETECTION_SOURCE_DIR}/src/facedetectcnn-data.cpp")
if(ASCIICHAT_SANITIZER_COMPILE_FLAGS)
  target_compile_options(
    facedetection
    PRIVATE ${ASCIICHAT_SANITIZER_COMPILE_FLAGS})
endif()
get_filename_component(_vendor_root "${FACEDETECTION_SOURCE_DIR}/.." ABSOLUTE)
get_filename_component(_repo_root "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
configure_file(
  "${_repo_root}/deps/ascii-chat-deps/facedetection_export.h"
  "${CMAKE_BINARY_DIR}/generated/facedetection_export.h"
  COPYONLY)
target_include_directories(
  facedetection
  PRIVATE
    "${FACEDETECTION_SOURCE_DIR}/src" "${_vendor_root}"
    "${CMAKE_BINARY_DIR}/generated")
if(NOT MSVC)
  target_compile_options(
    facedetection
    PRIVATE -O3 -fno-sanitize=undefined,float-divide-by-zero)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(
      facedetection
      PRIVATE -fno-sanitize=integer,nullability,implicit-conversion)
  endif()
endif()
if(EMSCRIPTEN)
  target_compile_options(facedetection PRIVATE -pthread -msimd128)
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_options(facedetection PRIVATE -include cstdlib)
endif()
set_target_properties(
  facedetection
  PROPERTIES
    POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    facedetection
    PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
