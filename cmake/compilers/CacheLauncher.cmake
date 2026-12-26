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
include("${CMAKE_CURRENT_LIST_DIR}/Sccache.cmake")
configure_worktree_sccache()
