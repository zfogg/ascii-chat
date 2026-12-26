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
#define BUILD_COMMITID "0"
#define BUILD_TIMESTAMP "2025-01-01T00:00+0000"
#define GPGRT_HAVE_MACRO_FUNCTION 1
#define LOCALEDIR ""
#define USE_WINDOWS_THREADS 1
#define ENABLE_NLS 1
#define _ESTREAM_PRINTF_REALLOC _gpgrt_realloc
#define _ESTREAM_PRINTF_EXTRA_INCLUDE "gpgrt-int.h"
#define GPG_ERR_ENABLE_GETTEXT_MACROS 1
#define GPGRT_ENABLE_ES_MACROS 1
#define GPGRT_ENABLE_LOG_MACROS 1
#define GPGRT_ENABLE_ARGPARSE_MACROS 1
#define GPGRT_STD_COPYRIGHT_LINE "Copyright (C) 2025 g10 Code GmbH"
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
#ifndef S_IRUSR
#define S_IRUSR _S_IREAD
#endif
#ifndef S_IWUSR
#define S_IWUSR _S_IWRITE
#endif
#ifndef S_IXUSR
#define S_IXUSR _S_IEXEC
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

# Parse a tab-separated GnuPG table (err-sources.h.in, err-codes.h.in,
# errnos.in).
function(_gpgrt_parse_table filepath out_nums out_syms out_descs)
  file(STRINGS "${filepath}" _lines)
  set(_nums)
  set(_syms)
  set(_descs)
  foreach(_line IN LISTS _lines)
    if(_line MATCHES "^[ \t]*$" OR _line MATCHES "^#")
      continue()
    endif()
    if(_line MATCHES "^([0-9]+)[ \t]+([A-Za-z0-9_]+)([ \t]+(.*))?$")
      list(APPEND _nums "${CMAKE_MATCH_1}")
      list(APPEND _syms "${CMAKE_MATCH_2}")
      set(_desc "${CMAKE_MATCH_4}")
      string(STRIP "${_desc}" _desc)
      list(APPEND _descs "${_desc}")
    endif()
  endforeach()
  set(${out_nums} "${_nums}" PARENT_SCOPE)
  set(${out_syms} "${_syms}" PARENT_SCOPE)
  set(${out_descs} "${_descs}" PARENT_SCOPE)
endfunction()

function(_gpgrt_read_strip_double_hash filepath out_var)
  file(READ "${filepath}" _raw)
  string(REPLACE "\r\n" "\n" _raw "${_raw}")
  string(REPLACE "\\" "__ASCIICHAT_BSLASH__" _raw "${_raw}")
  string(REPLACE ";" "__ASCIICHAT_SEMI__" _raw "${_raw}")
  string(REPLACE "\n" ";" _raw_lines "${_raw}")
  set(_res "")
  foreach(_l IN LISTS _raw_lines)
    if(_l MATCHES "^##EOF##")
      break()
    endif()
    if(_l MATCHES "^##")
      continue()
    endif()
    string(APPEND _res "${_l}\n")
  endforeach()
  string(REPLACE "__ASCIICHAT_SEMI__" ";" _res "${_res}")
  string(REPLACE "__ASCIICHAT_BSLASH__" "\\" _res "${_res}")
  set(${out_var} "${_res}" PARENT_SCOPE)
endfunction()

_gpgrt_parse_table("${_src}/err-sources.h.in" _src_nums _src_syms _src_descs)
_gpgrt_parse_table("${_src}/err-codes.h.in" _code_nums _code_syms _code_descs)
_gpgrt_parse_table("${_src}/errnos.in" _errno_nums _errno_syms _errno_descs)

# 1. code-to-errno.h
set(_c2e "/* Generated from errnos.in */\n#include <errno.h>\n\n")
string(APPEND _c2e "static const int err_code_to_errno[] = {\n")
list(LENGTH _errno_nums _errno_count)
set(_next_idx 0)
math(EXPR _errno_last "${_errno_count} - 1")
foreach(_i RANGE 0 ${_errno_last})
  list(GET _errno_nums ${_i} _num)
  list(GET _errno_syms ${_i} _sym)
  while(_next_idx LESS _num)
    string(APPEND _c2e "  0,\n")
    math(EXPR _next_idx "${_next_idx} + 1")
  endwhile()
  string(APPEND _c2e "#ifdef ${_sym}\n  ${_sym},\n#else\n  0,\n#endif\n")
  math(EXPR _next_idx "${_num} + 1")
endforeach()
string(APPEND _c2e "};\n")
file(WRITE "${_gen}/code-to-errno.h" "${_c2e}")

# 2. code-from-errno.h
set(_cfe "/* Generated from errnos.in */\n#include \"code-to-errno.h\"\n\n")
string(APPEND _cfe "static const gpg_err_code_t err_code_from_index[] = {\n")
math(EXPR _max_idx "${_next_idx} - 1")
foreach(_i RANGE 0 ${_max_idx})
  string(APPEND _cfe "  (gpg_err_code_t)${_i},\n")
endforeach()
string(APPEND _cfe "};\n\n")
string(APPEND _cfe "static int\nerrno_to_idx (int err)\n{\n")
string(APPEND _cfe "  size_t i;\n")
string(APPEND _cfe "  if (!err)\n    return -1;\n")
string(
  APPEND _cfe
  "  for (i = 0; i < sizeof (err_code_to_errno) / sizeof (err_code_to_errno[0]); i++)\n"
)
string(APPEND _cfe
       "    if (err_code_to_errno[i] == err)\n      return (int)i;\n")
