# Configure the reusable typed command-line option library.
include(FetchContent)

set(LIBFLAGS_BUILD_TESTS OFF
    CACHE BOOL "Disable standalone libflags tests in ascii-chat" FORCE)
set(LIBFLAGS_DEPS_CACHE_ROOT "${DEPENDENCY_CACHE_ROOT}"
    CACHE PATH "Shared dependency cache supplied by ascii-chat" FORCE)
set(_asciichat_libflags_platform_source
    "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/libplatform")
if(TARGET libplatform)
  get_target_property(_libplatform_imported libplatform IMPORTED)
endif()
if(_libplatform_imported AND TARGET libplatform::libplatform)
  get_target_property(_asciichat_platform_includes libplatform::libplatform
                      INTERFACE_INCLUDE_DIRECTORIES)
  if(_asciichat_platform_includes)
    foreach(_asciichat_platform_include IN LISTS _asciichat_platform_includes)
      if(EXISTS "${_asciichat_platform_include}/libplatform/mutex.h")
        get_filename_component(
          _asciichat_libflags_platform_source "${_asciichat_platform_include}"
          DIRECTORY)
        break()
      endif()
    endforeach()
  endif()
endif()
set(LIBFLAGS_LIBPLATFORM_SOURCE_DIR "${_asciichat_libflags_platform_source}"
    CACHE PATH "libplatform source shared with ascii-chat" FORCE)
