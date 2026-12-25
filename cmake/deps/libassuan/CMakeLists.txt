cmake_minimum_required(VERSION 3.30)
project(cached_libassuan LANGUAGES C)

if(NOT LIBASSUAN_SOURCE_DIR)
  message(FATAL_ERROR "LIBASSUAN_SOURCE_DIR is required")
endif()
if(NOT LIBGPG_ERROR_INCLUDE_DIR)
  message(FATAL_ERROR "LIBGPG_ERROR_INCLUDE_DIR is required")
endif()

set(_src "${LIBASSUAN_SOURCE_DIR}/src")
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${_gen}")

# Generate config.h for native Windows (Clang/MSVC ABI, x64 & ARM64).
file(
  WRITE "${_gen}/config.h"
  [=[
#pragma once
#define PACKAGE "libassuan"
#define PACKAGE_NAME "libassuan"
#define PACKAGE_TARNAME "libassuan"
#define PACKAGE_VERSION "3.0.2"
#define PACKAGE_STRING "libassuan 3.0.2"
#define PACKAGE_BUGREPORT "https://bugs.gnupg.org"
#define VERSION "3.0.2"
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
#define HAVE_WINSOCK2_H 1
#define HAVE_DOSISH_SYSTEM 1
#define HAVE_MEMRCHR 0
#define HAVE_STPCPY 0
#define HAVE_SETENV 0
#define HAVE_ISASCII 0
#define HAVE_SOCKLEN_T 1
#define SIZEOF_UNSIGNED_INT 4
#define SIZEOF_UNSIGNED_LONG 4
#ifdef _WIN64
#define SIZEOF_VOID_P 8
#else
#define SIZEOF_VOID_P 4
#endif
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
#ifndef _SSIZE_T_DEFINED
#define _SSIZE_T_DEFINED
typedef ptrdiff_t ssize_t;
#endif
#ifndef _PID_T_
#define _PID_T_
typedef int pid_t;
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
#ifndef HAVE_STPCPY
char *stpcpy (char *a, const char *b);
#endif
#ifndef HAVE_MEMRCHR
void *memrchr (const void *block, int c, size_t size);
#endif
#ifndef HAVE_SETENV
int setenv (const char *name, const char *value, int replace);
#endif
]=])

# Generate assuan.h
execute_process(
  COMMAND
    "${CMAKE_COMMAND}"
    "-DSRC_DIR=${_src}"
    "-DOUT_DIR=${_gen}"
    "-DPKG_VERSION=3.0.2"
    "-DPKG_VER_NUM=0x030002"
    -P
    "${CMAKE_CURRENT_LIST_DIR}/GenerateAssuanHeader.cmake"
  COMMAND_ERROR_IS_FATAL ANY)

set(_sources
    "${_src}/assuan.c"
    "${_src}/context.c"
    "${_src}/system.c"
    "${_src}/debug.c"
    "${_src}/conversion.c"
    "${_src}/sysutils.c"
    "${_src}/client.c"
    "${_src}/server.c"
    "${_src}/assuan-error.c"
    "${_src}/assuan-buffer.c"
    "${_src}/assuan-handler.c"
    "${_src}/assuan-inquire.c"
    "${_src}/assuan-listen.c"
    "${_src}/assuan-pipe-server.c"
    "${_src}/assuan-socket-server.c"
    "${_src}/assuan-pipe-connect.c"
    "${_src}/assuan-socket-connect.c"
    "${_src}/assuan-uds.c"
    "${_src}/assuan-logging.c"
    "${_src}/assuan-socket.c"
    "${_src}/system-w32.c"
    "${_src}/assuan-io.c"
    "${_src}/stpcpy.c"
    "${_src}/memrchr.c"
    "${_src}/setenv.c"
    "${_src}/isascii.c")

add_library(assuan STATIC ${_sources})
target_compile_definitions(
  assuan
  PRIVATE HAVE_CONFIG_H=1 _WIN32_WINNT=0x0601 WIN32_LEAN_AND_MEAN)
target_include_directories(
  assuan
  PUBLIC "${_gen}"
  PRIVATE "${_src}" "${LIBGPG_ERROR_INCLUDE_DIR}")
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(assuan PRIVATE -w)
elseif(MSVC)
  target_compile_options(assuan PRIVATE /w)
endif()
target_link_libraries(assuan PUBLIC ws2_32)

set_target_properties(
  assuan
  PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    assuan
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()

file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/interface")
configure_file("${_gen}/assuan.h" "${CMAKE_BINARY_DIR}/interface/assuan.h" COPYONLY)
