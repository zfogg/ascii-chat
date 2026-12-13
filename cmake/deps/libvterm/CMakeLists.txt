cmake_minimum_required(VERSION 3.30)
project(cached_libvterm LANGUAGES C)
find_package(Perl REQUIRED)
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/encoding")
file(GLOB _tables CONFIGURE_DEPENDS "${LIBVTERM_SOURCE_DIR}/src/encoding/*.tbl")
set(_generated)
foreach(_table IN LISTS _tables)
  get_filename_component(_name "${_table}" NAME_WE)
  set(_output "${CMAKE_BINARY_DIR}/encoding/${_name}.inc")
  add_custom_command(
    OUTPUT "${_output}"
    COMMAND
      "${CMAKE_COMMAND}"
      "-DPERL=${PERL_EXECUTABLE}"
      "-DGENERATOR=${LIBVTERM_SOURCE_DIR}/tbl2inc_c.pl"
      "-DINPUT=${_table}"
      "-DOUTPUT=${_output}"
      -P
      "${CMAKE_CURRENT_LIST_DIR}/../../scripts/GenerateVtermEncoding.cmake"
    DEPENDS
      "${_table}" "${LIBVTERM_SOURCE_DIR}/tbl2inc_c.pl"
      "${CMAKE_CURRENT_LIST_DIR}/../../scripts/GenerateVtermEncoding.cmake"
    VERBATIM)
  list(APPEND _generated "${_output}")
endforeach()
file(GLOB _sources CONFIGURE_DEPENDS "${LIBVTERM_SOURCE_DIR}/src/*.c")
list(REMOVE_ITEM _sources "${LIBVTERM_SOURCE_DIR}/src/encoding.c")
configure_file(
  "${LIBVTERM_SOURCE_DIR}/src/encoding.c" "${CMAKE_BINARY_DIR}/encoding.c"
  COPYONLY)
if(ASCIICHAT_CACHED_LIBRARY_SHARED)
  add_library(
    vterm
    SHARED ${_sources} "${CMAKE_BINARY_DIR}/encoding.c" ${_generated})
else()
  add_library(
    vterm
    STATIC ${_sources} "${CMAKE_BINARY_DIR}/encoding.c" ${_generated})
endif()
target_include_directories(
  vterm
  PUBLIC "${LIBVTERM_SOURCE_DIR}/include"
  PRIVATE "${LIBVTERM_SOURCE_DIR}/src" "${CMAKE_BINARY_DIR}")
if(WIN32)
  target_compile_definitions(vterm PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
if(EMSCRIPTEN)
  target_compile_options(vterm PRIVATE -msimd128)
endif()
set_target_properties(
  vterm
  PROPERTIES
    C_STANDARD
    99
    POSITION_INDEPENDENT_CODE
    ON
    WINDOWS_EXPORT_ALL_SYMBOLS
    ON
    ARCHIVE_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib"
    LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib"
    RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/bin")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    vterm
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()
