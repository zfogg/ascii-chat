# =============================================================================
# libexecinfo (Backtrace Support) Dependency
# =============================================================================
# Cross-platform configuration for backtrace support
#
# For musl builds: Built from source (musl doesn't have execinfo.h)
# For glibc builds: Uses system libc (has execinfo.h built-in)
#
# Outputs (variables set by this file):
#   - LIBEXECINFO_LIBRARIES: libexecinfo libraries to link (PARENT_SCOPE)
#   - LIBEXECINFO_INCLUDE_DIRS: libexecinfo include directories (PARENT_SCOPE)
# =============================================================================

# Build musl's backtrace provider in a reusable child graph.
if(USE_MUSL)
  include(${CMAKE_CURRENT_LIST_DIR}/../utils/SourceDependency.cmake)
  function(asciichat_build_libexecinfo)
    asciichat_dependency_defaults()
    dependency_cache_declare(
      libexecinfo GIT_REPOSITORY https://github.com/mikroskeem/libexecinfo.git
      GIT_TAG d79eee9b042198a841411668368fcad18a3da506)
    fetchcontent_getproperties(libexecinfo)
    if(NOT libexecinfo_POPULATED)
      dependency_cache_populate(libexecinfo)
    endif()
    include(
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../utils/CachedChildLibrary.cmake")
    asciichat_cached_child_library(
      libexecinfo
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/libexecinfo"
      "${libexecinfo_SOURCE_DIR}"
      LIBEXECINFO_SOURCE_DIR
      execinfo
      asciichat-libexecinfo-cached
      execinfo
      _libexecinfo_child_binary)
    target_include_directories(
      asciichat-libexecinfo-cached
      INTERFACE "${libexecinfo_SOURCE_DIR}")
    target_link_libraries(
      asciichat-libexecinfo-cached
      INTERFACE ${CMAKE_DL_LIBS} m)
    get_target_property(_libexecinfo_archive asciichat-libexecinfo-cached
                        IMPORTED_LOCATION)
    set(LIBEXECINFO_LIBRARIES "${_libexecinfo_archive}" PARENT_SCOPE)
    set(LIBEXECINFO_INCLUDE_DIRS "${libexecinfo_SOURCE_DIR}" PARENT_SCOPE)
  endfunction()
  asciichat_build_libexecinfo()
  if(NOT TARGET asciichat-libexecinfo)
    add_library(asciichat-libexecinfo INTERFACE)
    target_link_libraries(
      asciichat-libexecinfo
      INTERFACE asciichat-libexecinfo-cached)
  endif()
  return()
endif()

# Non-musl builds: glibc includes execinfo.h, so no separate library needed
if(UNIX AND NOT APPLE)
  # Linux with glibc: execinfo.h is built-in
  message(
    STATUS
      "${BoldGreen}✓${ColorReset} libexecinfo: using glibc built-in (no separate library needed)"
  )
  add_library(asciichat-libexecinfo INTERFACE)

elseif(APPLE)
  # macOS: Has execinfo.h in libc
  message(
    STATUS
      "${BoldGreen}✓${ColorReset} libexecinfo: using macOS libc built-in (no separate library needed)"
  )
  add_library(asciichat-libexecinfo INTERFACE)

elseif(WIN32)
  # Windows: No execinfo.h equivalent
  message(
    STATUS "${BoldYellow}⚠${ColorReset} libexecinfo not needed on Windows")
  add_library(asciichat-libexecinfo INTERFACE)

else()
  message(FATAL_ERROR "Unsupported platform for libexecinfo")
endif()
