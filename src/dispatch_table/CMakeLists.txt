cmake_minimum_required(VERSION 3.30)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(asciichat-dispatch-table LANGUAGES C CXX)
endif()

# Build with the bundled yyjson source even in a host-only cross-build.
set(_yyjson "${CMAKE_CURRENT_LIST_DIR}/../../deps/ascii-chat-deps/yyjson/src")
add_executable(asciichat-dispatch-table main.cpp "${_yyjson}/yyjson.c")
target_include_directories(asciichat-dispatch-table PRIVATE "${_yyjson}")
target_compile_definitions(
  asciichat-dispatch-table
  PRIVATE YYJSON_DISABLE_WRITER=1)
target_compile_features(asciichat-dispatch-table PRIVATE cxx_std_20)
set_target_properties(
  asciichat-dispatch-table
  PROPERTIES
    ASCIICHAT_HOST_TOOL TRUE CXX_SCAN_FOR_MODULES OFF RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_CURRENT_BINARY_DIR}/bin")
