include(FetchContent)
include("${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/WhisperX86.cmake")

set(_whisper_audio_patch
    "${CMAKE_CURRENT_LIST_DIR}/../patches/WhisperAudioContext.cmake")
file(SHA256 "${_whisper_audio_patch}" _whisper_audio_patch_hash)

# The native CLI and standalone browser worker use the same engine revision.
dependency_cache_declare(
  whisper.cpp
  URL
  https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/96ec4d9823e9d0211944172da35f9f29134af990
  URL_HASH
  SHA256=4d46e659151f31535b3947e322a58b0c604d3cbe93dfb284294e989a19d25ad7
  PATCH_COMMAND
  "${CMAKE_COMMAND}"
  "-DWHISPER_SOURCE_DIR=<SOURCE_DIR>"
  "-DWHISPER_PATCH_HASH=${_whisper_audio_patch_hash}"
  -P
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
  fetchcontent_getproperties(whisper.cpp)
  if(NOT whisper.cpp_POPULATED)
    cmake_policy(PUSH)
    if(POLICY CMP0169)
      cmake_policy(SET CMP0169 OLD)
    endif()
    dependency_cache_populate(whisper.cpp)
    cmake_policy(POP)
  endif()
  include(
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
  # The child includes these files, so changes must invalidate its build.
  if(NOT EMSCRIPTEN)
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/WhisperX86.cmake"
         _dispatch_hash)
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/whisper-x86-dispatch.c.in"
         _dispatch_template_hash)
    set(WHISPER_DISPATCH_ID "${_dispatch_hash}:${_dispatch_template_hash}")
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  endif()
  if(APPLE AND (NOT DEFINED GGML_BLAS OR GGML_BLAS))
    set(_whisper_extra_libraries ggml-blas)
  endif()
  asciichat_cached_child_library(
    whisper.cpp
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/whisper.cpp"
    "${whisper.cpp_SOURCE_DIR}"
    WHISPER_SOURCE_DIR
    whisper-cache
    whisper
    whisper
    _whisper_child_binary
    ggml
    ggml-base
    ggml-cpu
    ${_whisper_extra_libraries})
  foreach(_target IN ITEMS ggml ggml-base ggml-cpu ${_whisper_extra_libraries})
    add_library(${_target} STATIC IMPORTED GLOBAL)
    set_target_properties(
      ${_target}
      PROPERTIES
        IMPORTED_LOCATION
        "${_whisper_child_binary}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${_target}${CMAKE_STATIC_LIBRARY_SUFFIX}"
    )
    add_dependencies(${_target} asciichat-whisper.cpp-build)
  endforeach()
  target_include_directories(
    whisper
    INTERFACE
      "${whisper.cpp_SOURCE_DIR}/include"
      "${whisper.cpp_SOURCE_DIR}/ggml/include")
  target_link_libraries(whisper INTERFACE ggml ggml-cpu ggml-base)
  target_link_libraries(ggml INTERFACE ggml-cpu ggml-base)
  target_link_libraries(ggml-cpu INTERFACE ggml-base)
  set_target_properties(
    whisper
    PROPERTIES IMPORTED_LINK_INTERFACE_LANGUAGES CXX)
  if(UNIX AND NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)
    target_link_libraries(whisper INTERFACE Threads::Threads ${CMAKE_DL_LIBS} m)
    if(APPLE)
      if(TARGET ggml-blas)
        target_link_libraries(ggml INTERFACE ggml-blas)
        target_link_libraries(ggml-blas INTERFACE ggml-base)
        if(GGML_BLAS_VENDOR AND NOT GGML_BLAS_VENDOR STREQUAL "Apple")
          set(BLA_VENDOR "${GGML_BLAS_VENDOR}")
          find_package(BLAS REQUIRED)
          target_link_libraries(ggml-blas INTERFACE BLAS::BLAS)
        else()
          target_link_libraries(ggml-blas INTERFACE "-framework Accelerate")
        endif()
      endif()
      if(NOT DEFINED GGML_ACCELERATE OR GGML_ACCELERATE)
        target_link_libraries(ggml-cpu INTERFACE "-framework Accelerate")
      endif()
    endif()
  endif()

endfunction()
