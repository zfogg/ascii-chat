# Configure the extracted libplatform dependency.
#
# Development builds use the shared library for fast iteration. Release-style
# builds use the static library unless the caller explicitly requests shared
# dependencies. musl is always static because its release toolchain is static.

# This file is included by both the top-level native project and the
# standalone src/web WASM project. CMAKE_SOURCE_DIR is src/web in the latter,
# so resolve paths from this file instead of assuming the caller is the repo
# root.
get_filename_component(
  _ascii_chat_repo_root "${CMAKE_CURRENT_LIST_DIR}/../.."
  ABSOLUTE)

include("${_ascii_chat_repo_root}/cmake/utils/CachedUtf8proc.cmake")
set(LIBPLATFORM_UTF8PROC_TARGET asciichat-utf8proc
    CACHE STRING "utf8proc target shared with ascii-chat" FORCE)

# Key cached copies by the checkout contents so headers and implementation
# always come from the same revision, including local edits.
set(_ascii_chat_libplatform_source
    "${_ascii_chat_repo_root}/deps/ascii-chat-deps/libplatform")
include("${_ascii_chat_repo_root}/cmake/utils/CachedSource.cmake")
asciichat_cached_source_copy(_ascii_chat_libplatform_source
                             "${_ascii_chat_libplatform_source}" libplatform)
set(_ascii_chat_libplatform_build "${DEPENDENCY_CACHE_BUILD_DIR}/libplatform")
if(NOT TARGET libplatform::libplatform)
  set(LIBPLATFORM_PRIVATE_LINK_LIBRARIES "")
  foreach(_platform_dependency IN ITEMS asciichat-libexecinfo
          asciichat-fontconfig)
    if(TARGET ${_platform_dependency})
      list(APPEND LIBPLATFORM_PRIVATE_LINK_LIBRARIES ${_platform_dependency})
    endif()
  endforeach()
  if(
    EMSCRIPTEN
    OR
    WIN32
    OR
    APPLE
    OR
    (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
      (NOT USE_MUSL OR (NOT BUILD_SHARED_LIBS AND NOT LIBPLATFORM_BUILD_SHARED)))
  )
    include("${_ascii_chat_repo_root}/cmake/utils/CachedChildLibrary.cmake")
    set(ASCIICHAT_CACHED_LIBRARY_SHARED OFF)
    set(LIBPLATFORM_UTF8PROC_ARCHIVE "")
    set(ASCIICHAT_LIBPLATFORM_DEBUG_MEMORY OFF)
    get_target_property(LIBPLATFORM_UTF8PROC_SOURCE_DIR asciichat-utf8proc
                        INTERFACE_INCLUDE_DIRECTORIES)
    if(USE_MUSL)
      set(LIBPLATFORM_CACHE_MUSL ON)
      set(LIBPLATFORM_MUSL_FONTCONFIG_INCLUDE "${FONTCONFIG_PREFIX}/include")
      set(LIBPLATFORM_MUSL_EXECINFO_INCLUDE "${LIBEXECINFO_INCLUDE_DIRS}")
      set(_libplatform_project
          "${_ascii_chat_repo_root}/cmake/deps/libplatform-musl")
      file(
        SHA256 "${_ascii_chat_repo_root}/cmake/deps/libplatform/CMakeLists.txt"
        LIBPLATFORM_INTEGRATION_ID)
    else()
      set(_libplatform_project "${_ascii_chat_repo_root}/cmake/deps/libplatform"
      )
    endif()
    if(NOT EMSCRIPTEN)
      if(DEFINED LIBPLATFORM_BUILD_SHARED)
        set(ASCIICHAT_CACHED_LIBRARY_SHARED "${LIBPLATFORM_BUILD_SHARED}")
      else()
        set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
      endif()
      get_target_property(LIBPLATFORM_UTF8PROC_ARCHIVE asciichat-utf8proc
                          IMPORTED_LOCATION)
      if(TARGET asciichat-project-options)
        get_target_property(_platform_definitions asciichat-project-options
                            INTERFACE_COMPILE_DEFINITIONS)
        if("DEBUG_MEMORY" IN_LIST _platform_definitions)
          set(ASCIICHAT_LIBPLATFORM_DEBUG_MEMORY ON)
        endif()
      endif()
    endif()
    asciichat_cached_child_library(
      libplatform
      "${_libplatform_project}"
      "${_ascii_chat_libplatform_source}"
      LIBPLATFORM_SOURCE_DIR
      libplatform
      asciichat-libplatform-cached
      platform
      _libplatform_child_binary)
    add_dependencies(asciichat-libplatform-build asciichat-utf8proc-build)
    if(USE_MUSL)
      foreach(_platform_child_dependency IN ITEMS asciichat-fontconfig-build
              asciichat-libexecinfo-build)
        if(TARGET ${_platform_child_dependency})
          add_dependencies(asciichat-libplatform-build
                           ${_platform_child_dependency})
        endif()
      endforeach()
    endif()
    target_include_directories(
      asciichat-libplatform-cached
      INTERFACE "${_ascii_chat_libplatform_source}/include")
    if(NOT ASCIICHAT_CACHED_LIBRARY_SHARED)
      target_compile_definitions(
        asciichat-libplatform-cached
        INTERFACE PLATFORM_STATIC)
    endif()
    target_link_libraries(
      asciichat-libplatform-cached
      INTERFACE asciichat-utf8proc)
    if(PLATFORM_IOS)
      target_link_libraries(
        asciichat-libplatform-cached
        INTERFACE "-framework Foundation")
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT EMSCRIPTEN)
      find_package(Threads REQUIRED)
      target_link_libraries(
        asciichat-libplatform-cached
        INTERFACE
          ${LIBPLATFORM_PRIVATE_LINK_LIBRARIES} Threads::Threads
          ${CMAKE_DL_LIBS})
      if(ASCIICHAT_CACHED_LIBRARY_SHARED)
        install(
          FILES "$<TARGET_FILE:asciichat-libplatform-cached>"
          DESTINATION lib
          COMPONENT Runtime)
      else()
        install(
          FILES "$<TARGET_FILE:asciichat-libplatform-cached>"
          DESTINATION lib
          COMPONENT Development)
      endif()
    endif()
    if(WIN32 AND NOT EMSCRIPTEN)
      target_link_libraries(
        asciichat-libplatform-cached
        INTERFACE ws2_32 dbghelp)
      if(NOT ASCIICHAT_CACHED_LIBRARY_SHARED)
        target_link_libraries(
          asciichat-libplatform-cached
          INTERFACE crypt32 advapi32)
      else()
        install(
          FILES "$<TARGET_FILE:asciichat-libplatform-cached>"
          DESTINATION bin
          COMPONENT Runtime)
      endif()
      if(MSVC)
        target_compile_options(
          asciichat-libplatform-cached
          INTERFACE "$<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>")
      endif()
    endif()
    add_library(libplatform::libplatform ALIAS asciichat-libplatform-cached)
    unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
    unset(LIBPLATFORM_UTF8PROC_ARCHIVE)
    unset(LIBPLATFORM_UTF8PROC_SOURCE_DIR)
    unset(ASCIICHAT_LIBPLATFORM_DEBUG_MEMORY)
    unset(LIBPLATFORM_CACHE_MUSL)
    unset(LIBPLATFORM_MUSL_FONTCONFIG_INCLUDE)
    unset(LIBPLATFORM_MUSL_EXECINFO_INCLUDE)
    unset(LIBPLATFORM_INTEGRATION_ID)
    unset(_libplatform_project)
    unset(_platform_definitions)
  else()
    add_subdirectory(
      "${_ascii_chat_libplatform_source}" "${_ascii_chat_libplatform_build}"
      EXCLUDE_FROM_ALL)
  endif()
