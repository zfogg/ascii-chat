function(protocol_version_from_git source_dir out_tag)
  set(${out_tag} "" PARENT_SCOPE)
  if(NOT GIT_EXECUTABLE OR NOT EXISTS "${source_dir}/.git")
    return()
  endif()

  execute_process(
    COMMAND
      "${GIT_EXECUTABLE}"
      tag
      --merged
      HEAD
      --sort=-version:refname
      --list
      "proto/v*"
    WORKING_DIRECTORY "${source_dir}"
    OUTPUT_VARIABLE tags OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
    TIMEOUT 10)
  string(REPLACE "\n" ";" tags "${tags}")
  foreach(tag IN LISTS tags)
    if(tag MATCHES
       "^proto/v(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$")
      set(${out_tag} "${tag}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

macro(protocol_version_detect)
  file(STRINGS "${ASCIICHAT_SOURCE_DIR}/cmake/install/ProtocolVersion.txt"
       _recorded_protocol LIMIT_COUNT 1)
  protocol_version_from_git("${ASCIICHAT_SOURCE_DIR}" _tagged_protocol)
  string(REPLACE "proto/v" "" _recorded_version "${_recorded_protocol}")
  string(REPLACE "proto/v" "" _tagged_version "${_tagged_protocol}")
  # A protocol change must take effect while its release tag is still pending.
  if(_tagged_version VERSION_GREATER _recorded_version)
    set(ASCIICHAT_PROTOCOL_VERSION_TAG "${_tagged_protocol}")
  else()
    set(ASCIICHAT_PROTOCOL_VERSION_TAG "${_recorded_protocol}")
  endif()
  message(STATUS "ACIP version ${ASCIICHAT_PROTOCOL_VERSION_TAG}")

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
  protocol_version_from_git("${source_dir}" tag)
  if(NOT tag)
    message(FATAL_ERROR "No stable proto/vX.Y.Z Git tag is reachable from HEAD")
  endif()
  file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/ProtocolVersion.txt" recorded LIMIT_COUNT 1)
  string(REPLACE "proto/v" "" recorded_version "${recorded}")
  string(REPLACE "proto/v" "" tag_version "${tag}")
  if(tag_version VERSION_LESS recorded_version)
    message(FATAL_ERROR "Reachable protocol tag predates ${recorded}")
  endif()
  file(WRITE "${CMAKE_CURRENT_LIST_DIR}/ProtocolVersion.txt" "${tag}\n")
  message(STATUS "Recorded ${tag} for builds without the Git tag")
endif()
