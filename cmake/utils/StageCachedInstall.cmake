foreach(
  _required
  IN
  ITEMS
  INSTALL_BUILD
  INSTALL_PREFIX
  INPUT_ARCHIVE
  STAGED_ARCHIVE
  STAGED_HEADER)
  if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
    message(FATAL_ERROR "${_required} is required")
  endif()
endforeach()
file(MAKE_DIRECTORY "${INSTALL_PREFIX}")
file(LOCK "${INSTALL_PREFIX}/.stage.lock" GUARD PROCESS TIMEOUT 1200)
file(SHA256 "${INPUT_ARCHIVE}" _archive_hash)
file(SHA256 "${INSTALL_BUILD}/cmake_install.cmake" _install_hash)
string(SHA256 _identity "${_archive_hash}|${_install_hash}|${INSTALL_PREFIX}")
set(_stamp "${INSTALL_PREFIX}/.stage.sha256")
if(EXISTS "${_stamp}"
   AND EXISTS "${STAGED_ARCHIVE}" AND EXISTS "${STAGED_HEADER}")
  file(READ "${_stamp}" _previous)
  string(STRIP "${_previous}" _previous)
  if(_previous STREQUAL _identity)
    return()
  endif()
endif()
execute_process(
  COMMAND
    "${CMAKE_COMMAND}" --install "${INSTALL_BUILD}" --prefix "${INSTALL_PREFIX}"
  RESULT_VARIABLE _result)
if(NOT _result STREQUAL "0")
  message(FATAL_ERROR "Cached dependency staging failed: ${_result}")
endif()
file(WRITE "${_stamp}" "${_identity}\n")
