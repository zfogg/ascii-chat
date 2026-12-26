# =============================================================================
# Font Embedding Targets
# =============================================================================
# Centralized configuration for embedding bundled fonts as C arrays
#
# This module handles all font-related build configuration:
# - Font directory creation
# - Matrix-Resurrected.ttf embedding (special-purpose font)
# - DejaVu Sans Mono embedding (fallback/default font)
# =============================================================================

# Create font and generated directories for font embedding
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/fonts")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated/data/fonts")

# =============================================================================
# Matrix Font Embedding
# =============================================================================
# Downloads and embeds the Matrix-Resurrected.ttf font as a C array
# Used as a special-purpose font for themes like digital rain

set(MATRIX_FONT_URL
    "https://github.com/Rezmason/matrix/raw/master/assets/Matrix-Resurrected.ttf"
)
set(MATRIX_FONT_SRC
    "${DEPENDENCY_CACHE_SRC_DIR}/matrix-resurrected/Matrix-Resurrected.ttf")
set(MATRIX_FONT_GEN
    "${CMAKE_BINARY_DIR}/generated/data/fonts/matrix_resurrected.c")

# Share the downloaded font between build directories and serialize population.
function(asciichat_prepare_matrix_font)
  get_filename_component(_font_dir "${MATRIX_FONT_SRC}" DIRECTORY)
  file(MAKE_DIRECTORY "${_font_dir}")
  # Wait until any preceding downloader finishes (each holder is bounded by its
  # own retry/timeout budget and GUARD FUNCTION releases the lock on return or
  # fatal error), keeping the lock held through the final atomic rename.
  file(LOCK "${_font_dir}/populate.lock" GUARD FUNCTION)
  if(NOT EXISTS "${MATRIX_FONT_SRC}")
    set(_font_download_ok FALSE)
    set(_font_backoff 1)
    foreach(_font_attempt RANGE 1 5)
      file(
        DOWNLOAD
        "${MATRIX_FONT_URL}"
        "${MATRIX_FONT_SRC}.tmp"
        SHOW_PROGRESS
        INACTIVITY_TIMEOUT
        30
        TIMEOUT
        60
        TLS_VERIFY
        ON
        STATUS
        _font_download_status)
      list(GET _font_download_status 0 _font_download_code)
      if(_font_download_code EQUAL 0)
        set(_font_download_ok TRUE)
        break()
      endif()
      file(REMOVE "${MATRIX_FONT_SRC}.tmp")
      if(_font_attempt LESS 5)
        message(
          WARNING
            "Matrix font download attempt ${_font_attempt}/5 failed (${_font_download_status}); retrying in ${_font_backoff}s..."
        )
        execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep "${_font_backoff}")
        math(EXPR _font_backoff "${_font_backoff} * 2")
      endif()
    endforeach()
    if(NOT _font_download_ok)
      message(
        FATAL_ERROR
          "Matrix font download failed after 5 attempts: ${_font_download_status}"
      )
    endif()
    file(RENAME "${MATRIX_FONT_SRC}.tmp" "${MATRIX_FONT_SRC}")
  endif()
endfunction()
asciichat_prepare_matrix_font()

# Convert to C array at configure time (critical: must exist before WASM
# configure)
if(NOT EXISTS "${MATRIX_FONT_GEN}"
   OR "${MATRIX_FONT_SRC}" IS_NEWER_THAN "${MATRIX_FONT_GEN}")
  message(STATUS "Generating matrix font C array at configure time...")
  execute_process(
    COMMAND
      ${CMAKE_COMMAND} "-DINPUT=${MATRIX_FONT_SRC}"
      "-DOUTPUT=${MATRIX_FONT_GEN}" "-DVAR_NAME=g_font_matrix_resurrected" "-P"
      "${CMAKE_SOURCE_DIR}/cmake/tools/bin2c.cmake"
    RESULT_VARIABLE BIN2C_RESULT)
  if(NOT BIN2C_RESULT EQUAL 0)
    message(FATAL_ERROR "Failed to convert matrix font to C array")
  endif()
  message(STATUS "Matrix font generated: ${MATRIX_FONT_GEN}")
endif()

# =============================================================================
# Default Font Embedding (DejaVu Sans Mono)
# =============================================================================
# Embeds the vendored DejaVuSansMono.ttf as a C array for fallback.
# Configure must remain network-independent; the font and license are checked
# in.

set(DEFAULT_FONT_VENDOR
    "${CMAKE_SOURCE_DIR}/cmake/assets/fonts/DejaVuSansMono.ttf")
set(DEFAULT_FONT_SRC "${CMAKE_BINARY_DIR}/fonts/DejaVuSansMono.ttf")
set(DEFAULT_FONT_GEN "${CMAKE_BINARY_DIR}/generated/data/fonts/default.c")

if(NOT EXISTS "${DEFAULT_FONT_VENDOR}")
  message(
    FATAL_ERROR "Vendored DejaVuSansMono.ttf is missing: ${DEFAULT_FONT_VENDOR}"
  )
endif()
file(COPY_FILE "${DEFAULT_FONT_VENDOR}" "${DEFAULT_FONT_SRC}" ONLY_IF_DIFFERENT)

# Convert to C array at configure time (critical: must exist before WASM
# configure)
if(NOT EXISTS "${DEFAULT_FONT_GEN}"
   OR "${DEFAULT_FONT_SRC}" IS_NEWER_THAN "${DEFAULT_FONT_GEN}")
  message(STATUS "Generating default font C array at configure time...")
  execute_process(
    COMMAND
      ${CMAKE_COMMAND} "-DINPUT=${DEFAULT_FONT_SRC}"
      "-DOUTPUT=${DEFAULT_FONT_GEN}" "-DVAR_NAME=g_font_default" "-P"
      "${CMAKE_SOURCE_DIR}/cmake/tools/bin2c.cmake"
    RESULT_VARIABLE BIN2C_RESULT)
  if(NOT BIN2C_RESULT EQUAL 0)
    message(FATAL_ERROR "Failed to convert default font to C array")
  endif()
  message(STATUS "Default font generated: ${DEFAULT_FONT_GEN}")
endif()

# Create custom commands to generate C arrays at build time
# This ensures --clean-first regenerates the files automatically
add_custom_command(
  OUTPUT "${MATRIX_FONT_GEN}"
  COMMAND
    ${CMAKE_COMMAND} "-DINPUT=${MATRIX_FONT_SRC}" "-DOUTPUT=${MATRIX_FONT_GEN}"
    "-DVAR_NAME=g_font_matrix_resurrected" "-P"
    "${CMAKE_SOURCE_DIR}/cmake/tools/bin2c.cmake"
  DEPENDS "${MATRIX_FONT_SRC}"
  COMMENT "Embedding Matrix-Resurrected.ttf as C array"
  VERBATIM)

add_custom_command(
  OUTPUT "${DEFAULT_FONT_GEN}"
  COMMAND
    ${CMAKE_COMMAND} "-DINPUT=${DEFAULT_FONT_SRC}"
    "-DOUTPUT=${DEFAULT_FONT_GEN}" "-DVAR_NAME=g_font_default" "-P"
    "${CMAKE_SOURCE_DIR}/cmake/tools/bin2c.cmake"
  DEPENDS "${DEFAULT_FONT_SRC}"
  COMMENT "Embedding DejaVuSansMono.ttf as C array"
  VERBATIM)

# Create custom target to ensure fonts are built before main targets
add_custom_target(
  generate_fonts
  ALL
  DEPENDS "${MATRIX_FONT_GEN}" "${DEFAULT_FONT_GEN}")
