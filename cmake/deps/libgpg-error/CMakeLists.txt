cmake_minimum_required(VERSION 3.30)
project(cached_libgpg_error LANGUAGES C)

if(NOT LIBGPG_ERROR_SOURCE_DIR)
  message(FATAL_ERROR "LIBGPG_ERROR_SOURCE_DIR is required")
endif()

set(_src "${LIBGPG_ERROR_SOURCE_DIR}/src")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${_gen}")

# Generate config.h for native Windows (Clang/MSVC ABI, x64 & ARM64).
file(
  WRITE "${_gen}/config.h"
  [=[
#pragma once
#define PACKAGE "libgpg-error"
#define PACKAGE_NAME "libgpg-error"
#define PACKAGE_TARNAME "libgpg-error"
#define PACKAGE_VERSION "1.55"
#define PACKAGE_STRING "libgpg-error 1.55"
#define PACKAGE_BUGREPORT "https://bugs.gnupg.org"
#define VERSION "1.55"
#define HAVE_W32_SYSTEM 1
#ifdef _WIN64
#define HAVE_W64_SYSTEM 1
#endif
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_LOCALE_H 1
#define HAVE_STRERROR 1
#define HAVE_WINSOCK2_H 1
#define HAVE_LONG_LONG_INT 1
#define HAVE_UNSIGNED_LONG_LONG_INT 1
#define SIZEOF_INT 4
#define SIZEOF_LONG 4
#define SIZEOF_LONG_LONG 8
#ifdef _WIN64
#define SIZEOF_VOID_P 8
#else
#define SIZEOF_VOID_P 4
#endif
#define SIZEOF_TIME_T 8
#define LOCALEDIR ""
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS 1
#endif
#ifndef _CRT_NONSTDC_NO_DEPRECATE
#define _CRT_NONSTDC_NO_DEPRECATE 1
#endif
#include <stddef.h>
#include <stdint.h>
#include <io.h>
#include <process.h>
#include <direct.h>
#ifndef _SSIZE_T_DEFINED
#define _SSIZE_T_DEFINED
typedef ptrdiff_t ssize_t;
#endif
#ifndef _PID_T_
#define _PID_T_
typedef int pid_t;
#endif
#ifndef _MODE_T_
#define _MODE_T_
typedef int mode_t;
#endif
#ifndef strcasecmp
#define strcasecmp _stricmp
#endif
#ifndef strncasecmp
#define strncasecmp _strnicmp
#endif
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#ifndef S_ISREG
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#endif
#ifndef R_OK
#define R_OK 4
#endif
#ifndef W_OK
#define W_OK 2
#endif
#ifndef F_OK
#define F_OK 0
#endif
]=])

# Generate gpg-error.h, gpgrt.h, code-to-errno.h, code-from-errno.h
execute_process(
  COMMAND
    "${CMAKE_COMMAND}"
    "-DSRC_DIR=${_src}"
    "-DOUT_DIR=${_gen}"
    "-DPKG_VERSION=1.55"
    "-DPKG_VER_NUM=0x013700"
    -P
    "${CMAKE_CURRENT_LIST_DIR}/GenerateHeaders.cmake"
  COMMAND_ERROR_IS_FATAL ANY)

# Provide minimal POSIX header shims if any Windows source includes <unistd.h>
file(WRITE "${_gen}/unistd.h" "#pragma once\n#include <io.h>\n#include <process.h>\n")

set(_sources
    "${_src}/w32-gettext.c"
    "${_src}/w32-lock.c"
    "${_src}/w32-thread.c"
    "${_src}/w32-iconv.c"
    "${_src}/w32-estream.c"
    "${_src}/w32-reg.c"
    "${_src}/spawn-w32.c"
    "${_src}/init.c"
    "${_src}/version.c"
    "${_src}/estream.c"
    "${_src}/estream-printf.c"
    "${_src}/strsource.c"
    "${_src}/strerror.c"
    "${_src}/code-to-errno.c"
    "${_src}/code-from-errno.c"
    "${_src}/visibility.c"
    "${_src}/sysutils.c"
    "${_src}/stringutils.c"
    "${_src}/strlist.c"
    "${_src}/name-value.c"
    "${_src}/syscall-clamp.c"
    "${_src}/logging.c"
    "${_src}/b64dec.c"
    "${_src}/b64enc.c"
    "${_src}/argparse.c")

add_library(gpg-error STATIC ${_sources})
target_compile_definitions(
  gpg-error
  PRIVATE HAVE_CONFIG_H=1 DLL_EXPORT=0 _WIN32_WINNT=0x0601 WIN32_LEAN_AND_MEAN)
target_include_directories(
  gpg-error
  PUBLIC "${_gen}"
  PRIVATE "${_src}")
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(
    gpg-error
    PRIVATE -w)
elseif(MSVC)
  target_compile_options(gpg-error PRIVATE /w)
endif()
target_link_libraries(gpg-error PUBLIC ws2_32 advapi32)

set_target_properties(
  gpg-error
  PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    gpg-error
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()

# Stage public headers in interface/
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/interface")
configure_file("${_gen}/gpg-error.h" "${CMAKE_BINARY_DIR}/interface/gpg-error.h" COPYONLY)
configure_file("${_gen}/gpgrt.h" "${CMAKE_BINARY_DIR}/interface/gpgrt.h" COPYONLY)
