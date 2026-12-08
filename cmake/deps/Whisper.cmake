include(FetchContent)

# The native CLI and standalone browser worker use the same engine revision.
fetchcontent_declare(
  ascii_chat_whisper
  URL
    https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/96ec4d9823e9d0211944172da35f9f29134af990
  URL_HASH
    SHA256=4d46e659151f31535b3947e322a58b0c604d3cbe93dfb284294e989a19d25ad7
  EXCLUDE_FROM_ALL)

function(asciichat_add_bundled_whisper)
  set(BUILD_SHARED_LIBS OFF)
  set(WHISPER_BUILD_EXAMPLES OFF)
  set(WHISPER_BUILD_SERVER OFF)
  set(WHISPER_BUILD_TESTS OFF)
  set(GGML_OPENMP OFF)
  set(GGML_NATIVE OFF)
  set(GGML_METAL OFF)
  # Release binaries also run on x86 systems without AVX.
  set(GGML_SSE42 OFF)
  set(GGML_AVX OFF)
  set(GGML_AVX2 OFF)
  set(GGML_BMI2 OFF)
  set(GGML_FMA OFF)
  set(GGML_F16C OFF)
  fetchcontent_makeavailable(ascii_chat_whisper)
endfunction()
