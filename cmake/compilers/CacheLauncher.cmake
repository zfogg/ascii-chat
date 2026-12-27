# sccache --dtlto requires LLD and is only beneficial on non-musl Release/RelWithDebInfo
# builds where LLD is already the intended linker (e.g. Windows lld-link). Never let
# DTLTO hijack wild/mold or enable ThinLTO in Debug/Dev builds by default.
if(NOT DEFINED USE_SCCACHE_THINLTO)
  if(WIN32
     AND NOT USE_MUSL
     AND CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
    set(USE_SCCACHE_THINLTO ON
        CACHE BOOL "Cache Clang ThinLTO backend jobs with sccache")
  else()
    set(USE_SCCACHE_THINLTO OFF
        CACHE BOOL "Cache Clang ThinLTO backend jobs with sccache")
  endif()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../deps/cmake-utils/CacheLauncher.cmake")

# Older builds cached ccache before cmake-utils could select a launcher.
# Release only entries created by our former Clang and common compiler setup.
if(ASCIICHAT_CCACHE_EXECUTABLE)
  foreach(_lang C CXX)
    set(_launcher "CMAKE_${_lang}_COMPILER_LAUNCHER")
    if("$CACHE{${_launcher}}" STREQUAL "${ASCIICHAT_CCACHE_EXECUTABLE}")
      get_property(_help CACHE "${_launcher}" PROPERTY HELPSTRING)
      get_property(_type CACHE "${_launcher}" PROPERTY TYPE)
      if(
        (_lang STREQUAL "C" AND _help STREQUAL "C compiler launcher") OR
        (_type STREQUAL "FILEPATH" AND _help MATCHES "^C([+][+])? compiler cache launcher$")
      )
        unset(${_launcher} CACHE)
      endif()
    endif()
  endforeach()
  unset(ASCIICHAT_CCACHE_EXECUTABLE CACHE)
endif()
cmake_utils_configure_cache_launcher()
