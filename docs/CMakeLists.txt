cmake_minimum_required(VERSION 3.24)

# This directory is intentionally usable in two modes:
#
#   Standalone (fast docs-only build):
#     cmake -S docs -B build/docs -DASCII_CHAT_SOURCE_DIR=...
#     cmake --build build/docs --target docs
#
#   Main project build: Documentation.cmake adds this directory and supplies the
# repository/build roots. No native targets or third-party libraries are needed.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(ascii-chat-docs NONE)
  if(NOT DEFINED ASCII_CHAT_SOURCE_DIR)
    get_filename_component(ASCII_CHAT_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
  endif()
  set(ASCII_CHAT_BINARY_DIR "${CMAKE_BINARY_DIR}")
  set(ASCIICHAT_DOCS_STANDALONE ON)
else()
  set(ASCIICHAT_DOCS_STANDALONE OFF)
endif()

get_filename_component(ASCII_CHAT_SOURCE_DIR "${ASCII_CHAT_SOURCE_DIR}" ABSOLUTE)
get_filename_component(ASCII_CHAT_BINARY_DIR "${ASCII_CHAT_BINARY_DIR}" ABSOLUTE)

if(NOT EXISTS "${ASCII_CHAT_SOURCE_DIR}/deps/raplace/cmake/Raplace.cmake")
  find_package(Git REQUIRED)
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" submodule update --init -- deps/raplace
    WORKING_DIRECTORY "${ASCII_CHAT_SOURCE_DIR}"
    COMMAND_ERROR_IS_FATAL ANY)
endif()
include("${ASCII_CHAT_SOURCE_DIR}/deps/raplace/cmake/Raplace.cmake")
if(ASCIICHAT_RAPLACE_EXECUTABLE)
  set(RAPLACE_EXECUTABLE "${ASCIICHAT_RAPLACE_EXECUTABLE}")
endif()
if(ASCIICHAT_CARGO_EXECUTABLE AND NOT RAPLACE_CARGO_EXECUTABLE)
  set(RAPLACE_CARGO_EXECUTABLE "${ASCIICHAT_CARGO_EXECUTABLE}")
endif()
set(_raplace_verify)
if(ASCIICHAT_RAPLACE_VERIFY_CONTENT OR DEFINED ENV{CI})
  set(_raplace_verify VERIFY_CONTENT)
endif()
raplace_configure_templates(
  ascii-chat-template SOURCE_DIR "${ASCII_CHAT_SOURCE_DIR}" PACKAGE_DIR "${ASCII_CHAT_SOURCE_DIR}/deps/raplace"
  OUTPUT_VARIABLE ASCIICHAT_OPTION_OUTPUT EXECUTABLE_VARIABLE ASCIICHAT_RAPLACE_HOST INCLUDE_OUTPUT_DIR PROJECT_ONLY
  ${_raplace_verify})

include("${ASCIICHAT_OPTION_OUTPUT}/brand.cmake")

find_package(Doxygen REQUIRED)
find_package(Git QUIET)

# Resolve version badges again when rendering docs so a tag can change them
# without reconfiguring either the standalone or native build.
set(docs_version "${ASCII_CHAT_VERSION}")
if(NOT docs_version AND ASCIICHAT_EXPLICIT_VERSION)
  set(docs_version "v${ASCIICHAT_EXPLICIT_VERSION}")
endif()
set(docs_library_version "${ASCII_CHAT_LIBRARY_VERSION}")
if(NOT docs_library_version AND _LIB_VERSION_TYPE STREQUAL "command-line")
  set(docs_library_version "lib/v${ASCIICHAT_LIB_VERSION}")
endif()

if(NOT DEFINED ASCII_CHAT_DOC_SHA OR ASCII_CHAT_DOC_SHA STREQUAL "")
  execute_process(
    COMMAND git -C "${ASCII_CHAT_SOURCE_DIR}" rev-parse --short=12 HEAD OUTPUT_VARIABLE ASCII_CHAT_DOC_SHA
                                                                                        OUTPUT_STRIP_TRAILING_WHITESPACE
                                                                                        ERROR_QUIET)
  if(ASCII_CHAT_DOC_SHA STREQUAL "")
    set(ASCII_CHAT_DOC_SHA "development")
  endif()
endif()

set(PROJECT_NAME_FULL "ascii-chat")
set(PROJECT_BUNDLE_ID "com.zfo.gg.ascii-chat")
set(AWESOME_CSS_DIR "${ASCII_CHAT_SOURCE_DIR}/deps/doxygen-awesome-css")
set(DOXYLAYOUTFILE_OUT "${CMAKE_CURRENT_BINARY_DIR}/DoxygenLayout.xml")
set(DOXYFILE_HTML "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile.html")
set(GENERATE_HTML "YES")
set(GENERATE_MAN "NO")
set(CUSTOM_THEME_FILENAME "${CMAKE_CURRENT_BINARY_DIR}/custom-theme-${ASCII_CHAT_DOC_SHA}.css")
set(DOC_ACDS_TOPIC "${ASCIICHAT_OPTION_OUTPUT}/docs/topics/acds.dox")
set(DOC_HEADER_SOURCE "${ASCII_CHAT_SOURCE_DIR}/docs/header.html")
set(DOC_HEADER_OUT "${CMAKE_CURRENT_BINARY_DIR}/header.html")

