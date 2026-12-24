# =============================================================================
# Catch2 v3 test framework
# =============================================================================

set(ASCIICHAT_TEST_FRAMEWORKS "catch2"
    CACHE STRING "Semicolon-separated native test frameworks to enable")

if(NOT BUILD_TESTS AND NOT ASCIICHAT_TEST_FFMPEG_HTTPS)
  return()
endif()

if(NOT "catch2" IN_LIST ASCIICHAT_TEST_FRAMEWORKS)
  message(
    STATUS
      "Catch2 adapter disabled by ASCIICHAT_TEST_FRAMEWORKS=${ASCIICHAT_TEST_FRAMEWORKS}"
  )
  return()
endif()

if(BUILD_TESTS OR ASCIICHAT_TEST_FFMPEG_HTTPS)
  # Windows obtains the pinned package from the vcpkg manifest. Linux and
  # macOS use the same pinned Catch2 release through FetchContent when a
  # system package is not available, so the test contract is identical on
  # all three native platforms.
  # The vcpkg Windows Catch2 binaries are not built with ascii-chat's
  # sanitizer/STL ABI flags. Build the pinned Catch2 sources in that case so
  # the test driver can link the same Catch2 release everywhere.
  set(_catch2_use_package TRUE)
  if(WIN32 OR USE_MUSL)
    set(_catch2_use_package FALSE)
  endif()
  if(_catch2_use_package)
    find_package(Catch2 3 CONFIG QUIET)
  endif()
  if(NOT Catch2_FOUND)
    include(FetchContent)
    set(CATCH_BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
    set(CATCH_INSTALL_HELPERS OFF CACHE BOOL "" FORCE)
    dependency_cache_declare(
      catch2
      GIT_REPOSITORY
      https://github.com/catchorg/Catch2.git
      GIT_TAG
      v3.12.0
      GIT_SHALLOW
      TRUE
      EXCLUDE_FROM_ALL)
    fetchcontent_getproperties(catch2)
    if(NOT catch2_POPULATED)
      dependency_cache_populate(catch2)
    endif()
    file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" CATCH2_INTEGRATION_ID)
    set(CATCH2_CACHE_SHARED "${BUILD_SHARED_LIBS}")
    include("${CMAKE_CURRENT_LIST_DIR}/../utils/CachedChildLibrary.cmake")
    set(ASCIICHAT_CACHED_CHILD_CONFIGURE_EARLY ON)
    asciichat_cached_child_library(
      catch2
      "${CMAKE_CURRENT_LIST_DIR}/catch2"
      "${catch2_SOURCE_DIR}"
      CATCH2_SOURCE_DIR
      catch2-cache
      asciichat-catch2-artifact
      catch2
      _catch2_child_binary)
    unset(ASCIICHAT_CACHED_CHILD_CONFIGURE_EARLY)
    include("${_catch2_child_binary}/catch2-targets.cmake")
    foreach(_catch2_target Catch2::Catch2 Catch2::Catch2WithMain)
      add_dependencies(${_catch2_target} asciichat-catch2-build)
    endforeach()
    set(ASCIICHAT_CATCH2_TARGETS Catch2::Catch2 Catch2::Catch2WithMain)
    if(WIN32 AND BUILD_SHARED_LIBS)
      if(CMAKE_RUNTIME_OUTPUT_DIRECTORY)
        set(_catch2_runtime_dir "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
      else()
        set(_catch2_runtime_dir "${CMAKE_CURRENT_BINARY_DIR}")
      endif()
      # TARGET_FILE on an imported target adds an implicit dependency on
      # its producer. Stage the child manifest's DLLs without a self-edge.
      include("${_catch2_child_binary}/catch2-artifacts.cmake")
      foreach(_artifact IN LISTS ASCIICHAT_CATCH2_ARTIFACTS)
        if(NOT _artifact MATCHES "[.]dll$")
          continue()
        endif()
        add_custom_command(
          TARGET asciichat-catch2-build
          POST_BUILD
          COMMAND "${CMAKE_COMMAND}" -E make_directory "${_catch2_runtime_dir}"
          COMMAND
            "${CMAKE_COMMAND}" -E copy_if_different "${_artifact}"
            "${_catch2_runtime_dir}"
          VERBATIM)
      endforeach()
    endif()
    list(PREPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
    set(ASCIICHAT_CATCH2_FROM_SOURCE TRUE)
  endif()
  include(Catch)
  message(STATUS "Catch2: enabled native test framework")
endif()
