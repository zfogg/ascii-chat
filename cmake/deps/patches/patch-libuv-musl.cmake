if(NOT LIBUV_SOURCE_DIR)
  message(FATAL_ERROR "LIBUV_SOURCE_DIR is required")
endif()

# libuv's installed-target selector otherwise follows the parent's unrelated
# BUILD_SHARED_LIBS setting instead of the provider's LIBUV_BUILD_SHARED.
set(_file "${LIBUV_SOURCE_DIR}/CMakeLists.txt")
file(READ "${_file}" _original)
string(REPLACE "if(BUILD_SHARED_LIBS)\n  set(LIB_SELECTED uv)"
       "if(LIBUV_BUILD_SHARED)\n  set(LIB_SELECTED uv)" _patched "${_original}")
if(NOT _patched STREQUAL _original)
  file(WRITE "${_file}" "${_patched}")
endif()

# musl lacks the glibc thread-name APIs selected by these upstream branches.
set(_file "${LIBUV_SOURCE_DIR}/src/unix/thread.c")
file(READ "${_file}" _original)
set(_patched "${_original}")
string(
  FIND "${_original}"
  "#elif defined(__linux__) && !defined(__GLIBC__)\nint uv__thread_setname"
  _already_patched)
if(_already_patched EQUAL -1)
  string(
    REPLACE
    "#else\nint uv__thread_setname(const char* name) {\n  char namebuf[UV_PTHREAD_MAX_NAMELEN_NP];"
    "#elif defined(__linux__) && !defined(__GLIBC__)\nint uv__thread_setname(const char* name) {\n  return UV_ENOSYS;\n}\n#else\nint uv__thread_setname(const char* name) {\n  char namebuf[UV_PTHREAD_MAX_NAMELEN_NP];"
    _patched "${_patched}")
endif()
string(
  REPLACE
  "#if (defined(__ANDROID_API__) && __ANDROID_API__ < 26) || \\\n    defined(_AIX) || \\\n    defined(__MVS__) || \\\n    defined(__PASE__)"
  "#if defined(__linux__) && !defined(__GLIBC__) || \\\n    (defined(__ANDROID_API__) && __ANDROID_API__ < 26) || \\\n    defined(_AIX) || \\\n    defined(__MVS__) || \\\n    defined(__PASE__)"
  _patched "${_patched}")
if(NOT _patched STREQUAL _original)
  file(WRITE "${_file}" "${_patched}")
endif()
