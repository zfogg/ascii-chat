include(CheckCSourceCompiles)

function(asciichat_add_whisper_x86_dispatch)
  string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _processor)
  if(
    EMSCRIPTEN
    OR
    NOT
    _processor
    MATCHES
    "^(x86_64|amd64|x64)$"
    OR
    (CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
    OR
    CMAKE_C_COMPILER_FRONTEND_VARIANT
    STREQUAL
    "MSVC"
    OR
    NOT
    CMAKE_C_COMPILER_ID
    MATCHES
    "Clang|GNU")
    return()
  endif()

  check_c_source_compiles(
    [=[
      int main(void) {
        return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") &&
               __builtin_cpu_supports("f16c") && __builtin_cpu_supports("bmi2");
      }
    ]=]
    ASCIICHAT_WHISPER_HAVE_X86_DISPATCH)
  if(NOT ASCIICHAT_WHISPER_HAVE_X86_DISPATCH)
    return()
  endif()

  get_target_property(_sources ggml-cpu SOURCES)
  list(FILTER _sources INCLUDE REGEX "(^|/)arch/x86/quants\\.c$")
  if(NOT _sources)
    return()
  endif()
  list(GET _sources 0 _source)
  get_target_property(_source_dir ggml-cpu SOURCE_DIR)
  get_filename_component(
    WHISPER_X86_QUANTS "${_source}"
    ABSOLUTE
    BASE_DIR "${_source_dir}")
  file(TO_CMAKE_PATH "${WHISPER_X86_QUANTS}" WHISPER_X86_QUANTS)

  # Compile the pinned upstream kernels twice. Give the accelerated copy
  # private names so only the explicitly selected kernels can reach it.
  file(
    STRINGS "${WHISPER_X86_QUANTS}" _exports
    REGEX "^void (ggml_vec_dot_|quantize_row_)[A-Za-z0-9_]+\\(")
  set(_aliases "")
  foreach(_declaration IN LISTS _exports)
    string(REGEX REPLACE "^void ([A-Za-z0-9_]+)\\(.*" "\\1" _name
           "${_declaration}")
    string(APPEND _aliases "#define ${_name} asciichat_avx2_${_name}\n")
  endforeach()
  set(_accelerated "${CMAKE_CURRENT_BINARY_DIR}/whisper-x86-avx2.c")
  file(
    CONFIGURE
    OUTPUT "${_accelerated}"
    CONTENT "${_aliases}#include \"${WHISPER_X86_QUANTS}\"\n"
    @ONLY)
  set_source_files_properties(
    "${_accelerated}"
    TARGET_DIRECTORY ggml-cpu
    PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma;-mf16c;-mbmi2;-ffunction-sections")

  set(_dispatch "${CMAKE_CURRENT_BINARY_DIR}/whisper-x86-dispatch.c")
  configure_file(
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/whisper-x86-dispatch.c.in"
    "${_dispatch}"
    @ONLY)
  get_target_property(_sources ggml-cpu SOURCES)
  list(REMOVE_ITEM _sources "${_source}")
  set_property(TARGET ggml-cpu PROPERTY SOURCES "${_sources}")
  target_sources(ggml-cpu PRIVATE "${_dispatch}" "${_accelerated}")
endfunction()
