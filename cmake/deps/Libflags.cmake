# Configure the reusable typed command-line option library.
include(FetchContent)

set(LIBFLAGS_BUILD_TESTS OFF
    CACHE BOOL "Disable standalone libflags tests in ascii-chat" FORCE)
set(LIBFLAGS_DEPS_CACHE_ROOT "${DEPENDENCY_CACHE_ROOT}"
    CACHE PATH "Shared dependency cache supplied by ascii-chat" FORCE)
set(_asciichat_libflags_platform_source
    "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/libplatform")
if(WIN32 AND TARGET libplatform::libplatform)
  get_target_property(_asciichat_platform_includes libplatform::libplatform
                      INTERFACE_INCLUDE_DIRECTORIES)
  if(_asciichat_platform_includes)
    list(GET _asciichat_platform_includes 0 _asciichat_platform_include)
    get_filename_component(
      _asciichat_libflags_platform_source "${_asciichat_platform_include}"
      DIRECTORY)
  endif()
endif()
set(LIBFLAGS_LIBPLATFORM_SOURCE_DIR "${_asciichat_libflags_platform_source}"
    CACHE PATH "libplatform source shared with ascii-chat" FORCE)
# Do not pass the host libc include root into a musl target.  libflags adds
# these paths as private compile includes, so an explicit /usr/include would
# otherwise reintroduce glibc headers after -nostdinc.
get_target_property(_asciichat_libflags_pcre2_include_dirs asciichat-pcre2
                    INTERFACE_INCLUDE_DIRECTORIES)
if(_asciichat_libflags_pcre2_include_dirs STREQUAL
   "_asciichat_libflags_pcre2_include_dirs-NOTFOUND")
  set(_asciichat_libflags_pcre2_include_dirs)
endif()
if(USE_MUSL)
  list(FILTER _asciichat_libflags_pcre2_include_dirs EXCLUDE REGEX
       "^/usr/include(/|$)")
endif()
set(LIBFLAGS_PCRE2_INCLUDE_DIRS "${_asciichat_libflags_pcre2_include_dirs}"
    CACHE STRING "PCRE2 headers shared with ascii-chat" FORCE)
if(USE_MUSL)
  set(LIBFLAGS_PCRE2_TARGET pcre2-8-static
      CACHE STRING "PCRE2 target shared with ascii-chat" FORCE)
  set(LIBFLAGS_PCRE2_INCLUDE_DIRS
      "${DEPENDENCY_CACHE_BUILD_DIR}/pcre2/interface"
      CACHE STRING "PCRE2 headers shared with ascii-chat" FORCE)
  set(LIBFLAGS_PCRE2_LIBRARIES pcre2-8-static
      CACHE STRING "PCRE2 target shared with ascii-chat" FORCE)
endif()
set(LIBFLAGS_PCRE2_LIBRARIES asciichat-pcre2
    CACHE STRING "PCRE2 target shared with ascii-chat" FORCE)
get_target_property(_asciichat_libflags_yyjson_include_dirs asciichat-yyjson
                    INTERFACE_INCLUDE_DIRECTORIES)
if(NOT _asciichat_libflags_yyjson_include_dirs)
  set(_asciichat_libflags_yyjson_include_dirs
      "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/yyjson/src")
endif()
set(LIBFLAGS_YYJSON_INCLUDE_DIRS "${_asciichat_libflags_yyjson_include_dirs}"
    CACHE STRING "yyjson headers shared with ascii-chat" FORCE)
set(LIBFLAGS_YYJSON_LIBRARIES asciichat-yyjson
    CACHE STRING "yyjson target shared with ascii-chat" FORCE)
set(LIBFLAGS_TOMLC17_SOURCE_DIR "${TOMLC17_SOURCE_DIR}"
    CACHE PATH "tomlc17 source shared with ascii-chat" FORCE)