file(MAKE_DIRECTORY "${ASCII_CHAT_BINARY_DIR}/share/doc/html" "${ASCII_CHAT_BINARY_DIR}/docs")

configure_file("${ASCII_CHAT_SOURCE_DIR}/docs/custom-theme-v2.css" "${CUSTOM_THEME_FILENAME}" COPYONLY)

# Keep the marker in sync with docs/header.html. The closing tags after it
# make the source a complete document for dprint. Doxyfile.in uses the
# fragment through the marker as HTML_HEADER so Doxygen can finish the page.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DOC_HEADER_SOURCE}")
file(READ "${DOC_HEADER_SOURCE}" DOC_HEADER_CONTENT)
set(DOC_HEADER_END_MARKER "<!-- end header part -->")
string(FIND "${DOC_HEADER_CONTENT}" "${DOC_HEADER_END_MARKER}" DOC_HEADER_END)
if(DOC_HEADER_END EQUAL -1)
  message(FATAL_ERROR "Missing ${DOC_HEADER_END_MARKER} in ${DOC_HEADER_SOURCE}")
endif()
string(LENGTH "${DOC_HEADER_END_MARKER}" DOC_HEADER_MARKER_LENGTH)
math(EXPR DOC_HEADER_LENGTH "${DOC_HEADER_END} + ${DOC_HEADER_MARKER_LENGTH}")
string(SUBSTRING "${DOC_HEADER_CONTENT}" 0 ${DOC_HEADER_LENGTH} DOC_HEADER_FRAGMENT)
# Leave just the version substitutions for the build-time pass.
set(ASCII_CHAT_VERSION "@ASCII_CHAT_VERSION@")
set(ASCII_CHAT_LIBRARY_VERSION "@ASCII_CHAT_LIBRARY_VERSION@")
set(ASCII_CHAT_PROTOCOL_VERSION "@ASCII_CHAT_PROTOCOL_VERSION@")
set(PROJECT_VERSION "@PROJECT_VERSION@")
file(CONFIGURE OUTPUT "${DOC_HEADER_OUT}.in" CONTENT "${DOC_HEADER_FRAGMENT}\n" @ONLY)

configure_file("${ASCII_CHAT_SOURCE_DIR}/docs/DoxygenLayout.xml.in" "${DOXYLAYOUTFILE_OUT}" @ONLY)
configure_file("${ASCII_CHAT_SOURCE_DIR}/docs/Doxyfile.in" "${DOXYFILE_HTML}.in" @ONLY)

set(docs_version_command
    "${CMAKE_COMMAND}" "-DSOURCE_DIR=${ASCII_CHAT_SOURCE_DIR}" "-DVERSION_DIR=${CMAKE_BINARY_DIR}/raplace/version"
    "-DRAPLACE_EXECUTABLE=${ASCIICHAT_RAPLACE_HOST}" "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
    "-DASCIICHAT_VERSION_DATE_TAG=${ASCIICHAT_VERSION_DATE_TAG}" "-DASCII_CHAT_VERSION=${docs_version}"
    "-DASCII_CHAT_LIBRARY_VERSION=${docs_library_version}" "-DHEADER=${DOC_HEADER_OUT}" "-DDOXYFILE=${DOXYFILE_HTML}" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/Version.cmake")
execute_process(COMMAND ${docs_version_command} COMMAND_ERROR_IS_FATAL ANY)

add_custom_target(
  docs-html
  COMMAND ${docs_version_command}
  COMMAND "${DOXYGEN_EXECUTABLE}" "${DOXYFILE_HTML}"
  COMMAND "${CMAKE_COMMAND}" -DDOC_OUTPUT_DIR=${ASCII_CHAT_BINARY_DIR}/share/doc/html -P
          "${ASCII_CHAT_SOURCE_DIR}/docs/compatibility-page-aliases.cmake"
  WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
  COMMENT "Generating HTML documentation with Doxygen"
  VERBATIM)

add_dependencies(docs-html ascii-chat-template)

if(ASCIICHAT_DOCS_STANDALONE)
  add_custom_target(docs DEPENDS docs-html COMMENT "Documentation build complete")
endif()

if(NOT ASCIICHAT_DOCS_STANDALONE)
  # Keep the main-build output location and the existing docs-open workflow.
  add_custom_target(
    docs-open
    COMMAND ${CMAKE_COMMAND} -E echo "Documentation generated in ${ASCII_CHAT_BINARY_DIR}/share/doc/html/index.html"
    DEPENDS docs-html
    VERBATIM)
endif()

message(STATUS "Documentation target 'docs' is available (docs-only CMake project)")
