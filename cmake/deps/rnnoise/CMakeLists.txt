cmake_minimum_required(VERSION 3.30)
project(ascii_chat_rnnoise LANGUAGES C)

if(NOT RNNOISE_SOURCE_DIR
   OR NOT EXISTS "${RNNOISE_SOURCE_DIR}/include/rnnoise.h")
  message(FATAL_ERROR "RNNOISE_SOURCE_DIR must point to the RNNoise checkout")
endif()
if(NOT RNNOISE_PATCHED_SOURCE_DIR)
  set(RNNOISE_PATCHED_SOURCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
endif()

set(_rnnoise_sources)
foreach(_name IN ITEMS celt_lpc denoise kiss_fft pitch rnn rnn_data rnn_reader)
  set(_source "${RNNOISE_SOURCE_DIR}/src/${_name}.c")
  if(MSVC AND (_name STREQUAL "celt_lpc" OR _name STREQUAL "pitch"))
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_source}")
    file(READ "${_source}" _contents)
    string(PREPEND _contents "#include <malloc.h>\n")
    string(
      REPLACE "opus_val16 xx[n];"
      "opus_val16 *xx = (opus_val16 *)_alloca((size_t)n * sizeof(*xx));"
      _contents "${_contents}")
    string(
      REPLACE "opus_val16 x_lp4[len>>2];"
      "opus_val16 *x_lp4 = (opus_val16 *)_alloca((size_t)(len >> 2) * sizeof(*x_lp4));"
      _contents "${_contents}")
    string(
      REPLACE "opus_val16 y_lp4[lag>>2];"
      "opus_val16 *y_lp4 = (opus_val16 *)_alloca((size_t)(lag >> 2) * sizeof(*y_lp4));"
      _contents "${_contents}")
    string(
      REPLACE "opus_val32 xcorr[max_pitch>>1];"
      "opus_val32 *xcorr = (opus_val32 *)_alloca((size_t)(max_pitch >> 1) * sizeof(*xcorr));"
      _contents "${_contents}")
    string(
      REPLACE "opus_val32 yy_lookup[maxperiod+1];"
      "opus_val32 *yy_lookup = (opus_val32 *)_alloca((size_t)(maxperiod + 1) * sizeof(*yy_lookup));"
      _contents "${_contents}")
    set(_generated "${RNNOISE_PATCHED_SOURCE_DIR}/${_name}.c")
    file(MAKE_DIRECTORY "${RNNOISE_PATCHED_SOURCE_DIR}")
    if(EXISTS "${_generated}")
      file(READ "${_generated}" _previous_contents)
    else()
      set(_previous_contents "")
    endif()
    if(NOT _previous_contents STREQUAL _contents)
      file(WRITE "${_generated}" "${_contents}")
    endif()
    set(_source "${_generated}")
  endif()
  list(APPEND _rnnoise_sources "${_source}")
endforeach()

add_library(rnnoise STATIC ${_rnnoise_sources})
target_include_directories(
  rnnoise
  PUBLIC "${RNNOISE_SOURCE_DIR}/include" "${RNNOISE_SOURCE_DIR}/src")
target_compile_definitions(
  rnnoise
  PRIVATE RNNOISE_BUILD M_PI=3.14159265358979323846)
if(EMSCRIPTEN)
  target_compile_options(rnnoise PRIVATE -pthread)
endif()
set_target_properties(
  rnnoise
  PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    rnnoise
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_CURRENT_BINARY_DIR}/lib")
endforeach()