include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedSource.cmake")
asciichat_cached_source_copy(
  _asciichat_cyaml_source "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/cyaml" cyaml
)
set(LIBFLAGS_CYAML_SOURCE_DIR "${_asciichat_cyaml_source}"
    CACHE PATH "cyaml source shared with ascii-chat" FORCE)
# Reuse ascii-chat's already-configured utf8proc target. The libflags main
# branch supports this embedding point; do not create a second copy.
set(LIBFLAGS_UTF8PROC_TARGET utf8proc
    CACHE STRING "utf8proc target supplied by ascii-chat" FORCE)
set(LIBFLAGS_UTF8PROC_SOURCE_DIR ""
    CACHE
      PATH "Disable libflags' standalone utf8proc source when embedded" FORCE)
# libplatform is configured before libflags, so pass through its real utf8proc
# target instead of creating a second copy in the embedded dependency.
set(LIBPLATFORM_UTF8PROC_TARGET utf8proc
    CACHE STRING "utf8proc target supplied by ascii-chat" FORCE)
set(_asciichat_libflags_revision fe46f43b391e4c6bf77b16ea7c881bbefc542765
    CACHE INTERNAL "Pinned libflags revision" FORCE)
asciichat_cached_source_copy(
  _ascii_chat_libflags_source
  "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/libflags" libflags)
dependency_cache_declare(libflags SOURCE_DIR "${_ascii_chat_libflags_source}")
dependency_cache_makeavailable(libflags)
if(TARGET libflags::libflags)
  set(ASCIICHAT_LIBFLAGS_TARGET libflags::libflags
      CACHE INTERNAL "libflags target selected by ascii-chat" FORCE)
elseif(TARGET libflags::flags)
  set(ASCIICHAT_LIBFLAGS_TARGET libflags::flags
      CACHE INTERNAL "libflags target selected by ascii-chat" FORCE)
endif()

if(NOT ASCIICHAT_LIBFLAGS_TARGET)
  message(FATAL_ERROR "libflags was configured without a usable CMake target")
endif()

get_target_property(_asciichat_libflags_real_target ${ASCIICHAT_LIBFLAGS_TARGET}
                    ALIASED_TARGET)
if(NOT _asciichat_libflags_real_target)
  set(_asciichat_libflags_real_target ${ASCIICHAT_LIBFLAGS_TARGET})
endif()

if(USE_MUSL)
  # libflags needs libplatform at link time, but its public dependency edge
  # also propagates libplatform's host pkg-config include roots (notably
  # /usr/include) into this musl target. Keep those dependencies link-only.
  get_target_property(
    _libflags_interface_links ${_asciichat_libflags_real_target}
    INTERFACE_LINK_LIBRARIES)
  if(_libflags_interface_links)
    string(
      REPLACE "libplatform::libplatform" "$<LINK_ONLY:libplatform::libplatform>"
      _libflags_interface_links "${_libflags_interface_links}")
    string(REPLACE "libflags-tomlc17" "$<LINK_ONLY:libflags-tomlc17>"
           _libflags_interface_links "${_libflags_interface_links}")
    set_property(
      TARGET ${_asciichat_libflags_real_target}
      PROPERTY INTERFACE_LINK_LIBRARIES "${_libflags_interface_links}")
  endif()
endif()
set_target_properties(
  ${_asciichat_libflags_real_target}
  PROPERTIES POSITION_INDEPENDENT_CODE ON)
unset(_libflags_interface_links)
unset(_asciichat_libflags_real_target)
unset(_ascii_chat_libflags_source)
unset(_asciichat_cached_libflags_revision)
unset(_asciichat_cached_libflags_result)
unset(_asciichat_libflags_revision)
unset(_asciichat_libflags_pcre2_include_dirs)
unset(_asciichat_libflags_yyjson_include_dirs)
unset(_asciichat_cyaml_source)
unset(_asciichat_libflags_platform_source)
unset(_asciichat_platform_includes)
unset(_asciichat_platform_include)
