# CToon serialization dependency used by the MCP response transports.

include_guard(GLOBAL)
include(FetchContent)
include("${CMAKE_SOURCE_DIR}/cmake/utils/SourceDependency.cmake")

set(CTOON_BUILD_TESTS OFF CACHE BOOL "Disable CToon tests in ascii-chat" FORCE)
set(CTOON_BUILD_EXAMPLES OFF
    CACHE BOOL "Disable CToon examples in ascii-chat" FORCE)
set(CTOON_BUILD_DOCS OFF
    CACHE BOOL "Disable CToon documentation in ascii-chat" FORCE)

if(NOT TARGET ctoon::ctoon)
  dependency_cache_declare(
    ctoon
    GIT_REPOSITORY
    https://github.com/MohammadRaziei/ctoon.git
    GIT_TAG
    v0.9.0
    GIT_SHALLOW
    TRUE)
  fetchcontent_getproperties(ctoon)
  if(NOT ctoon_POPULATED)
    dependency_cache_populate(ctoon)
  endif()
  include("${CMAKE_SOURCE_DIR}/cmake/utils/CachedChildLibrary.cmake")
  set(ASCIICHAT_CACHED_LIBRARY_SHARED "${BUILD_SHARED_LIBS}")
  asciichat_cached_child_library(
    ctoon
    "${CMAKE_SOURCE_DIR}/cmake/deps/ctoon"
    "${ctoon_SOURCE_DIR}"
    CTOON_SOURCE_DIR
    ctoon
    ctoon
    ctoon
    _ctoon_child_binary)
  unset(ASCIICHAT_CACHED_LIBRARY_SHARED)
  target_include_directories(ctoon INTERFACE "${ctoon_SOURCE_DIR}/include")
  add_library(ctoon::ctoon ALIAS ctoon)
  if(BUILD_SHARED_LIBS)
    if(WIN32)
      install(FILES "$<TARGET_FILE:ctoon>" DESTINATION bin COMPONENT Runtime)
    else()
      install(FILES "$<TARGET_FILE:ctoon>" DESTINATION lib COMPONENT Runtime)
    endif()
  endif()
endif()

if(NOT TARGET ctoon::ctoon)
  message(FATAL_ERROR "CToon did not provide the ctoon::ctoon target")
endif()

# CToon is a normal C library. Its target follows BUILD_SHARED_LIBS, including
# static linkage required by the musl toolchain.
if(NOT TARGET asciichat-ctoon)
  add_library(asciichat-ctoon INTERFACE)
  target_link_libraries(asciichat-ctoon INTERFACE ctoon::ctoon)
endif()
