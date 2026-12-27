cmake_minimum_required(VERSION 3.20)

# Reusable cmake -P build script for source-built OpenSSL across all platforms
# (musl, iOS, Emscripten, and native Linux/macOS).
#
# Inputs may be supplied via -DOPENSSL_CONFIG_FILE=<path> (recommended so list
# arguments like OPENSSL_CONFIGURE_ARGS and OPENSSL_INSTALL_ARGS pass cleanly
# through ExternalProject_Add without semicolon splitting) or directly via -D.

if(DEFINED OPENSSL_CONFIG_FILE AND NOT "${OPENSSL_CONFIG_FILE}" STREQUAL "")
  if(NOT EXISTS "${OPENSSL_CONFIG_FILE}")
    message(
      FATAL_ERROR "OpenSSL build config file not found: ${OPENSSL_CONFIG_FILE}")
  endif()
  include("${OPENSSL_CONFIG_FILE}")
endif()

foreach(
  _required
  IN
  ITEMS
  OPENSSL_SOURCE_DIR
  OPENSSL_WORK_DIR
  OPENSSL_LOCK_FILE
  OPENSSL_PREFIX
  OPENSSL_CONFIGURE_ARGS
  OPENSSL_CC
  OPENSSL_JOBS
  OPENSSL_EXPECTED_SSL
  OPENSSL_EXPECTED_CRYPTO
  OPENSSL_CONFIG_STAMP
  OPENSSL_SIGNATURE)
  if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
    message(FATAL_ERROR "${_required} is required to build OpenSSL")
  endif()
endforeach()

get_filename_component(_lock_dir "${OPENSSL_LOCK_FILE}" DIRECTORY)
file(MAKE_DIRECTORY "${_lock_dir}")
file(LOCK "${OPENSSL_LOCK_FILE}" GUARD PROCESS TIMEOUT 1200)

if(EXISTS "${OPENSSL_CONFIG_STAMP}"
   AND EXISTS "${OPENSSL_EXPECTED_SSL}" AND EXISTS "${OPENSSL_EXPECTED_CRYPTO}")
  file(READ "${OPENSSL_CONFIG_STAMP}" _cached_signature)
  string(STRIP "${_cached_signature}" _cached_signature)
  if("${_cached_signature}" STREQUAL "${OPENSSL_SIGNATURE}")
    return()
  endif()
endif()

if(NOT DEFINED OPENSSL_INSTALL_ROOT OR "${OPENSSL_INSTALL_ROOT}" STREQUAL "")
  set(OPENSSL_INSTALL_ROOT "${OPENSSL_PREFIX}")
endif()

file(REMOVE_RECURSE "${OPENSSL_WORK_DIR}" "${OPENSSL_INSTALL_ROOT}")
file(MAKE_DIRECTORY "${OPENSSL_WORK_DIR}")

set(_env "${CMAKE_COMMAND}" -E env "CC=${OPENSSL_CC}")
if(DEFINED OPENSSL_CFLAGS AND NOT "${OPENSSL_CFLAGS}" STREQUAL "")
  list(APPEND _env "CFLAGS=${OPENSSL_CFLAGS}")
endif()
if(DEFINED OPENSSL_LDFLAGS AND NOT "${OPENSSL_LDFLAGS}" STREQUAL "")
  list(APPEND _env "LDFLAGS=${OPENSSL_LDFLAGS}")
endif()
if(DEFINED OPENSSL_AR AND NOT "${OPENSSL_AR}" STREQUAL "")
  list(APPEND _env "AR=${OPENSSL_AR}")
endif()
if(DEFINED OPENSSL_RANLIB AND NOT "${OPENSSL_RANLIB}" STREQUAL "")
  list(APPEND _env "RANLIB=${OPENSSL_RANLIB}")
endif()
list(APPEND _env "--")

set(_input_args)
if(EXISTS "/dev/null")
  set(_input_args INPUT_FILE /dev/null)
endif()

execute_process(
  COMMAND
    ${_env} "${OPENSSL_SOURCE_DIR}/Configure" ${OPENSSL_CONFIGURE_ARGS}
    ${_input_args}
  WORKING_DIRECTORY "${OPENSSL_WORK_DIR}"
  RESULT_VARIABLE _configure_result
  OUTPUT_VARIABLE _configure_output
  ERROR_VARIABLE _configure_error)
if(NOT _configure_result EQUAL 0)
  message(
    FATAL_ERROR
      "Failed to configure OpenSSL (exit ${_configure_result}):\n${_configure_output}\n${_configure_error}"
  )
endif()

execute_process(
  COMMAND ${_env} make "-j${OPENSSL_JOBS}"
  WORKING_DIRECTORY "${OPENSSL_WORK_DIR}"
  RESULT_VARIABLE _build_result
  OUTPUT_VARIABLE _build_output
  ERROR_VARIABLE _build_error)
if(NOT _build_result EQUAL 0)
  message(
    FATAL_ERROR
      "Failed to build OpenSSL (exit ${_build_result}):\n${_build_output}\n${_build_error}"
  )
endif()

execute_process(
  COMMAND ${_env} make install_sw ${OPENSSL_INSTALL_ARGS}
  WORKING_DIRECTORY "${OPENSSL_WORK_DIR}"
  RESULT_VARIABLE _install_result
  OUTPUT_VARIABLE _install_output
  ERROR_VARIABLE _install_error)
if(NOT _install_result EQUAL 0)
  message(
    FATAL_ERROR
      "Failed to install OpenSSL (exit ${_install_result}):\n${_install_output}\n${_install_error}"
  )
endif()

get_filename_component(_stamp_dir "${OPENSSL_CONFIG_STAMP}" DIRECTORY)
file(MAKE_DIRECTORY "${_stamp_dir}")
file(WRITE "${OPENSSL_CONFIG_STAMP}" "${OPENSSL_SIGNATURE}\n")
