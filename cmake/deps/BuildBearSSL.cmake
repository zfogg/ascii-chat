cmake_minimum_required(VERSION 3.30)

foreach(_required SOURCE WORK OUTPUT MAKE COMPILER ARCHIVER MODE)
  if(NOT DEFINED BEARSSL_${_required} OR "${BEARSSL_${_required}}" STREQUAL "")
    message(FATAL_ERROR "BEARSSL_${_required} is required")
  endif()
endforeach()
get_filename_component(_cache "${BEARSSL_OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${_cache}")
file(LOCK "${_cache}/.build.lock" GUARD PROCESS TIMEOUT 1200)
if(EXISTS "${BEARSSL_OUTPUT}")
  message(STATUS "BearSSL cache hit: ${BEARSSL_OUTPUT}")
  return()
endif()
if(NOT EXISTS "${BEARSSL_WORK}/.source-ready")
  file(MAKE_DIRECTORY "${BEARSSL_WORK}")
  file(
    COPY
    "${BEARSSL_SOURCE}/"
    DESTINATION
    "${BEARSSL_WORK}"
    PATTERN
    ".git"
    EXCLUDE
    PATTERN
    "build"
    EXCLUDE)
  file(TOUCH "${BEARSSL_WORK}/.source-ready")
endif()
if(BEARSSL_MODE STREQUAL "nmake")
  file(MAKE_DIRECTORY "${BEARSSL_WORK}/build/obj")
  set(_command
      "${CMAKE_COMMAND}"
      -E
      env
      --unset=MAKEFLAGS
      --unset=NMAKEFLAGS
      "${BEARSSL_MAKE}"
      /F
      mk/NMake.mk
      "CC=\"${BEARSSL_COMPILER}\" ${BEARSSL_COMPILER_ARGS}"
      "AR=\"${BEARSSL_ARCHIVER}\""
      lib)
  set(_built "${BEARSSL_WORK}/build/bearssls.lib")
else()
  set(_command "${BEARSSL_MAKE}" lib "CC=\"${BEARSSL_COMPILER}\""
      "AR=\"${BEARSSL_ARCHIVER}\"" "CFLAGS=${BEARSSL_CFLAGS}")
  set(_built "${BEARSSL_WORK}/build/libbearssl.a")
endif()
execute_process(
  COMMAND ${_command}
  WORKING_DIRECTORY "${BEARSSL_WORK}"
  RESULT_VARIABLE _result)
if(NOT _result STREQUAL "0")
  message(FATAL_ERROR "BearSSL build failed: ${_result}")
endif()
if(NOT EXISTS "${_built}")
  message(FATAL_ERROR "BearSSL did not produce ${_built}")
endif()
file(COPY_FILE "${_built}" "${BEARSSL_OUTPUT}")
