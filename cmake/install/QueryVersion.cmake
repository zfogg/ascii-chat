cmake_minimum_required(VERSION 3.24)

# Match stable release tags, preserving the existing independent tag families.
function(asciichat_version_tag kind out)
  if(kind STREQUAL "library")
    set(pattern "lib/v[0-9]*.[0-9]*.[0-9]*")
    set(version "[0-9]+")
  elseif(kind STREQUAL "protocol")
    set(pattern "proto/v*")
    set(version "(0|[1-9][0-9]*)")
  else()
    message(FATAL_ERROR "Unknown Git version kind: ${kind}")
  endif()
  asciichat_version_git(
    tags
    tag
    --merged
    HEAD
    --sort=-version:refname
    --list
    "${pattern}")
  string(REPLACE "\n" ";" tags "${tags}")
  set(${out} "" PARENT_SCOPE)
  string(REGEX REPLACE "/.*" "" family "${pattern}")
  foreach(tag IN LISTS tags)
    if(tag MATCHES "^${family}/v${version}[.]${version}[.]${version}$")
      set(${out} "${tag}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

function(asciichat_version_git out)
  if(GIT_EXECUTABLE AND EXISTS "${ASCIICHAT_SOURCE_DIR}/.git")
    execute_process(
      COMMAND "${GIT_EXECUTABLE}" ${ARGN}
      WORKING_DIRECTORY "${ASCIICHAT_SOURCE_DIR}"
      OUTPUT_VARIABLE result OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
      RESULT_VARIABLE status
      TIMEOUT 30)
    if(status STREQUAL "0")
      set(${out} "${result}" PARENT_SCOPE)
      return()
    endif()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

function(asciichat_version_describe out)
  asciichat_version_git(
    value
    describe
    --tags
    --long
    --dirty
    --always
    --match
    "v[0-9]*.[0-9]*.[0-9]*"
    --exclude
    "v*-*"
    --exclude
    "v*+*")
  if(NOT value MATCHES
     "^([a-f0-9]+|v[0-9]+[.][0-9]+[.][0-9]+(-[0-9]+-g[a-f0-9]+)?)(-dirty)?$")
    set(value "")
  endif()
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

function(asciichat_version_date out tag)
  if(NOT tag)
    asciichat_version_describe(description)
    if(description MATCHES "^(v[0-9]+[.][0-9]+[.][0-9]+)(-|$)")
      set(tag "${CMAKE_MATCH_1}")
    endif()
  endif()
  if(tag)
    asciichat_version_git(date log -1 --format=%cs "refs/tags/${tag}" --)
  endif()
  if(NOT date)
    asciichat_version_git(date log -1 --format=%cs --max-parents=0 HEAD --)
  endif()
  if(NOT date)
    set(date "2013-11-20")
  endif()
  set(${out} "${date}" PARENT_SCOPE)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  set(ASCIICHAT_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../..")
  if(NOT DEFINED GIT_EXECUTABLE)
    find_program(GIT_EXECUTABLE NAMES git REQUIRED)
  endif()
  if(KIND STREQUAL "application")
    asciichat_version_describe(value)
  elseif(KIND STREQUAL "date")
    asciichat_version_date(value "${VERSION_DATE_TAG}")
  else()
    asciichat_version_tag("${KIND}" value)
    if(KIND STREQUAL "protocol")
      file(
        STRINGS "${CMAKE_CURRENT_LIST_DIR}/ProtocolVersion.txt" recorded
        LIMIT_COUNT 1)
      if(NOT recorded MATCHES
         "^proto/v(0|[1-9][0-9]*)[.](0|[1-9][0-9]*)[.](0|[1-9][0-9]*)$")
        message(
          FATAL_ERROR
            "Invalid recorded ACIP tag '${recorded}', expected proto/vX.Y.Z")
      endif()
      string(SUBSTRING "${recorded}" 7 -1 floor)
      if(value)
        string(SUBSTRING "${value}" 7 -1 reachable)
      endif()
      # A shallow checkout can expose an older tag even though its source
      # already implements the newer, recorded wire protocol.
      if(NOT value OR reachable VERSION_LESS floor)
        set(value "${recorded}")
      endif()
    endif()
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E echo "${value}"
    COMMAND_ERROR_IS_FATAL ANY)
endif()
