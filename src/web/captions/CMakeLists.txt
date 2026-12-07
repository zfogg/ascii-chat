cmake_minimum_required(VERSION 3.30)
project(ascii-chat-caption-wasm LANGUAGES C CXX)
if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "Build the caption worker with the Emscripten toolchain")
endif()

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "" FORCE)

add_compile_options(-pthread -msimd128)
include(FetchContent)
FetchContent_Declare(
  ascii_chat_whisper
  URL https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/96ec4d9823e9d0211944172da35f9f29134af990
  URL_HASH SHA256=4d46e659151f31535b3947e322a58b0c604d3cbe93dfb284294e989a19d25ad7
  EXCLUDE_FROM_ALL)
# Emscripten can report x86 for compatibility with older dependencies.
# GGML uses the target processor to select its Wasm quantization kernels.
set(CMAKE_SYSTEM_PROCESSOR wasm32)
FetchContent_MakeAvailable(ascii_chat_whisper)

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
add_executable(
  caption-web
  binding.c
  "${ROOT}/lib/audio/caption_agreement.c"
  "${ROOT}/lib/audio/caption_stream.c"
  "${ROOT}/lib/audio/caption_whisper.c"
  "${ROOT}/deps/ascii-chat-deps/utf8proc/utf8proc.c")
target_include_directories(caption-web PRIVATE "${ROOT}/include" "${ROOT}/deps")
target_compile_definitions(caption-web PRIVATE UTF8PROC_STATIC)
target_link_libraries(caption-web PRIVATE whisper)
set_target_properties(
  caption-web PROPERTIES SUFFIX ".mjs"
                         RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_link_options(
  caption-web PRIVATE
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
  "-sEXPORTED_RUNTIME_METHODS=['HEAPU8','HEAPF32','UTF8ToString','stringToUTF8']")
