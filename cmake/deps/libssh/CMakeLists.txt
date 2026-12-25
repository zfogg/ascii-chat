cmake_minimum_required(VERSION 3.30)
project(cached_libssh LANGUAGES C)

if(NOT DEFINED LIBSSH_SOURCE_DIR OR NOT EXISTS "${LIBSSH_SOURCE_DIR}")
  message(FATAL_ERROR "LIBSSH_SOURCE_DIR must point to extracted libssh source")
endif()

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(WITH_GSSAPI OFF CACHE BOOL "" FORCE)
set(WITH_ZLIB OFF CACHE BOOL "" FORCE)
set(WITH_SFTP OFF CACHE BOOL "" FORCE)
set(WITH_SERVER OFF CACHE BOOL "" FORCE)
set(WITH_PCAP OFF CACHE BOOL "" FORCE)
set(WITH_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WITH_NACL OFF CACHE BOOL "" FORCE)
set(WITH_GCRYPT OFF CACHE BOOL "" FORCE)
set(WITH_MBEDTLS OFF CACHE BOOL "" FORCE)
set(WITH_EXEC OFF CACHE BOOL "" FORCE)
set(WITH_SYMBOL_VERSIONING OFF CACHE BOOL "" FORCE)
set(WITH_PKCS11_URI OFF CACHE BOOL "" FORCE)
set(WITH_PKCS11_PROVIDER OFF CACHE BOOL "" FORCE)
set(UNIT_TESTING OFF CACHE BOOL "" FORCE)
set(CLIENT_TESTING OFF CACHE BOOL "" FORCE)
set(SERVER_TESTING OFF CACHE BOOL "" FORCE)
set(GSSAPI_TESTING OFF CACHE BOOL "" FORCE)
set(WITH_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(PICKY_DEVELOPER OFF CACHE BOOL "" FORCE)

find_package(OpenSSL REQUIRED)

add_subdirectory(
  "${LIBSSH_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/libssh-build"
  EXCLUDE_FROM_ALL)

set_target_properties(
  ssh
  PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib" LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    ssh
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "RUNTIME_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/bin")
endforeach()

# Stage public headers alongside generated libssh_version.h so the parent only
# needs one clean include directory.
set(_interface_dir "${CMAKE_BINARY_DIR}/interface/libssh")
file(MAKE_DIRECTORY "${_interface_dir}")
file(
  COPY "${LIBSSH_SOURCE_DIR}/include/libssh/" DESTINATION "${_interface_dir}")
if(EXISTS "${CMAKE_BINARY_DIR}/libssh-build/include/libssh/libssh_version.h")
  file(COPY "${CMAKE_BINARY_DIR}/libssh-build/include/libssh/libssh_version.h"
       DESTINATION "${_interface_dir}")
endif()
