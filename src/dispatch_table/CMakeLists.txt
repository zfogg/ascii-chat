cmake_minimum_required(VERSION 3.30)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(asciichat-dispatch-table LANGUAGES C CXX)
endif()

if(TARGET asciichat-yyjson)
  add_executable(asciichat-dispatch-table main.cpp)
  target_link_libraries(asciichat-dispatch-table PRIVATE asciichat-yyjson)
  if(WIN32 AND BUILD_SHARED_LIBS AND TARGET asciichat-yyjson-cached)
    add_custom_command(
      TARGET asciichat-dispatch-table
      POST_BUILD
      COMMAND
        "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:asciichat-yyjson-cached>"
        "$<TARGET_FILE_DIR:asciichat-dispatch-table>")
  endif()
else()
  # Standalone host builds cannot link a cross-compiled target library.
  set(_yyjson "${CMAKE_CURRENT_LIST_DIR}/../../deps/ascii-chat-deps/yyjson/src")
  add_executable(asciichat-dispatch-table main.cpp "${_yyjson}/yyjson.c")
  target_include_directories(asciichat-dispatch-table PRIVATE "${_yyjson}")
  target_compile_definitions(
    asciichat-dispatch-table
    PRIVATE YYJSON_DISABLE_WRITER=1)
endif()
target_compile_features(asciichat-dispatch-table PRIVATE cxx_std_20)

# Global sanitizer flags can still reach this host tool even though it opts out
# of project settings. Keep both its C++ code and bundled yyjson uninstrumented.
target_compile_options(
  asciichat-dispatch-table
  PRIVATE
    "$<$<COMPILE_LANG_AND_ID:C,Clang,AppleClang,GNU>:-fno-sanitize=all>"
    "$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang,GNU>:-fno-sanitize=all>")
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU"
   AND CMAKE_CXX_COMPILER_ID MATCHES "^(AppleClang|Clang|GNU)$")
  target_link_options(asciichat-dispatch-table PRIVATE -fno-sanitize=all)
endif()

set_target_properties(
  asciichat-dispatch-table
  PROPERTIES
    ASCIICHAT_HOST_TOOL TRUE CXX_SCAN_FOR_MODULES OFF RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_CURRENT_BINARY_DIR}/bin")
