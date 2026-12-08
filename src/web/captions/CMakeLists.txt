cmake_minimum_required(VERSION 3.30)
project(ascii-chat-caption-wasm LANGUAGES C CXX)
if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "Build the caption worker with the Emscripten toolchain")
endif()

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_compile_options(-pthread -msimd128)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
include("${ROOT}/cmake/deps/Whisper.cmake")
# Emscripten can report x86 for compatibility with older dependencies.
# GGML uses the target processor to select its Wasm quantization kernels.
set(CMAKE_SYSTEM_PROCESSOR wasm32)
asciichat_add_bundled_whisper()

add_executable(
  caption-web
  binding.c
  "${ROOT}/lib/audio/caption_agreement.c"
  "${ROOT}/lib/audio/caption_stream.c"
  "${ROOT}/lib/audio/caption_whisper.c"
  "${ROOT}/lib/util/utf8.c"
  "${ROOT}/deps/ascii-chat-deps/utf8proc/utf8proc.c")
# The standalone worker uses script lookup without the terminal/runtime APIs.
set_source_files_properties(
  "${ROOT}/lib/util/utf8.c"
  PROPERTIES COMPILE_DEFINITIONS ASCIICHAT_UTF8_SCRIPT_ONLY)
target_include_directories(caption-web PRIVATE "${ROOT}/include" "${ROOT}/deps")
target_compile_definitions(caption-web PRIVATE UTF8PROC_STATIC)
target_link_libraries(caption-web PRIVATE whisper)
set_target_properties(
  caption-web
  PROPERTIES SUFFIX ".mjs" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_link_options(
  caption-web
  PRIVATE
    --no-entry
    -pthread
    -msimd128
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=67108864
    -sMAXIMUM_MEMORY=1073741824
    -sPTHREAD_POOL_SIZE=3
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    "-sENVIRONMENT=worker,node"
    "-sEXPORTED_FUNCTIONS=['_malloc','_free']"
    "-sEXPORTED_RUNTIME_METHODS=['HEAPU8','HEAPF32','UTF8ToString','stringToUTF8']"
)