string(APPEND _cfe "  return -1;\n")
string(APPEND _cfe "}\n")
file(WRITE "${_gen}/code-from-errno.h" "${_cfe}")

# 3. gpg-error.h and gpgrt.h
set(_inc_sources "")
list(LENGTH _src_nums _src_count)
math(EXPR _src_last "${_src_count} - 1")
foreach(_i RANGE 0 ${_src_last})
  list(GET _src_nums ${_i} _num)
  list(GET _src_syms ${_i} _sym)
  string(APPEND _inc_sources "    ${_sym} = ${_num},\n")
endforeach()

set(_inc_codes "")
list(LENGTH _code_nums _code_count)
math(EXPR _code_last "${_code_count} - 1")
foreach(_i RANGE 0 ${_code_last})
  list(GET _code_nums ${_i} _num)
  list(GET _code_syms ${_i} _sym)
  string(APPEND _inc_codes "    ${_sym} = ${_num},\n")
endforeach()

set(_inc_errnos "")
foreach(_i RANGE 0 ${_errno_last})
  list(GET _errno_nums ${_i} _num)
  list(GET _errno_syms ${_i} _sym)
  string(APPEND _inc_errnos
         "    GPG_ERR_${_sym} = GPG_ERR_SYSTEM_ERROR | ${_num},\n")
endforeach()

_gpgrt_read_strip_double_hash("${_src}/w32-add.h" _inc_os_add)
_gpgrt_read_strip_double_hash("${_src}/syscfg/lock-obj-pub.mingw32.h"
                              _inc_lock_obj)

file(READ "${_src}/gpg-error.h.in" _hdr_raw)
string(REPLACE "\r\n" "\n" _hdr_raw "${_hdr_raw}")
string(REPLACE "@configure_input@" "gpg-error.h (generated by CMake)" _hdr_raw
       "${_hdr_raw}")
string(REPLACE "@version@" "\"1.55\"" _hdr_raw "${_hdr_raw}")
string(REPLACE "@version-number@" "0x013700" _hdr_raw "${_hdr_raw}")
string(REPLACE "@PACKAGE_VERSION@" "1.55" _hdr_raw "${_hdr_raw}")
string(REPLACE "@VERSION_NUMBER@" "0x013700" _hdr_raw "${_hdr_raw}")
string(REPLACE "@SOCKET_t@" "uintptr_t" _hdr_raw "${_hdr_raw}")
string(REPLACE "@include:err-sources@" "${_inc_sources}" _hdr_raw "${_hdr_raw}")
string(REPLACE "@include:err-codes@" "${_inc_codes}" _hdr_raw "${_hdr_raw}")
string(REPLACE "@include:errnos@" "${_inc_errnos}" _hdr_raw "${_hdr_raw}")
string(
  REPLACE "@define:gpgrt_ssize_t@"
  "#include <stddef.h>\n#include <stdint.h>\ntypedef ptrdiff_t gpgrt_ssize_t;"
  _hdr_raw "${_hdr_raw}")
string(REPLACE "@define:gpgrt_off_t@" "typedef int64_t gpgrt_off_t;" _hdr_raw
       "${_hdr_raw}")
string(REPLACE "@include:os-add@" "${_inc_os_add}" _hdr_raw "${_hdr_raw}")
string(REPLACE "@include:lock-obj@" "${_inc_lock_obj}" _hdr_raw "${_hdr_raw}")
string(REPLACE "@api_ssize_t@" "gpgrt_ssize_t" _hdr_raw "${_hdr_raw}")
string(
  REPLACE "@define:spawn_actions_functions@"
  "void gpgrt_spawn_actions_set_inherit_handles (gpgrt_spawn_actions_t act, void **handles);\nvoid gpgrt_spawn_actions_set_inherit_fds (gpgrt_spawn_actions_t act, int *fds);"
  _hdr_raw "${_hdr_raw}")
string(
  REPLACE "#if _GPG_ERR_GCC_VERSION >= 20500"
  "#if _GPG_ERR_GCC_VERSION >= 20500 || defined(_MSC_VER) || defined(__clang__)"
  _hdr_raw "${_hdr_raw}")

file(WRITE "${_gen}/gpg-error.h" "${_hdr_raw}")
file(WRITE "${_gen}/gpgrt.h" "${_hdr_raw}")

# Provide minimal POSIX header shims for Windows builds
file(WRITE "${_gen}/unistd.h"
     "#pragma once\n#include <io.h>\n#include <process.h>\n"
)
file(MAKE_DIRECTORY "${_gen}/sys")
file(WRITE "${_gen}/sys/file.h" "#pragma once\n")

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
  PRIVATE HAVE_CONFIG_H=1 _WIN32_WINNT=0x0601 WIN32_LEAN_AND_MEAN)
target_include_directories(gpg-error PUBLIC "${_gen}" PRIVATE "${_src}")
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(gpg-error PRIVATE -w)
elseif(MSVC)
  target_compile_options(gpg-error PRIVATE /w)
endif()
target_link_libraries(gpg-error PUBLIC ws2_32 advapi32)

set_target_properties(
  gpg-error
  PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib" LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    gpg-error
    PROPERTIES
      "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib"
      "LIBRARY_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()

file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/interface")
configure_file(
  "${_gen}/gpg-error.h" "${CMAKE_BINARY_DIR}/interface/gpg-error.h"
  COPYONLY)
configure_file(
  "${_gen}/gpgrt.h" "${CMAKE_BINARY_DIR}/interface/gpgrt.h"
  COPYONLY)
