include(FetchContent)
include("${CMAKE_CURRENT_LIST_DIR}/WhisperX86.cmake")

set(_whisper_audio_patch
    "${CMAKE_CURRENT_LIST_DIR}/../patches/WhisperAudioContext.cmake")
file(SHA256 "${_whisper_audio_patch}" _whisper_audio_patch_hash)

# The native CLI and standalone browser worker use the same engine revision.
fetchcontent_declare(
  ascii_chat_whisper
  URL
    https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/96ec4d9823e9d0211944172da35f9f29134af990
  URL_HASH
    SHA256=4d46e659151f31535b3947e322a58b0c604d3cbe93dfb284294e989a19d25ad7
  PATCH_COMMAND
    "${CMAKE_COMMAND}" "-DWHISPER_SOURCE_DIR=<SOURCE_DIR>"
    "-DWHISPER_PATCH_HASH=${_whisper_audio_patch_hash}" -P
    "${_whisper_audio_patch}"
  EXCLUDE_FROM_ALL)

function(asciichat_add_bundled_whisper)
  # Keep these build options local even when the upstream project uses an
  # older CMake policy baseline.
  set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
  set(BUILD_SHARED_LIBS OFF)
  set(WHISPER_BUILD_EXAMPLES OFF)
  set(WHISPER_BUILD_SERVER OFF)
  set(WHISPER_BUILD_TESTS OFF)
  set(GGML_OPENMP OFF)
  set(GGML_NATIVE OFF)
  set(GGML_METAL OFF)
  if(EMSCRIPTEN)
    # GGML selects its SIMD quantization kernels from the target processor.
    set(CMAKE_SYSTEM_PROCESSOR wasm32)
  endif()
  # Release binaries also run on x86 systems without AVX.
  set(GGML_SSE42 OFF)
  set(GGML_AVX OFF)
  set(GGML_AVX2 OFF)
  set(GGML_BMI2 OFF)
  set(GGML_FMA OFF)
  set(GGML_F16C OFF)
  fetchcontent_makeavailable(ascii_chat_whisper)
  asciichat_add_whisper_x86_dispatch()

  # Unoptimized inference falls too far behind real-time audio, even with
  # the tiny model. Keep the CLI debuggable while optimizing this dependency.
  if(CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
     OR CMAKE_C_COMPILER_ID STREQUAL "MSVC")
    set(_debug_optimization /O2)
  elseif(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    set(_debug_optimization -O2)
  endif()
  if(_debug_optimization)
    foreach(_target IN ITEMS whisper ggml ggml-base ggml-cpu)
      target_compile_options(
        ${_target}
        PRIVATE "$<$<CONFIG:Debug,Dev>:${_debug_optimization}>")
    endforeach()
  endif()
endfunction()
