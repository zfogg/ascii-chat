cmake_minimum_required(VERSION 3.24)

include("${SOURCE_DIR}/cmake/install/Version.cmake")
asciichat_version_render("${SOURCE_DIR}" "${VERSION_DIR}"
                         "${RAPLACE_EXECUTABLE}")
include("${ASCIICHAT_VERSION_DATA}")

if(NOT ASCII_CHAT_VERSION)
  if(GIT_DESCRIBE_CONFIGURE)
    set(ASCII_CHAT_VERSION "${GIT_DESCRIBE_CONFIGURE}")
  elseif(PROJECT_VERSION_FROM_GIT)
    set(ASCII_CHAT_VERSION "v${PROJECT_VERSION_FROM_GIT}")
  else()
    set(ASCII_CHAT_VERSION "development")
  endif()
endif()

if(NOT ASCII_CHAT_LIBRARY_VERSION)
  library_version_detect()
  set(ASCII_CHAT_LIBRARY_VERSION "lib/v${ASCIICHAT_LIB_VERSION}")
endif()
set(ASCII_CHAT_PROTOCOL_VERSION "${ASCIICHAT_GIT_PROTOCOL_TAG}")
set(PROJECT_VERSION "${ASCII_CHAT_VERSION}")

configure_file("${HEADER}.in" "${HEADER}" @ONLY)
configure_file("${DOXYFILE}.in" "${DOXYFILE}" @ONLY)