endif()

# Compile the tracked allocator when ascii-chat enables it for its callers.
if(NOT EMSCRIPTEN
   AND TARGET asciichat-project-options AND TARGET libplatform-objects)
  get_target_property(_asciichat_compile_definitions asciichat-project-options
                      INTERFACE_COMPILE_DEFINITIONS)
  if("DEBUG_MEMORY" IN_LIST _asciichat_compile_definitions)
    target_compile_definitions(libplatform-objects PRIVATE DEBUG_MEMORY)
  endif()
  unset(_asciichat_compile_definitions)
endif()

if(NOT TARGET libplatform::libplatform)
  message(
    FATAL_ERROR
      "libplatform did not provide its required libplatform::libplatform target"
  )
endif()

if(USE_MUSL AND TARGET libplatform)
  # The upstream standalone project discovers the host pkg-config
  # fontconfig target on Linux. That would append glibc's -lfontconfig to a
  # musl link even though ascii-chat has its own musl-built archive.
  get_target_property(_libplatform_interface_links libplatform
                      INTERFACE_LINK_LIBRARIES)
  if(_libplatform_interface_links)
    list(REMOVE_ITEM _libplatform_interface_links
         PkgConfig::LIBPLATFORM_FONTCONFIG)
    set_property(
      TARGET libplatform
      PROPERTY INTERFACE_LINK_LIBRARIES "${_libplatform_interface_links}")
  endif()
  unset(_libplatform_interface_links)
endif()

set(ASCIICHAT_LIBPLATFORM_TARGET libplatform::libplatform
    CACHE INTERNAL "Imported libplatform target used by ascii-chat")

unset(_ascii_chat_libplatform_source)
unset(_ascii_chat_libplatform_build)
unset(_ascii_chat_repo_root)
