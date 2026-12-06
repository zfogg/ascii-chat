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
    get_filename_component(
      ASCII_CHAT_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.."
      ABSOLUTE)
  endif()
  set(ASCII_CHAT_BINARY_DIR "${CMAKE_BINARY_DIR}")
  set(ASCIICHAT_DOCS_STANDALONE ON)
else()
  set(ASCIICHAT_DOCS_STANDALONE OFF)
endif()

get_filename_component(
  ASCII_CHAT_SOURCE_DIR "${ASCII_CHAT_SOURCE_DIR}"
  ABSOLUTE)
get_filename_component(
  ASCII_CHAT_BINARY_DIR "${ASCII_CHAT_BINARY_DIR}"
  ABSOLUTE)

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
raplace_configure_templates(
  ascii-chat-template
  SOURCE_DIR
  "${ASCII_CHAT_SOURCE_DIR}"
  PACKAGE_DIR
  "${ASCII_CHAT_SOURCE_DIR}/deps/raplace"
  OUTPUT_VARIABLE
  ASCIICHAT_OPTION_OUTPUT
  EXECUTABLE_VARIABLE
  ASCIICHAT_RAPLACE_HOST
  INCLUDE_OUTPUT_DIR)

find_package(Doxygen REQUIRED)
find_package(Git QUIET)

set(ASCIICHAT_SOURCE_DIR "${ASCII_CHAT_SOURCE_DIR}")
include("${ASCII_CHAT_SOURCE_DIR}/cmake/install/ProtocolVersion.cmake")
set_property(
  DIRECTORY
  APPEND
  PROPERTY
    CMAKE_CONFIGURE_DEPENDS
    "${ASCII_CHAT_SOURCE_DIR}/cmake/install/ProtocolVersion.txt")
