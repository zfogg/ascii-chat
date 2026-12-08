cmake_minimum_required(VERSION 3.30)
project(ascii-chat-sdk-consumer LANGUAGES C)
set(SDK_COMPONENT shared CACHE STRING "Installed SDK component to exercise")
find_package(ascii-chat CONFIG REQUIRED COMPONENTS ${SDK_COMPONENT})
add_executable(sdk-consumer main.c)
# Compile through the installed include root alone, then link the SDK target.
list(GET ascii-chat_INCLUDE_DIRS 0 sdk_include_root)
target_include_directories(sdk-consumer PRIVATE "${sdk_include_root}")
target_link_libraries(
  sdk-consumer
  PRIVATE "$<LINK_ONLY:ascii-chat::${SDK_COMPONENT}>")
if(SDK_COMPONENT STREQUAL "static")
  target_compile_definitions(sdk-consumer PRIVATE BUILDING_STATIC_LIB)
endif()
if(WIN32 AND DEFINED ascii-chat_MSVC_RUNTIME_LIBRARY)
  set_property(
    TARGET sdk-consumer
    PROPERTY MSVC_RUNTIME_LIBRARY "${ascii-chat_MSVC_RUNTIME_LIBRARY}")
endif()
enable_testing()
add_test(
  NAME installed-sdk
  COMMAND sdk-consumer "${CMAKE_CURRENT_SOURCE_DIR}/frame.ppm")
