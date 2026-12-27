cmake_minimum_required(VERSION 3.20)

foreach(
  _required
  IN
  ITEMS
  OPENSSL_SOURCE_DIR
  OPENSSL_WORK_DIR
  OPENSSL_LOCK_FILE
  OPENSSL_TARGET
  OPENSSL_PREFIX
  OPENSSL_CC
  OPENSSL_CFLAGS
  OPENSSL_JOBS
  OPENSSL_CONFIG_STAMP
  OPENSSL_SIGNATURE)
  if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
    message(FATAL_ERROR "${_required} is required to build OpenSSL for musl")
  endif()
endforeach()

file(LOCK "${OPENSSL_LOCK_FILE}" GUARD PROCESS TIMEOUT 1200)
file(MAKE_DIRECTORY "${OPENSSL_WORK_DIR}")
if(
  EXISTS
  "${OPENSSL_CONFIG_STAMP}"
  AND
  EXISTS
  "${OPENSSL_PREFIX}/lib/libssl.a"
  AND
  EXISTS
  "${OPENSSL_PREFIX}/lib/libcrypto.a")
  file(READ "${OPENSSL_CONFIG_STAMP}" _cached_signature)
  string(STRIP "${_cached_signature}" _cached_signature)
  if(_cached_signature STREQUAL OPENSSL_SIGNATURE)
    return()
  endif()
endif()

set(_openssl_env
    ${CMAKE_COMMAND}
    -E
    env
    "CC=${OPENSSL_CC}"
    "CFLAGS=${OPENSSL_CFLAGS}")
if(OPENSSL_LDFLAGS)
  list(APPEND _openssl_env "LDFLAGS=${OPENSSL_LDFLAGS}")
endif()
if(OPENSSL_AR)
  list(APPEND _openssl_env "AR=${OPENSSL_AR}")
endif()
if(OPENSSL_RANLIB)
  list(APPEND _openssl_env "RANLIB=${OPENSSL_RANLIB}")
endif()

execute_process(
  COMMAND
    ${_openssl_env}
    "${OPENSSL_SOURCE_DIR}/Configure"
    "${OPENSSL_TARGET}"
    "--prefix=${OPENSSL_PREFIX}"
    --libdir=lib
    no-shared
    no-module
    no-apps
    enable-quic
    no-zlib
    no-async
    no-tests
    no-ui-console
    -fPIC
  WORKING_DIRECTORY "${OPENSSL_WORK_DIR}"
  RESULT_VARIABLE _configure_result
  OUTPUT_VARIABLE _configure_output
  ERROR_VARIABLE _configure_error)
if(NOT _configure_result EQUAL 0)
  message(
    FATAL_ERROR
      "Failed to configure OpenSSL:\n${_configure_output}\n${_configure_error}")
endif()

execute_process(
  COMMAND ${CMAKE_COMMAND} -E env make -j${OPENSSL_JOBS}
  WORKING_DIRECTORY "${OPENSSL_WORK_DIR}"
  RESULT_VARIABLE _build_result
  OUTPUT_VARIABLE _build_output
  ERROR_VARIABLE _build_error)
if(NOT _build_result EQUAL 0)
  message(
    FATAL_ERROR "Failed to build OpenSSL:\n${_build_output}\n${_build_error}")
endif()

execute_process(
  COMMAND make install_sw
  WORKING_DIRECTORY "${OPENSSL_WORK_DIR}"
  RESULT_VARIABLE _install_result
  OUTPUT_VARIABLE _install_output
  ERROR_VARIABLE _install_error)
if(NOT _install_result EQUAL 0)
  message(
    FATAL_ERROR
      "Failed to install OpenSSL:\n${_install_output}\n${_install_error}")
endif()

file(WRITE "${OPENSSL_CONFIG_STAMP}" "${OPENSSL_SIGNATURE}\n")