protocol_version_detect()
set(ASCII_CHAT_PROTOCOL_VERSION "${ASCIICHAT_PROTOCOL_VERSION_TAG}")
if(GIT_EXECUTABLE)
  execute_process(
    COMMAND
      "${GIT_EXECUTABLE}"
      describe
      --tags
      --long
      --dirty
      --match
      "${ASCIICHAT_PROTOCOL_VERSION_TAG}"
    WORKING_DIRECTORY "${ASCII_CHAT_SOURCE_DIR}"
    OUTPUT_VARIABLE
      protocol_version_description OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(protocol_version_description)
    set(ASCII_CHAT_PROTOCOL_VERSION "${protocol_version_description}")
  endif()
endif()

# Include the tag, commit distance, and abbreviated hash for each release
# family.
if(NOT DEFINED ASCII_CHAT_VERSION OR ASCII_CHAT_VERSION STREQUAL "")
  execute_process(
    COMMAND
      git
      -C
      "${ASCII_CHAT_SOURCE_DIR}"
      describe
      --tags
      --long
      --always
      --dirty
      --match
      "v[0-9]*"
    OUTPUT_VARIABLE
      ASCII_CHAT_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(ASCII_CHAT_VERSION STREQUAL "")
    set(ASCII_CHAT_VERSION "development")
  endif()
endif()

if(NOT DEFINED ASCII_CHAT_LIBRARY_VERSION
   OR ASCII_CHAT_LIBRARY_VERSION STREQUAL "")
  execute_process(
    COMMAND
      git
      -C
      "${ASCII_CHAT_SOURCE_DIR}"
      describe
      --tags
      --long
      --always
      --dirty
      --match
      "lib/v[0-9]*"
    OUTPUT_VARIABLE
      ASCII_CHAT_LIBRARY_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(ASCII_CHAT_LIBRARY_VERSION STREQUAL "")
    set(ASCII_CHAT_LIBRARY_VERSION "unreleased")
  endif()
endif()

if(NOT DEFINED ASCII_CHAT_DOC_SHA OR ASCII_CHAT_DOC_SHA STREQUAL "")
  execute_process(
    COMMAND git -C "${ASCII_CHAT_SOURCE_DIR}" rev-parse --short=12 HEAD
    OUTPUT_VARIABLE
      ASCII_CHAT_DOC_SHA OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(ASCII_CHAT_DOC_SHA STREQUAL "")
    set(ASCII_CHAT_DOC_SHA "development")
  endif()
endif()

set(PROJECT_VERSION "${ASCII_CHAT_VERSION}")
set(PROJECT_NAME_FULL "ascii-chat")
set(PROJECT_BUNDLE_ID "com.zfo.gg.ascii-chat")
set(AWESOME_CSS_DIR "${ASCII_CHAT_SOURCE_DIR}/deps/doxygen-awesome-css")
set(DOXYLAYOUTFILE_OUT "${CMAKE_CURRENT_BINARY_DIR}/DoxygenLayout.xml")
set(DOXYFILE_HTML "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile.html")
set(GENERATE_HTML "YES")
set(GENERATE_MAN "NO")
set(CUSTOM_THEME_FILENAME
    "${CMAKE_CURRENT_BINARY_DIR}/custom-theme-${ASCII_CHAT_DOC_SHA}.css")
set(DOC_ACDS_TOPIC "${ASCIICHAT_OPTION_OUTPUT}/docs/topics/acds.dox")
set(DOC_HEADER_SOURCE "${ASCII_CHAT_SOURCE_DIR}/docs/header.html")
set(DOC_HEADER_OUT "${CMAKE_CURRENT_BINARY_DIR}/header.html")

file(MAKE_DIRECTORY "${ASCII_CHAT_BINARY_DIR}/share/doc/html"
     "${ASCII_CHAT_BINARY_DIR}/docs")

configure_file(
  "${ASCII_CHAT_SOURCE_DIR}/docs/custom-theme-v2.css" "${CUSTOM_THEME_FILENAME}"
  COPYONLY)

# Keep the marker in sync with docs/header.html. The closing tags after it
# make the source a complete document for dprint. Doxyfile.in uses the
# fragment through the marker as HTML_HEADER so Doxygen can finish the page.
set_property(
  DIRECTORY
  APPEND
  PROPERTY CMAKE_CONFIGURE_DEPENDS "${DOC_HEADER_SOURCE}")
file(READ "${DOC_HEADER_SOURCE}" DOC_HEADER_CONTENT)
set(DOC_HEADER_END_MARKER "<!-- end header part -->")
string(FIND "${DOC_HEADER_CONTENT}" "${DOC_HEADER_END_MARKER}" DOC_HEADER_END)
if(DOC_HEADER_END EQUAL -1)
  message(
    FATAL_ERROR "Missing ${DOC_HEADER_END_MARKER} in ${DOC_HEADER_SOURCE}")
endif()
string(LENGTH "${DOC_HEADER_END_MARKER}" DOC_HEADER_MARKER_LENGTH)
math(EXPR DOC_HEADER_LENGTH "${DOC_HEADER_END} + ${DOC_HEADER_MARKER_LENGTH}")
string(SUBSTRING "${DOC_HEADER_CONTENT}" 0 ${DOC_HEADER_LENGTH}
       DOC_HEADER_FRAGMENT)
file(
  CONFIGURE
  OUTPUT "${DOC_HEADER_OUT}"
  CONTENT "${DOC_HEADER_FRAGMENT}\n"
  @ONLY)

configure_file(
  "${ASCII_CHAT_SOURCE_DIR}/docs/DoxygenLayout.xml.in" "${DOXYLAYOUTFILE_OUT}"
  @ONLY)
configure_file(
  "${ASCII_CHAT_SOURCE_DIR}/docs/Doxyfile.in" "${DOXYFILE_HTML}"
  @ONLY)

add_custom_target(
  docs-html
  COMMAND "${DOXYGEN_EXECUTABLE}" "${DOXYFILE_HTML}"
  COMMAND
    "${CMAKE_COMMAND}" -DDOC_OUTPUT_DIR=${ASCII_CHAT_BINARY_DIR}/share/doc/html
    -P "${ASCII_CHAT_SOURCE_DIR}/docs/compatibility-page-aliases.cmake"
  WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
  COMMENT "Generating HTML documentation with Doxygen"
  VERBATIM)

add_dependencies(docs-html ascii-chat-template)

if(ASCIICHAT_DOCS_STANDALONE)
  add_custom_target(
    docs
    DEPENDS docs-html
    COMMENT "Documentation build complete")
endif()

if(NOT ASCIICHAT_DOCS_STANDALONE)
  # Keep the main-build output location and the existing docs-open workflow.
  add_custom_target(
    docs-open
    COMMAND
      ${CMAKE_COMMAND} -E echo
      "Documentation generated in ${ASCII_CHAT_BINARY_DIR}/share/doc/html/index.html"
    DEPENDS docs-html
    VERBATIM)
endif()

message(
  STATUS "Documentation target 'docs' is available (docs-only CMake project)")