# Do not pass the host libc include root into a musl target.  libflags adds
# these paths as private compile includes, so an explicit /usr/include would
# otherwise reintroduce glibc headers after -nostdinc.
get_target_property(_asciichat_libflags_pcre2_include_dirs pcre2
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
  if(BUILD_SHARED_LIBS)
    set(_libflags_pcre2_target pcre2-8-shared)
  else()
    set(_libflags_pcre2_target pcre2-8-static)
  endif()
  set(LIBFLAGS_PCRE2_TARGET "${_libflags_pcre2_target}"
      CACHE STRING "PCRE2 target shared with ascii-chat" FORCE)
  set(LIBFLAGS_PCRE2_LIBRARIES "${_libflags_pcre2_target}"
      CACHE STRING "PCRE2 target shared with ascii-chat" FORCE)
endif()
set(LIBFLAGS_PCRE2_LIBRARIES pcre2
    CACHE STRING "PCRE2 target shared with ascii-chat" FORCE)
get_target_property(_asciichat_libflags_yyjson_include_dirs yyjson
                    INTERFACE_INCLUDE_DIRECTORIES)
if(TARGET yyjson)
  get_target_property(_yyjson_imported yyjson IMPORTED)
endif()
if(NOT _asciichat_libflags_yyjson_include_dirs AND NOT _yyjson_imported)
  get_target_property(_yyjson_provider yyjson INTERFACE_LINK_LIBRARIES)
  if(TARGET "${_yyjson_provider}")
    get_target_property(_asciichat_libflags_yyjson_include_dirs
                        "${_yyjson_provider}" INTERFACE_INCLUDE_DIRECTORIES)
  endif()
  if(NOT _asciichat_libflags_yyjson_include_dirs)
    find_path(_asciichat_libflags_yyjson_system_include yyjson.h)
    set(_asciichat_libflags_yyjson_include_dirs
        "${_asciichat_libflags_yyjson_system_include}")
  endif()
endif()
if(NOT _asciichat_libflags_yyjson_include_dirs)
  set(_asciichat_libflags_yyjson_include_dirs
      "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/yyjson/src")
endif()
set(LIBFLAGS_YYJSON_INCLUDE_DIRS "${_asciichat_libflags_yyjson_include_dirs}"
    CACHE STRING "yyjson headers shared with ascii-chat" FORCE)
set(LIBFLAGS_YYJSON_LIBRARIES yyjson
    CACHE STRING "yyjson target shared with ascii-chat" FORCE)
set(LIBFLAGS_TOMLC17_SOURCE_DIR "${TOMLC17_SOURCE_DIR}"
    CACHE PATH "tomlc17 source shared with ascii-chat" FORCE)
include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedSource.cmake")
asciichat_cached_source_copy(
  _asciichat_cyaml_source "${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/cyaml" cyaml
)
set(LIBFLAGS_CYAML_SOURCE_DIR "${_asciichat_cyaml_source}"
    CACHE PATH "cyaml source shared with ascii-chat" FORCE)
if((WIN32 OR APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
   AND NOT EMSCRIPTEN AND NOT TARGET cyaml_static)
  include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")
  asciichat_cached_child_library(
    cyaml
    "${CMAKE_CURRENT_LIST_DIR}/cyaml"
    "${_asciichat_cyaml_source}"
    CYAML_SOURCE_DIR
    cyaml_static
    cyaml_static
    cyaml
    _asciichat_cyaml_binary)
  target_include_directories(
    cyaml_static
    INTERFACE "${_asciichat_cyaml_source}/src")
endif()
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
set(_asciichat_use_cached_libflags FALSE)
set(_asciichat_libflags_cache_platform FALSE)
if(WIN32)
  set(_asciichat_libflags_cache_platform TRUE)
elseif(APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(_asciichat_libflags_cache_platform TRUE)
endif()
if(
  _asciichat_libflags_cache_platform
  AND
  NOT
  EMSCRIPTEN
  AND
  _libplatform_imported
  AND
  TARGET
  utf8proc
  AND
  TARGET
  yyjson
  AND
  TARGET
  cyaml_static)
  get_target_property(_libflags_platform_type libplatform TYPE)
  if(_libflags_platform_type STREQUAL "STATIC_LIBRARY")
    set(LIBFLAGS_PLATFORM_STATIC ON)
  else()
    set(LIBFLAGS_PLATFORM_STATIC OFF)
  endif()
  if(WIN32 AND _libflags_platform_type STREQUAL "SHARED_LIBRARY")
    get_target_property(LIBFLAGS_PLATFORM_LIBRARY libplatform IMPORTED_IMPLIB)
  else()
    get_target_property(LIBFLAGS_PLATFORM_LIBRARY libplatform IMPORTED_LOCATION)
  endif()
  get_target_property(LIBFLAGS_UTF8PROC_LIBRARY utf8proc IMPORTED_LOCATION)
  if(_yyjson_imported)
    get_target_property(_libflags_yyjson_type yyjson TYPE)
    if(WIN32 AND _libflags_yyjson_type STREQUAL "SHARED_LIBRARY")
      get_target_property(LIBFLAGS_YYJSON_LIBRARY yyjson IMPORTED_IMPLIB)
    else()
      get_target_property(LIBFLAGS_YYJSON_LIBRARY yyjson IMPORTED_LOCATION)
    endif()
  else()
    get_target_property(LIBFLAGS_YYJSON_LIBRARY yyjson INTERFACE_LINK_LIBRARIES)
  endif()
  get_target_property(LIBFLAGS_CYAML_LIBRARY cyaml_static IMPORTED_LOCATION)
  get_target_property(LIBFLAGS_PCRE2_LIBRARY pcre2 INTERFACE_LINK_LIBRARIES)
  foreach(_provider IN ITEMS LIBFLAGS_PCRE2_LIBRARY LIBFLAGS_YYJSON_LIBRARY)
    if(TARGET "${${_provider}}")
      get_target_property(
        _provider_location "${${_provider}}" IMPORTED_LOCATION)
      if(NOT _provider_location OR _provider_location MATCHES "-NOTFOUND$")
        get_target_property(_provider_configs "${${_provider}}"
                            IMPORTED_CONFIGURATIONS)
        if(CMAKE_BUILD_TYPE)
          string(TOUPPER "${CMAKE_BUILD_TYPE}" _provider_build_config)
          list(PREPEND _provider_configs "${_provider_build_config}")
        endif()
        foreach(_provider_config IN LISTS _provider_configs)
          get_target_property(_provider_location "${${_provider}}"
                              "IMPORTED_LOCATION_${_provider_config}")
          if(_provider_location AND NOT _provider_location MATCHES "-NOTFOUND$")
            break()
          endif()
        endforeach()
      endif()
      if(NOT _provider_location OR _provider_location MATCHES "-NOTFOUND$")
        get_target_property(_provider_location "${${_provider}}"
                            INTERFACE_LINK_LIBRARIES)
      endif()
      if(_provider_location AND NOT _provider_location MATCHES "-NOTFOUND$")
        set(${_provider} "${_provider_location}")
      endif()
    endif()
    if(
      NOT
      IS_ABSOLUTE
      "${${_provider}}"
      AND
      NOT
      "${${_provider}}"
      MATCHES
      "[;$<>]"
      AND
      NOT
      TARGET
      "${${_provider}}")
      unset(_provider_library CACHE)
      find_library(_provider_library NAMES "${${_provider}}")
      if(_provider_library)
        set(${_provider} "${_provider_library}")
      endif()
    endif()
  endforeach()
  get_target_property(LIBPLATFORM_UTF8PROC_SOURCE_DIR utf8proc
                      INTERFACE_INCLUDE_DIRECTORIES)
  set(_asciichat_use_cached_libflags TRUE)
  foreach(
    _input
    IN
    ITEMS
    LIBFLAGS_PLATFORM_LIBRARY
    LIBFLAGS_UTF8PROC_LIBRARY
    LIBFLAGS_YYJSON_LIBRARY
    LIBFLAGS_CYAML_LIBRARY
    LIBFLAGS_PCRE2_LIBRARY
    LIBPLATFORM_UTF8PROC_SOURCE_DIR)
    if(NOT ${_input} OR NOT IS_ABSOLUTE "${${_input}}")
      set(_asciichat_use_cached_libflags FALSE)
    endif()
  endforeach()
  if(NOT BUILD_SHARED_LIBS)
    if(TARGET tomlc17)
      get_target_property(_tomlc17_type tomlc17 TYPE)
    else()
      set(_tomlc17_type "")
    endif()
    if(NOT _tomlc17_type STREQUAL "STATIC_LIBRARY")
      set(_asciichat_use_cached_libflags FALSE)
    endif()
  endif()
endif()
set(NDEBUG OFF)
if(TARGET project-options)
  get_target_property(_libflags_definitions project-options
                      INTERFACE_COMPILE_DEFINITIONS)
  if("NDEBUG" IN_LIST _libflags_definitions)
    set(NDEBUG ON)
  endif()
  unset(_libflags_definitions)
endif()
if(_asciichat_use_cached_libflags)
  message(STATUS "Using cached libflags build")
  set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
  asciichat_cached_child_library(
    libflags
    "${CMAKE_CURRENT_LIST_DIR}/libflags"
    "${_ascii_chat_libflags_source}"
    LIBFLAGS_SOURCE_DIR
    libflags
    libflags
    flags
    _libflags_binary)
  unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
  add_dependencies(libflags-build libplatform-build utf8proc-build cyaml-build)
  if(TARGET yyjson-build)
    add_dependencies(libflags-build yyjson-build)
  endif()
  if(TARGET pcre2-build)
    add_dependencies(libflags-build pcre2-build)
  endif()
  if(NOT BUILD_SHARED_LIBS)
    add_dependencies(libflags-build tomlc17-build)
    target_compile_definitions(libflags INTERFACE FLAGS_STATIC)
    target_link_libraries(libflags INTERFACE tomlc17 cyaml_static)
  endif()
  target_include_directories(
    libflags
    INTERFACE
      "${_ascii_chat_libflags_source}/include"
      "${_asciichat_libflags_platform_source}/include"
      "${TOMLC17_SOURCE_DIR}/src")
  # Keep workspace libflags headers ahead of -isystem /usr/local/include so
  # an older installed Homebrew SDK cannot shadow them.
  set_target_properties(libflags PROPERTIES SYSTEM FALSE)
  target_compile_definitions(
    libflags
    INTERFACE LIBFLAGS_HAS_PCRE2=1 PCRE2_STATIC=1 LIBFLAGS_HAS_YYJSON=1)
  target_link_libraries(
    libflags
    INTERFACE libplatform::libplatform utf8proc pcre2 yyjson)
  if(WIN32)
    target_link_libraries(libflags INTERFACE ws2_32)
  elseif(UNIX)
    target_link_libraries(libflags INTERFACE m)
  endif()
  set(ASCIICHAT_LIBFLAGS_TARGET libflags
      CACHE INTERNAL "libflags target selected by ascii-chat" FORCE)
  if(WIN32 AND BUILD_SHARED_LIBS)
    install(FILES "$<TARGET_FILE:libflags>" DESTINATION bin COMPONENT Runtime)
    install(
      FILES "$<TARGET_LINKER_FILE:libflags>"
      DESTINATION lib
      COMPONENT Development)
  elseif(BUILD_SHARED_LIBS)
    install(FILES "$<TARGET_FILE:libflags>" DESTINATION lib COMPONENT Runtime)
  else()
    install(
      FILES "$<TARGET_FILE:libflags>"
      DESTINATION lib
      COMPONENT Development)
    install(
      FILES "$<TARGET_FILE:tomlc17>" "$<TARGET_FILE:cyaml_static>"
      DESTINATION lib
      COMPONENT Development)
  endif()
  install(
    DIRECTORY "${_ascii_chat_libflags_source}/include/"
    DESTINATION include
    COMPONENT Development)
else()
  dependency_cache_declare(libflags SOURCE_DIR "${_ascii_chat_libflags_source}")
  dependency_cache_makeavailable(libflags)
endif()
if(NOT _asciichat_use_cached_libflags AND NDEBUG)
  if(TARGET libflags)
    target_compile_definitions(libflags PRIVATE NDEBUG)
  endif()
endif()
if(NOT _asciichat_use_cached_libflags AND TARGET libflags::libflags)
  set(ASCIICHAT_LIBFLAGS_TARGET libflags::libflags
      CACHE INTERNAL "libflags target selected by ascii-chat" FORCE)
elseif(NOT _asciichat_use_cached_libflags AND TARGET libflags::flags)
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
unset(NDEBUG)
