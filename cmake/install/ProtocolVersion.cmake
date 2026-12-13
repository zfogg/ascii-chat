include("${CMAKE_CURRENT_LIST_DIR}/QueryVersion.cmake")

macro(protocol_version_detect)
  set(ASCIICHAT_PROTOCOL_VERSION_TAG "${ASCIICHAT_GIT_PROTOCOL_TAG}")
  if(NOT ASCIICHAT_PROTOCOL_VERSION_TAG MATCHES
     "^proto/v(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$")
    message(
      FATAL_ERROR
        "Invalid ACIP tag '${ASCIICHAT_PROTOCOL_VERSION_TAG}'; expected proto/vX.Y.Z"
    )
  endif()
  set(ASCIICHAT_PROTOCOL_VERSION_MAJOR "${CMAKE_MATCH_1}")
  set(ASCIICHAT_PROTOCOL_VERSION_MINOR "${CMAKE_MATCH_2}")
  set(ASCIICHAT_PROTOCOL_VERSION_PATCH "${CMAKE_MATCH_3}")
endmacro()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  find_program(GIT_EXECUTABLE NAMES git REQUIRED)
  get_filename_component(source_dir "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
  set(ASCIICHAT_SOURCE_DIR "${source_dir}")
  asciichat_version_tag(protocol tag)
  if(NOT tag)
    message(FATAL_ERROR "No stable proto/vX.Y.Z Git tag is reachable from HEAD")
  endif()
  set(record "${CMAKE_CURRENT_LIST_DIR}/ProtocolVersion.txt")
  if(EXISTS "${record}")
    file(STRINGS "${record}" recorded LIMIT_COUNT 1)
    string(REGEX REPLACE "^proto/v" "" current "${recorded}")
    string(SUBSTRING "${tag}" 7 -1 selected)
    if(selected VERSION_LESS current)
      message(
        FATAL_ERROR
          "Reachable ${tag} predates recorded ${recorded}. Fetch the release tag before updating the protocol record."
      )
    endif()
  endif()
  file(CONFIGURE OUTPUT "${record}" CONTENT "${tag}\n" @ONLY)
  message(STATUS "Recorded ${tag} as the minimum ACIP protocol version")
endif()
