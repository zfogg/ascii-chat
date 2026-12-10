include(CheckCSourceCompiles)
include(CMakePushCheckState)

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

  set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
  cmake_push_check_state(RESET)
  check_c_source_compiles(
    [=[
      #include <cpuid.h>
      #include <stdatomic.h>
      static atomic_int cached;
      __attribute__((target("xsave")))
      static unsigned long long xcr0(void) {
        return __builtin_ia32_xgetbv(0);
      }
      int main(void) {
        unsigned a, b, c, d;
        if (!__get_cpuid(1, &a, &b, &c, &d) || !(c & bit_OSXSAVE)) return 0;
        atomic_store(&cached, (xcr0() & 6) == 6);
        return atomic_load(&cached);
      }
    ]=]
    ASCIICHAT_WHISPER_HAVE_X86_CPUID)
  cmake_pop_check_state()
  if(NOT ASCIICHAT_WHISPER_HAVE_X86_CPUID)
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
